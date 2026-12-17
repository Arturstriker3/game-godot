// Serialização save/load dentro da biblioteca de simulação (sem godot-cpp):
// porte mecânico de edge/save_load.cpp para ogs::save, com os aliases
// Array/Dictionary/Variant do shim de valor (save_value.h).
//
// As chaves, a ORDEM de inserção em `data[...]`, os valores e todas as
// expressões numéricas são idênticas às do original: o save_sha256 do jogo
// depende disso.
#include "save_state.h"
#include "save/money_io.h"
#include "save/save_internal.h"

#include "bank.h"
#include "bank_crisis.h"
#include "central_bank.h"
#include "crisis.h"
#include "exchange.h"
#include "potential_demand.h"
#include "sim_constants.h"
#include "sim_core.h"
#include "stock.h"
#include "storage.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace ogs::save {

namespace detail {

// Contêiner VAZIO precisa nascer com o tipo explícito: um Valor sem tipo sai
// como `null` no JSON, e o save espera `{}` / `[]` (senão o save_sha256 muda).
// O shim do núcleo expõe os dois construtores (`Value::make_object/array`).
Dictionary make_object() { return Value::make_object(); }

Array make_array() { return Value::make_array(); }

// R2b1 (fix A1): claims de divida por credor (grupo e cidade). O vetor e'
// ordenado por `bank_id` em todo o nucleo; a escrita ordena uma copia para o
// save sair deterministico mesmo que uma entrada externa mude a ordem, e a
// leitura funde `bank_id` repetido (um claim por credor).
void write_bank_claims(Array& out, const std::vector<BankLoan>& claims,
		const char* money_path) {
	std::vector<BankLoan> ordered = claims;
	std::sort(ordered.begin(), ordered.end(),
		[](const BankLoan& a, const BankLoan& b) {
			return a.bank_id < b.bank_id;
		});
	for (const BankLoan& claim : ordered) {
		if (claim.bank_id.empty()) {
			continue;
		}
		Dictionary row = make_object();
		row["bank_id"] = sim_str(claim.bank_id.c_str());
		// B5c: unica porta de ESCRITA de dinheiro no save.
		money_to_save(row["principal"],
			money_clamp_nonneg(claim.principal), money_path);
		row["arrears"] = std::max(0.0, claim.arrears);
		row["rate_add"] = std::max(0.0, claim.rate_add);
		row["default_days"] = std::max(0, claim.default_days);
		// B5b (doc 3.1): carry de juro como INT no numerador pendente
		// (unidades de 1/D tick). Nao e' dinheiro; nunca entra em money_total.
		row["interest_carry"] = static_cast<long long>(
			std::clamp<std::int64_t>(claim.interest_carry, 0,
				kMoneyCarryDenom - 1));
		out.append(row);
	}
}

void load_bank_claims(std::vector<BankLoan>& out, const Array& rows,
		int version, const char* money_path) {
	out.clear();
	for (int index = 0; index < rows.size(); ++index) {
		if (rows[index].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary row = rows[index];
		const std::string bank_id(
			String(row.get("bank_id", "")).utf8().get_data());
		if (bank_id.empty()) {
			continue;
		}
		// B5c: unica porta de LEITURA de dinheiro no save (o manifesto decide
		// tipo e sinal; a recusa vai para o diagnostico do load).
		Money principal = Money{};
		if (!money_from_save(row.get("principal", 0), version,
				money_path, principal)) {
			principal = Money{};
		}
		const double arrears = std::max(0.0,
			double(row.get("arrears", 0.0)));
		// B5b (doc 3.1): carry ausente (save v47) = 0; leitura clampada em
		// [0, D-1]. O valor e' INT no numerador pendente, nunca FLOAT.
		const std::int64_t carry = std::clamp<std::int64_t>(
			static_cast<std::int64_t>(static_cast<long long>(
				row.get("interest_carry", 0))),
			0, kMoneyCarryDenom - 1);
		auto found = std::lower_bound(out.begin(), out.end(), bank_id,
			[](const BankLoan& claim, const std::string& id) {
				return claim.bank_id < id;
			});
		if (found != out.end() && found->bank_id == bank_id) {
			found->principal += principal;
			found->arrears += arrears;
			// Merge do load: soma os carries por modulo D; a parte inteira
			// (<= 1 tick) e' descartada, nunca vira principal.
			found->interest_carry = merge_carries(
				found->interest_carry, carry);
			found->rate_add = std::max(found->rate_add,
				std::max(0.0, double(row.get("rate_add", 0.0))));
			found->default_days = std::max(found->default_days,
				std::max(0, int(row.get("default_days", 0))));
			continue;
		}
		BankLoan claim;
		claim.bank_id = bank_id;
		claim.principal = principal;
		claim.arrears = arrears;
		claim.rate_add = std::max(0.0, double(row.get("rate_add", 0.0)));
		claim.default_days = std::max(0, int(row.get("default_days", 0)));
		claim.interest_carry = carry;
		out.insert(found, claim);
	}
	// B5b: claim sem principal nem atraso descarta o carry (doc 3.1).
	for (BankLoan& claim : out) {
		if (claim.principal.ticks <= 0 && claim.arrears <= 1e-9) {
			claim.interest_carry = 0;
		}
	}
}

// C2c (D-108e) — MOEDAS EXTINTAS no cenário. A taxa irrevocável converte a
// paridade LOCAL (unidades por 1 âncora); o dinheiro do núcleo é em XGS e não
// se move. HRK não existe no cenário (a Croácia já nasce no EUR): a linha fica
// como regra declarada e nunca dispara.
struct CurrencySuccession {
	const char* from;
	const char* to;
	double units_per_target;
	const char* source;
};

constexpr CurrencySuccession kCurrencySuccessions[] = {
	{"BGN", "EUR", 1.95583,
		"Decisao (UE) 2025/1407: Bulgaria no euro em 2026-01-01, 1 EUR = 1,95583 BGN"},
	{"HRK", "EUR", 7.53450,
		"Croatia no euro em 2023-01-01, 1 EUR = 7,53450 HRK (moeda fora do cenario)"},
};

// ---------------------------------------------------------------------------
// B7 — serialização/leitura dos blocos informal/mortality/dissatisfaction. O
// mesmo formato serve para Pop (urbano) e Region (interior): os campos têm os
// mesmos nomes nos dois.
// ---------------------------------------------------------------------------
Dictionary save_informal_block(double share, const double* labor_share,
		const double* income, double wage_bill, double workers, double output,
		double demand, Money revenue, double price, double service_share,
		const char* money_path) {
	Dictionary d = make_object();
	d["share"] = share;
	Array labor = make_array();
	Array inc = make_array();
	for (int s = 0; s < kIncomeStrata; ++s) {
		labor.append(labor_share[s]);
		inc.append(income[s]);
	}
	d["labor_share"] = labor;
	d["income"] = inc;
	d["wage_bill"] = wage_bill;
	Dictionary svc = make_object();
	svc["workers"] = workers;
	svc["output"] = output;
	svc["demand"] = demand;
	// D-141: o caminho COMPLETO vem do bloco dono (urbano/interior), como no
	// leitor (`load_informal_block`); a porta confere contra o manifesto.
	money_to_save(svc["revenue"], revenue, money_path);
	svc["price"] = price;
	svc["share"] = service_share;
	d["service"] = svc;
	return d;
}

Dictionary save_mortality_block(double deaths_expected, double deaths_total,
		double excess_total, double excess_famine_total, int famine_months,
		double food_price_ref, double food_inflation_month, double health_access_ref,
		double satisfaction_prev) {
	Dictionary d = make_object();
	d["deaths_expected"] = deaths_expected;
	d["deaths_total"] = deaths_total;
	d["excess_total"] = excess_total;
	d["excess_famine_total"] = excess_famine_total;
	d["famine_months"] = famine_months;
	d["food_price_ref"] = food_price_ref;
	d["food_inflation_month"] = food_inflation_month;
	d["health_access_ref"] = health_access_ref;
	d["satisfaction_prev"] = satisfaction_prev;
	return d;
}

Dictionary save_dissatisfaction_block(double index, const double* by_stratum,
		double unemployment, double rent, double food, double inflation,
		double informality) {
	Dictionary d = make_object();
	d["index"] = index;
	Array bs = make_array();
	for (int s = 0; s < kIncomeStrata; ++s) {
		bs.append(by_stratum[s]);
	}
	d["by_stratum"] = bs;
	d["unemployment"] = unemployment;
	d["rent"] = rent;
	d["food"] = food;
	d["inflation"] = inflation;
	d["informality"] = informality;
	return d;
}

void load_informal_block(const Dictionary& d, int version, double& share,
		double* labor_share, double* income, double& wage_bill, double& workers,
		double& output, double& demand, Money& revenue, double& price,
		double& service_share, const char* money_path) {
	share = std::clamp(double(d.get("share", 0.0)), 0.0, 1.0);
	const Array labor = d.get("labor_share", Array());
	const Array inc = d.get("income", Array());
	for (int s = 0; s < kIncomeStrata; ++s) {
		labor_share[s] = s < labor.size()
			? std::clamp(double(labor[s]), 0.0, 1.0) : 0.0;
		income[s] = s < inc.size() ? std::max(0.0, double(inc[s])) : 0.0;
	}
	wage_bill = std::max(0.0, double(d.get("wage_bill", 0.0)));
	const Dictionary svc = d.get("service", Dictionary());
	workers = std::max(0.0, double(svc.get("workers", 0.0)));
	output = std::max(0.0, double(svc.get("output", 0.0)));
	demand = std::max(0.0, double(svc.get("demand", 0.0)));
	if (!money_from_save(svc.get("revenue", 0), version, money_path,
			revenue)) {
		revenue = Money{};
	}
	revenue = std::max(Money{}, revenue);
	price = std::max(0.0, double(svc.get("price", 0.0)));
	service_share = std::clamp(double(svc.get("share", 0.0)), 0.0, 1.0);
}

void load_mortality_block(const Dictionary& d, double& deaths_expected,
		double& deaths_total, double& excess_total, double& excess_famine_total,
		int& famine_months, double& food_price_ref, double& food_inflation_month,
		double& health_access_ref, double& satisfaction_prev) {
	deaths_expected = std::max(0.0, double(d.get("deaths_expected", 0.0)));
	deaths_total = std::max(0.0, double(d.get("deaths_total", 0.0)));
	excess_total = std::max(0.0, double(d.get("excess_total", 0.0)));
	excess_famine_total = std::max(0.0,
		double(d.get("excess_famine_total", 0.0)));
	famine_months = std::max(0, int(d.get("famine_months", 0)));
	food_price_ref = std::max(0.0, double(d.get("food_price_ref", 0.0)));
	food_inflation_month = double(d.get("food_inflation_month", 0.0));
	health_access_ref = std::clamp(
		double(d.get("health_access_ref", kHealthAccessDefault)), 0.0, 1.0);
	satisfaction_prev = std::clamp(
		double(d.get("satisfaction_prev", 1.0)), 0.0, 1.0);
}

void load_dissatisfaction_block(const Dictionary& d, double& index,
		double* by_stratum, double& unemployment, double& rent, double& food,
		double& inflation, double& informality) {
	index = std::clamp(double(d.get("index", 0.0)), 0.0, 1.0);
	const Array bs = d.get("by_stratum", Array());
	for (int s = 0; s < kIncomeStrata; ++s) {
		by_stratum[s] = s < bs.size() ? std::clamp(double(bs[s]), 0.0, 1.0) : 0.0;
	}
	unemployment = std::clamp(double(d.get("unemployment", 0.0)), 0.0, 1.0);
	rent = std::clamp(double(d.get("rent", 0.0)), 0.0, 1.0);
	food = std::clamp(double(d.get("food", 0.0)), 0.0, 1.0);
	inflation = std::clamp(double(d.get("inflation", 0.0)), 0.0, 1.0);
	informality = std::clamp(double(d.get("informality", 0.0)), 0.0, 1.0);
}

// Constrói um String Godot a partir de UTF-8. O construtor `String(const char*)`
// desta godot-cpp interpreta os bytes como Latin-1, então `String(x.c_str())`
// corrompia os nomes não-ASCII a cada round-trip save/load (Córdoba -> CÃ³rdoba
// -> CÃÂ³rdoba...). `String::utf8` faz a leitura correta dos bytes UTF-8.
String sim_str(const char* utf8) {
	return String(utf8);
}

double safe_nonneg(double v) {
	return std::isfinite(v) ? std::max(0.0, v) : 0.0;
}

// Fração 0..1 (taxas da prefeitura e condição do estoque, save v13).
double safe_unit(double v) {
	return std::isfinite(v) ? std::clamp(v, 0.0, 1.0) : 0.0;
}

// População de SIMULAÇÃO da cidade. Desde a calibração de 2026, `population`
// no cenário é a população real exibida (nação inteira rateada) e a aglomeração
// da fonte viaja em `sim_population`. Sem o campo (save antigo, cenário
// sintético), a população histórica É a unidade de simulação — comportamento
// anterior preservado.
double read_sim_population(const Dictionary& data, double population) {
	if (!data.has("sim_population")) {
		return population;
	}
	const double value = safe_nonneg(static_cast<double>(data["sim_population"]));
	return value > 0.0 ? value : population;
}

// ---------------------------------------------------------------------------
// Migração de índice de produto (save v1/v2 -> v3).
//
// Saves antigos tinham farinha=1 e pão=2 (entre trigo e ferro). Ao removê-los,
// o enum deslocou -2 a partir do ferro (iron 3->1, rice 4->2, ...). A migração
// reverte esse deslocamento: trigo (0) fica, farinha/pão (1/2) são descartados
// e os demais (>=3) deslocam -2.
// ---------------------------------------------------------------------------

// Índice antigo -> novo. Retorna -1 para farinha/pão (produto removido).
static int migrate_product_index(int old_index) {
	if (old_index < 0) {
		return -1;  // sem produto/insumo
	}
	if (old_index == 0) {
		return 0;  // trigo inalterado
	}
	if (old_index == 1 || old_index == 2) {
		return -1;  // farinha/pão removidos
	}
	return old_index - 2;
}

// Remapeia um array por-produto do layout antigo (com farinha/pão) para o
// atual (products posições). new_index 0 <- old_index 0; new_index >= 1 <-
// old_index (new_index + 2). Posições sem correspondência ficam 0.0.
static Array migrate_product_array(const Array& old, int products) {
	Array out;
	out.resize(products);
	for (int new_index = 0; new_index < products; ++new_index) {
		const int old_index = (new_index == 0) ? 0 : (new_index + 2);
		if (old_index >= 0 && old_index < old.size()) {
			out[new_index] = old[old_index];
		} else {
			out[new_index] = 0.0;
		}
	}
	return out;
}

// Remapeia um array por-produto usando o vetor old_index -> new_index (-1
// descarta o produto). Posições sem correspondência ficam 0.0.
static Array remap_product_array(const Array& old,
		const std::vector<int>& remap, int products) {
	Array out;
	out.resize(products);
	for (int index = 0; index < products; ++index) {
		out[index] = 0.0;
	}
	const int limit = static_cast<int>(
		std::min<std::size_t>(static_cast<std::size_t>(old.size()), remap.size()));
	for (int old_index = 0; old_index < limit; ++old_index) {
		const int new_index = remap[static_cast<std::size_t>(old_index)];
		if (new_index >= 0 && new_index < products) {
			out[new_index] = old[old_index];
		}
	}
	return out;
}

// F0 (save v39) — o bem generico `fuel` virou gasoline/diesel/jet_fuel. Um
// save anterior guarda o estoque no indice antigo de `fuel`; a migracao rateia
// esse estoque pelas fracoes declaradas da refinaria (EIA 2024: 45/29/9 de
// 83 t uteis). Sao constantes de MIGRACAO, nao de simulacao: nada no dia as
// consulta. As fracoes vivem em save_internal.h (mesmos valores) para o TU de
// cidade usar a mesma definicao.

// F0: ids de receita do combustivel generico (saves v38 e anteriores) mapeados
// para a receita que ocupa o lugar. O id novo vem de recipes.json; a receita
// antiga continua valida para um snapshot antigo (que traz a propria lista).
const char* legacy_recipe_alias(const std::string& id) {
	if (id == "fuel_a") {
		return "gasoline_a";
	}
	if (id == "fuel_b") {
		return "gasoline_b";
	}
	if (id == "fuel_c") {
		return "diesel_a";
	}
	if (id == "fuel_d") {
		return "diesel_b";
	}
	return nullptr;
}

// F0 (t145): num snapshot v38 e anterior a lista de bens vem do PROPRIO arquivo
// e o combustivel de referencia e o bem generico `fuel`. Sem o id moderno, o
// papel volta ao antigo — senao `fleet_product_diesel`/`jet` e o insumo da
// usina a oleo ficariam -1 e a frota/planta parariam em silencio.
static int product_or_legacy(const SimCore& core, const char* modern,
		const char* legacy) {
	const int index = core.product_index(std::string(modern));
	if (index >= 0) {
		return index;
	}
	return legacy != nullptr
		? core.product_index(std::string(legacy)) : -1;
}

} // namespace detail

using namespace detail;

Value to_value(const WorldState& ws, const SimCore& core,
		const PotentialDemandCache* potential_cache) {
	// D-141 (QA d): a porta de escrita confere o caminho COMPLETO de cada folha
	// contra o manifesto; o diagnostico e' deste save (nao acumula entre eles).
	reset_money_save_diagnostics();
	Dictionary data = make_object();
	data["version"] = kSaveVersion;
	data["active"] = ws.active;
	data["world_mode"] = ws.world_mode;
	// BORDA (doc §5.1): a ESCALA e a VERSAO DO MANIFESTO que tipam as folhas
	// monetarias deste documento. Chaves obrigatorias de v48 em diante; o load
	// recusa escala diferente de `kMoneyScale` (nunca converte com a errada).
	data["money_scale"] = static_cast<long long>(kMoneyScale);
	data["money_paths_version"] = static_cast<long long>(money_paths().version);
	// R1a: estado da flag `rework.regional_cash`. So entra quando ligada; um
	// save desligado continua sem a chave (byte-identico ao anterior).
	if (ws.regional_cash) {
		data["regional_cash"] = true;
	}
	// R1b: estado do Tesouro Nacional. So entra quando ligado; saldos por
	// nacao (std::map = ordem deterministica) e os acumulados da sonda. Um save
	// desligado continua sem a chave (byte-identico ao anterior).
	if (ws.national_treasury) {
		data["national_treasury"] = true;
		Dictionary block = make_object();
		block["version"] = 2;
		Dictionary nations = make_object();
		for (const auto& row : ws.nation_treasury) {
			// B5c: unica porta de ESCRITA de dinheiro (conta assinada, C1).
			money_to_save(nations[sim_str(row.first.c_str())],
				row.second, "treasury.nations.*");
		}
		block["nations"] = nations;
		block["collected_total"] = ws.treasury_collected_total;
		block["spent_total"] = ws.treasury_spent_total;
		data["treasury"] = block;
	}
	// R1c: estado da flag `rework.firms_own_cash`. So entra quando ligada; um
	// save desligado continua sem a chave (byte-identico ao anterior).
	if (ws.firms_own_cash) {
		data["firms_own_cash"] = true;
	}
	// R5f: estado da trajetoria de urbanizacao. So' entra quando a flag
	// `rework.people.migration` esta ligada E a ancora foi congelada; um save
	// OFF continua sem a chave (byte-identico ao anterior). `ready` e' o
	// marcador de prontidao: o load so' restaura com ele e com a nacao nao
	// vazia (licao R5d).
	if (ws.people_rework.migration && ws.migration_anchor_day >= 0
			&& !ws.migration_anchor_u0.empty()) {
		Dictionary block = make_object();
		block["ready"] = true;
		block["anchor_day"] = ws.migration_anchor_day;
		block["base_year"] = ws.migration_anchor_base_year;
		Dictionary nations = make_object();
		for (const auto& row : ws.migration_anchor_u0) {
			nations[sim_str(row.first.c_str())] = row.second;
		}
		block["nations"] = nations;
		block["capped_months"] = ws.migration_capped_months;
		Dictionary capped_nation = make_object();
		for (const auto& row : ws.migration_capped_nation) {
			capped_nation[sim_str(row.first.c_str())] =
				static_cast<int64_t>(row.second);
		}
		block["capped_by_nation"] = capped_nation;
		block["unallocated"] = ws.migration_unallocated_total;
		block["flow_last"] = ws.migration_flow_last;
		block["flow_last_day"] = ws.migration_flow_last_day;
		data["migration_trajectory"] = block;
	}
	data["day"] = ws.day;
	// A6: cadência por sistema. Muda QUANDO cada cidade fecha o mês/semana, então
	// é estado verdadeiro do mundo (não configuração de exibição).
	{
		Dictionary cadence = make_object();
		cadence["weekly_period"] = ws.cadence.weekly_period;
		cadence["monthly_period"] = ws.cadence.monthly_period;
		data["cadence"] = cadence;
	}
	// BORDA (v48): os dois vasos do mundo sao folhas `cash` do manifesto e
	// passam pela porta UNICA de escrita (INT/ticks em v48; FLOAT em v47).
	money_to_save(data["transport_cash"], ws.transport_cash, "transport_cash");
	money_to_save(data["foreign_cash"], ws.foreign_cash, "foreign_cash");
	money_to_save(data["construction_cash"],
		ws.construction_cash, "construction_cash");
	// D-126: contador diagnóstico do dinheiro bancário criado/destruído (M1).
	// Assinado; entra no save para que um load no meio da corrida não zere a
	// contabilidade dos guardas de conservação.
	data["bank_money_delta_total"] = ws.bank_money_delta_total;
	// Contadores de encerramento de construções (falidas/esgotadas) e a marca de
	// bootstrap industrial. São ESTADO VERDADEIRO (não cache): sem eles, o load
	// re-semeava a indústria (24 plantas extras) e perdia o histórico de
	// falências/jazidas esgotadas, divergindo do caminho direto já no 1º tick.
	data["bankruptcies"] = ws.bankruptcies;
	data["depleted_mines"] = ws.depleted_mines;
	data["industry_seeded"] = ws.industry_seeded;
	// ESCALA §17 (G2): relatorio do seed da industria de bens + a contagem
	// das linhas agregadas. So' com a flag ON (OFF byte-identico). O estado
	// real sao os predios (`buildings`, com `aggregate_count`); este bloco e'
	// a publicacao/auditoria pedida pelo §17.2.
	if (ws.day0_goods) {
		Dictionary block = make_object();
		block["enabled"] = true;
		block["seeded"] = ws.day0_goods_seeded;
		block["source"] = sim_str(ws.day0_goods_report.source.c_str());
		block["target_value"] = ws.day0_goods_report.target_value;
		block["seed_value"] = ws.day0_goods_report.seed_value;
		block["icons"] = ws.day0_goods_report.icons;
		block["aggregates"] = ws.day0_goods_report.aggregates;
		block["icon_capacity"] = ws.day0_goods_report.icon_capacity;
		block["aggregate_capacity"] =
			ws.day0_goods_report.aggregate_capacity;
		block["firm_count"] = ws.day0_goods_report.firm_count;
		block["shortfall_land"] = ws.day0_goods_report.shortfall_land;
		block["shortfall_jobs"] = ws.day0_goods_report.shortfall_jobs;
		block["icon_capped_share"] =
			ws.day0_goods_report.icon_capped_share;
		Dictionary coverage = make_object();
		for (const auto& row : ws.day0_goods_report.coverage) {
			coverage[sim_str(row.first.c_str())] = row.second;
		}
		block["coverage"] = coverage;
		// §17.12 leva A (candidata 2): raiz fechada no seed. Derivado do plano
		// do dia 0, mas serializado porque o bloco e' comparado no RT (validar
		// o save e' o contrato): sem ele o load perde a proveniencia da raiz.
		block["root_capacity"] = ws.day0_goods_report.root_capacity;
		block["roots"] = ws.day0_goods_report.roots;
		block["root_local_t"] = ws.day0_goods_report.root_local_t;
		block["root_data_t"] = ws.day0_goods_report.root_data_t;
		block["root_imported_t"] = ws.day0_goods_report.root_imported_t;
		auto root_map = [&](const std::map<std::string, double>& rows) {
			Dictionary out = make_object();
			for (const auto& row : rows) {
				out[sim_str(row.first.c_str())] = row.second;
			}
			return out;
		};
		block["root_local_by_good"] =
			root_map(ws.day0_goods_report.root_local_by_good);
		block["root_data_by_good"] =
			root_map(ws.day0_goods_report.root_data_by_good);
		block["root_imported_by_good"] =
			root_map(ws.day0_goods_report.root_imported_by_good);
		Array aggregates = make_array();
		for (const Building& building : ws.buildings) {
			if (building.aggregate_count <= 0.0) {
				continue;
			}
			Dictionary entry = make_object();
			entry["city"] = sim_str(building.city.c_str());
			entry["good"] = sim_str(building.resource.c_str());
			// So' estado persistido: `workers`/`utilization`/`revenue` sao
			// derivados do tick e voltam a 0 no load; publica-los aqui
			// quebraria o RT (o bloco nao e' lido de volta).
			entry["count"] = building.aggregate_count;
			entry["capacity"] = building.capacity;
			entry["jobs"] = building.jobs;
			aggregates.append(entry);
		}
		block["goods_aggregates"] = aggregates;
		// G4 (save aditivo): demanda financiada de bens finais do dia
		// anterior. E' derivada do consumo, mas o RT 2 d exige bit-exatidao:
		// sem o buffer o load perde o sinal do dia 1 e o dia 2 diverge
		// (`bop.ca`/`arrears_rural` como sintoma, §17).
		if (!ws.goods_demand_prev.empty()) {
			Array demand = make_array();
			demand.resize(static_cast<int>(ws.goods_demand_prev.size()));
			for (std::size_t index = 0;
					index < ws.goods_demand_prev.size(); ++index) {
				demand[static_cast<int>(index)] =
					ws.goods_demand_prev[index];
			}
			block["goods_demand_prev"] = demand;
		}
		data["day0_goods_seed"] = block;
	}
	// D-126 (v41): parâmetros de crise aplicados + contadores da reação. O
	// bloco preserva o balanceamento que gerou o mundo; v40 chega sem ele.
	{
		Dictionary block = make_object();
		Dictionary params = make_object();
		for (const auto& row : crisis::params_map(ws)) {
			params[sim_str(row.first.c_str())] = row.second;
		}
		block["params"] = params;
		block["layoffs"] = ws.crisis_layoffs;
		block["jobs_cut"] = ws.crisis_jobs_cut;
		// B9: os acumuladores monetarios sao `Money`; a escrita passa pela
		// porta unica (v47 continua FLOAT em unidades, byte-identico).
		money_to_save(block["severance_paid"],
			ws.crisis_severance_paid, "crisis.severance_paid");
		money_to_save(block["loans"], ws.crisis_loans, "crisis.loans");
		block["renegotiations"] = ws.crisis_renegotiations;
		money_to_save(block["penalty_paid"],
			ws.crisis_penalty_paid, "crisis.penalty_paid");
		block["liquidations"] = ws.crisis_liquidations;
		block["liquidated_t"] = ws.crisis_liquidated_t;
		money_to_save(block["liquidated_value"],
			ws.crisis_liquidated_value, "crisis.liquidated_value");
		block["mothballs"] = ws.crisis_mothballs;
		block["reopens"] = ws.crisis_reopens;
		money_to_save(block["reopen_paid"],
			ws.crisis_reopen_paid, "crisis.reopen_paid");
		block["auctions"] = ws.crisis_auctions;
		money_to_save(block["auction_value"],
			ws.crisis_auction_value, "crisis.auction_value");
		block["auctions_unsold"] = ws.crisis_auctions_unsold;
		block["farm_area_reductions"] = ws.crisis_farm_area_reductions;
		block["power_auctions"] = ws.crisis_power_auctions;
		money_to_save(block["power_auction_value"],
			ws.crisis_power_auction_value, "crisis.power_auction_value");
		// §12.3.9 (R6): credito de CAPACIDADE - acumulados e a janela por
		// nacao/dia do cap anti-explosao (com carimbo de dia).
		block["reopen_credit_granted"] = ws.reopen_credit_granted;
		block["reopen_credit_count"] = ws.reopen_credit_count;
		block["reopen_credit_repaid"] = ws.reopen_credit_repaid;
		block["reopen_credit_defaults"] = ws.reopen_credit_defaults;
		block["reopen_credit_day"] = ws.reopen_credit_day;
		Array reopen_nations = make_array();
		for (const auto& row : ws.reopen_credit_per_nation_today) {
			Dictionary entry = make_object();
			entry["nation"] = sim_str(row.first.c_str());
			entry["count"] = row.second;
			reopen_nations.append(entry);
		}
		block["reopen_credit_per_nation"] = reopen_nations;
		Array reopen_refused = make_array();
		for (const auto& row : ws.reopen_credit_refused) {
			Dictionary entry = make_object();
			entry["reason"] = sim_str(row.first.c_str());
			entry["count"] = row.second;
			reopen_refused.append(entry);
		}
		block["reopen_credit_refused"] = reopen_refused;
		// §13 (R6): credito de SAFRA — aditivo; so' entra quando a feature foi
		// usada/habilitada, para o caminho OFF ficar byte-identico ao anterior.
		const bool has_seasonal_state =
			ws.seasonal_credit_granted.ticks > 0
			|| ws.seasonal_credit_refunded.ticks > 0
			|| ws.seasonal_credit_repaid.ticks > 0
			|| ws.seasonal_credit_count > 0
			|| ws.seasonal_credit_defaults > 0
			|| ws.seasonal_credit_day >= 0
			|| !ws.seasonal_credit_per_nation_today.empty()
			|| !ws.seasonal_credit_refused.empty();
		if (has_seasonal_state) {
			// B5c: folhas monetarias novas passam pela porta unica (ticks).
			money_to_save(block["seasonal_credit_granted"],
				ws.seasonal_credit_granted,
				"crisis.seasonal_credit_granted");
			money_to_save(block["seasonal_credit_refunded"],
				ws.seasonal_credit_refunded,
				"crisis.seasonal_credit_refunded");
			money_to_save(block["seasonal_credit_repaid"],
				ws.seasonal_credit_repaid,
				"crisis.seasonal_credit_repaid");
			block["seasonal_credit_count"] = ws.seasonal_credit_count;
			block["seasonal_credit_defaults"] = ws.seasonal_credit_defaults;
			block["seasonal_credit_day"] = ws.seasonal_credit_day;
			Array seasonal_nations = make_array();
			for (const auto& row : ws.seasonal_credit_per_nation_today) {
				Dictionary entry = make_object();
				entry["nation"] = sim_str(row.first.c_str());
				entry["count"] = row.second;
				seasonal_nations.append(entry);
			}
			block["seasonal_credit_per_nation"] = seasonal_nations;
			Array seasonal_refused = make_array();
			for (const auto& row : ws.seasonal_credit_refused) {
				Dictionary entry = make_object();
				entry["reason"] = sim_str(row.first.c_str());
				entry["count"] = row.second;
				seasonal_refused.append(entry);
			}
			block["seasonal_credit_refused"] = seasonal_refused;
		}
		// §12.6.3-C (R6): FUNDO de capitalizacao do banco publico. Acumulados
		// e estoque por nacao (base do teto de 0,25% do PIB); o fluxo do dia e
		// o acumulado de CAIXA do mes sobrevivem ao save no meio do dia.
		block["capacity_fund_allocated"] = ws.capacity_fund_allocated;
		block["capacity_fund_treasury"] = ws.capacity_fund_treasury;
		block["capacity_fund_debt"] = ws.capacity_fund_debt;
		block["capacity_fund_events"] = ws.capacity_fund_events;
		block["capacity_fund_day"] = ws.capacity_fund_day;
		block["capacity_fund_today"] = ws.capacity_fund_today;
		block["capacity_fund_events_today"] =
			ws.capacity_fund_events_today;
		block["capacity_fund_month"] = ws.capacity_fund_month;
		Array fund_stock = make_array();
		for (const auto& row : ws.capacity_fund_stock) {
			Dictionary entry = make_object();
			entry["nation"] = sim_str(row.first.c_str());
			entry["value"] = row.second;
			fund_stock.append(entry);
		}
		block["capacity_fund_stock"] = fund_stock;
		Array fund_month = make_array();
		for (const auto& row : ws.capacity_fund_month_cash) {
			Dictionary entry = make_object();
			entry["nation"] = sim_str(row.first.c_str());
			entry["value"] = row.second;
			fund_month.append(entry);
		}
		block["capacity_fund_month_cash"] = fund_month;
		data["crisis"] = block;
	}
	// G (v24) — estado da safra por (cidade, produto, safra): ano do plantio,
	// fator de rendimento por fertilizante e o que já foi entregue na colheita
	// do ano. Só entram as entradas com estado (o plano em si é DEFINIÇÃO e vai
	// no bloco `definitions`).
	{
		Dictionary agriculture = make_object();
		agriculture["month_key"] = ws.agri_month_key;
		Array plans = make_array();
		for (const CropPlan& plan : ws.crop_plans) {
			Array seasons = make_array();
			bool touched = false;
			for (int index = 0; index < plan.season_count; ++index) {
				const CropSeasonState& state = plan.state[index];
				Dictionary item = make_object();
				item["planted_year"] = state.planted_year;
				item["yield_scale"] = state.yield_scale;
				item["harvest_yield_scale"] = state.harvest_yield_scale;
				item["fertilizer_t"] = state.fertilizer_t;
				item["harvest_year"] = state.harvest_year;
				item["delivered_t"] = state.delivered_t;
				item["loss_month_t"] = state.loss_month_t;
				item["loss_month_key"] = state.loss_month_key;
				// D-126 (v41): área da estação (plantada e congelada).
				item["planted_area_scale"] = state.planted_area_scale;
				item["harvest_area_scale"] = state.harvest_area_scale;
				if (state.planted_year != 0 || state.harvest_year != 0
						|| state.delivered_t != 0.0
						|| state.yield_scale != 1.0
						|| state.fertilizer_t != 0.0
						|| state.planted_area_scale != 1.0) {
					touched = true;
				}
				seasons.append(item);
			}
			if (!touched && plan.area_scale == 1.0) {
				continue;
			}
			Dictionary entry = make_object();
			entry["city"] = Value(plan.city);
			entry["product"] = Value(ws.product_names[
				static_cast<std::size_t>(plan.product)]);
			entry["area_scale"] = plan.area_scale;
			entry["seasons"] = seasons;
			plans.append(entry);
		}
		agriculture["plans"] = plans;
		data["agriculture"] = agriculture;
	}

	// G2 (v25) — ARMAZENAGEM: armazéns agregados por (cidade, tipo, dono) com
	// capacidade e estoque guardado. O mapeamento produto→tipo é DEFINIÇÃO e
	// não vai ao save (o StorageService reaplica do JSON/tabela no load).
	{
		Dictionary storage = make_object();
		Array sites = make_array();
		for (const StorageSite& site : ws.storage_sites) {
			Dictionary entry = make_object();
			entry["city"] = Value(site.city);
			entry["type"] = Value(storage_type_name(site.type)
				? storage_type_name(site.type) : "");
			entry["owner"] = Value(storage_scope_name(site.scope));
			entry["capacity_t"] = site.capacity_t;
			Array stock = make_array();
			for (std::size_t product = 0; product < site.stock.size();
					++product) {
				const double quantity = site.stock[product];
				const double inflow = product < site.inflow_stock.size()
					? site.inflow_stock[product] : 0.0;
				if (quantity <= 1e-9 && inflow <= 1e-9) {
					continue;
				}
				if (product >= static_cast<std::size_t>(ws.products)
						|| product >= ws.product_names.size()) {
					continue;
				}
				Dictionary item = make_object();
				item["product"] = Value(ws.product_names[product]);
				item["tons"] = std::max(0.0, quantity);
				item["inflow_t"] = std::max(0.0,
					std::min(inflow, std::max(0.0, quantity)));
				stock.append(item);
			}
			entry["stock"] = stock;
			sites.append(entry);
		}
		storage["sites"] = sites;
		storage["month_key"] = ws.storage_month_key;
		data["storage"] = storage;
	}

	// Lista canônica de produtos (id na posição do índice). O contrato é por
	// `order`; os 21 primeiros são os mesmos do save v3.
	Array product_names = make_array();
	for (int index = 0; index < ws.products; ++index) {
		product_names.append(String(core.product_name(index)));
	}
	data["products"] = product_names;

	Array produced = make_array();
	Array consumed = make_array();
	for (int index = 0; index < ws.products; ++index) {
		produced.append(ws.produced[index]);
		consumed.append(ws.consumed_total[index]);
	}
	data["produced_total"] = produced;
	data["consumed_total"] = consumed;

	city::write(data, ws, core);

	Array transit = make_array();
	for (const Shipment& shipment : ws.in_transit) {
		Dictionary entry = make_object();
		entry["to_city"] = sim_str(shipment.to_city.c_str());
		entry["product"] = shipment.product;
		entry["amount"] = shipment.amount;
		entry["arrival_day"] = shipment.arrival_day;
		// F4: reserva de frota do pedido (liberada na chegada).
		entry["fleet_nation"] = sim_str(shipment.fleet_nation.c_str());
		entry["fleet_trucks"] = shipment.fleet_trucks;
		entry["fleet_ships"] = shipment.fleet_ships;
		entry["fleet_planes"] = shipment.fleet_planes;
		entry["diesel"] = shipment.diesel;
		entry["jet_fuel"] = shipment.jet_fuel;
		// R8.5 iteracao 3: so' o embarque de compra internacional de veiculo
		// carrega o destino pool (OFF/save comum sem chave nova).
		if (!shipment.fleet_pool_id.empty()) {
			entry["fleet_pool_id"] =
				sim_str(shipment.fleet_pool_id.c_str());
		}
		transit.append(entry);
	}
	data["in_transit"] = transit;

	// F4: frota nacional. Uma entrada por nação, com a saúde por modal.
	Array fleets = make_array();
	for (const std::string& nation : ws.fleet_order) {
		const auto found = ws.fleets.find(nation);
		if (found == ws.fleets.end()) {
			continue;
		}
		const Fleet& fleet = found->second;
		Dictionary entry = make_object();
		entry["nation"] = sim_str(nation.c_str());
		entry["trucks"] = fleet.trucks;
		entry["ships"] = fleet.ships;
		entry["planes"] = fleet.planes;
		entry["target_trucks"] = fleet.target_trucks;
		entry["target_ships"] = fleet.target_ships;
		entry["target_planes"] = fleet.target_planes;
		entry["diesel"] = fleet.diesel;
		entry["diesel_target"] = fleet.diesel_target;
		entry["jet_fuel"] = fleet.jet_fuel;
		entry["jet_target"] = fleet.jet_target;
		entry["spare_parts"] = fleet.spare_parts;
		entry["health"] = Array{fleet.health[0], fleet.health[1], fleet.health[2]};
		entry["fuel_used_total"] = fleet.fuel_used_total;
		entry["fuel_bought_total"] = fleet.fuel_bought_total;
		entry["diesel_used_total"] = fleet.diesel_used_total;
		entry["jet_used_total"] = fleet.jet_used_total;
		entry["diesel_bought_total"] = fleet.diesel_bought_total;
		entry["jet_bought_total"] = fleet.jet_bought_total;
		entry["parts_used_total"] = fleet.parts_used_total;
		entry["vehicles_bought_total"] = fleet.vehicles_bought_total;
		entry["derived"] = fleet.derived;
		// R8.2 etapa 1 (rework.fleet_freight): contadores de frete da frota
		// dona, folhas nominais em ticks. So' gravados com a flag ON (OFF
		// bit a bit igual ao v51).
		if (ws.fleet_freight) {
			money_to_save(entry["freight_total"], fleet.freight_total,
				"fleets[*].freight_total");
			money_to_save(entry["freight_today"], fleet.freight_today,
				"fleets[*].freight_today");
		}
		if (ws.fleet_acquisition) {
			money_to_save(entry["capex_total"], fleet.capex_total,
				"fleets[*].capex_total");
		}
		fleets.append(entry);
	}
	data["fleets"] = fleets;
	if (ws.fleet_freight) {
		Dictionary fleet_world = make_object();
		money_to_save(fleet_world["freight_paid_total"],
			ws.fleet_freight_paid_total, "fleet.freight_paid_total");
		data["fleet"] = fleet_world;
	}

	// R8.1 (save v51, aditivo): pools de frota com dono. OFF nao serializa o
	// bloco (I7). Sem folha monetaria: so' quantidades fisicas do pool.
	if (ws.fleet_entities) {
		Array pools = make_array();
		for (const FleetEntity& entity : ws.fleet_pools) {
			Dictionary entry = make_object();
			entry["id"] = sim_str(entity.id.c_str());
			entry["owner_group_id"] = sim_str(entity.owner_group_id.c_str());
			entry["owner_kind"] = sim_str(entity.owner_kind.c_str());
			entry["owner_reason"] = sim_str(entity.owner_reason.c_str());
			entry["nation"] = sim_str(entity.nation.c_str());
			entry["base_city"] = sim_str(entity.base_city.c_str());
			entry["modal"] = sim_str(entity.modal.c_str());
			entry["cargo_class"] = sim_str(entity.cargo_class.c_str());
			entry["vehicles"] = entity.vehicles;
			entry["health"] = entity.health;
			entry["busy"] = entity.busy;
			entry["diesel"] = entity.diesel;
			entry["jet_fuel"] = entity.jet_fuel;
			entry["spare_parts"] = entity.spare_parts;
			if (ws.fleet_freight) {
				money_to_save(entry["freight_total"], entity.freight_total,
					"fleet_entities[*].freight_total");
				money_to_save(entry["freight_today"], entity.freight_today,
					"fleet_entities[*].freight_today");
			}
			if (ws.fleet_acquisition) {
				entry["month_baixas"] = entity.month_baixas;
				entry["prev_month_baixas"] = entity.prev_month_baixas;
			}
			pools.append(entry);
		}
		data["fleet_entities"] = pools;
	}

	finance::write(data, ws);
	power::write(data, ws);
	// F9 (save v11): grupos, fluxos, política de IDE, incentivos e confiança.
	Array groups = make_array();
	for (const Group& group : ws.groups) {
		Dictionary entry = make_object();
		entry["id"] = sim_str(group.id.c_str());
		entry["name"] = sim_str(group.name.c_str());
		entry["origin_nation"] = sim_str(group.origin_nation.c_str());
		entry["sector"] = sim_str(group.sector.c_str());
		// D-139 (leva 2): caixa e distribuível do grupo em `Money` - folhas do
		// manifesto escritas pela porta única do save.
		money_to_save(entry["cash"], group.cash, "groups[*].cash");
		money_to_save(entry["distributable"],
			group.distributable, "groups[*].distributable");
		entry["revenue_total"] = group.revenue_total;
		entry["profit_total"] = group.profit_total;
		entry["dividends_total"] = group.dividends_total;
		entry["taxes_total"] = group.taxes_total;
		entry["capex_total"] = group.capex_total;
		if (ws.fleet_freight) {
			money_to_save(entry["fleet_freight_total"],
				group.fleet_freight_total,
				"groups[*].fleet_freight_total");
			money_to_save(entry["fleet_freight_today"],
				group.fleet_freight_today,
				"groups[*].fleet_freight_today");
		}
		if (ws.fleet_acquisition) {
			money_to_save(entry["fleet_capex_total"],
				group.fleet_capex_total,
				"groups[*].fleet_capex_total");
			money_to_save(entry["fleet_capex_reserve"],
				group.fleet_capex_reserve,
				"groups[*].fleet_capex_reserve");
			entry["fleet_month_profit_base"] =
				group.fleet_month_profit_base;
		}
		entry["state_owned"] = group.state_owned;
		// C3 (D-107): o balanço do grupo ganha dívida de crédito e juro vencido.
		money_to_save(entry["debt"], group.debt, "groups[*].debt");
		entry["credit_arrears"] = group.credit_arrears;
		entry["credit_total"] = group.credit_total;
		entry["credit_repaid"] = group.credit_repaid;
		entry["credit_default_days"] = group.credit_default_days;
		entry["credit_defaults"] = group.credit_defaults;
		// D-126 (v41): prêmio de juro do capital de giro de crise.
		entry["credit_rate_add"] = group.credit_rate_add;
		entry["credit_renegotiations"] = group.credit_renegotiations;
		entry["credit_arrears_days"] = group.credit_arrears_days;
		if (ws.banks_rework.enabled) {
			// B5c: unica porta de ESCRITA de dinheiro no save.
			money_to_save(entry["bank_deposit"],
				group.bank_deposit, "groups[*].bank_deposit");
			entry["deposit_bank_id"] = sim_str(group.deposit_bank_id.c_str());
			// R2b1 (fix A1): divida POR CREDOR. Chave aditiva do v44,
			// ordenada por `bank_id` (o vetor ja' e' mantido ordenado; a
			// copia garante o save se um save antigo/entrada externa mudar a
			// ordem). Sem claims (save legado) a chave sai vazia e a
			// migracao do load reconstroi.
			Array claims = make_array();
			write_bank_claims(claims, group.debt_claims,
				"groups[*].debt_claims[*].principal");
			entry["debt_claims"] = claims;
		}
		Array by_host = make_array();
		for (const auto& row : group.profit_by_host) {
			Dictionary host = make_object();
			host["nation"] = sim_str(row.first.c_str());
			host["profit"] = row.second;
			by_host.append(host);
		}
		entry["profit_by_host"] = by_host;
		// R6 (aditivo): estado da reserva de capital de giro (media movel
		// simples das compras B2B do grupo). Save anterior carrega com a
		// janela vazia e reconstroi uma amostra por dia.
		entry["b2b_spend_today"] = group.b2b_spend_today;
		entry["b2b_spend_day"] = group.b2b_spend_day;
		entry["b2b_spend_window_pos"] = group.b2b_spend_window_pos;
		entry["b2b_spend_window_count"] = group.b2b_spend_window_count;
		entry["b2b_spend_window_sum"] = group.b2b_spend_window_sum;
		Array b2b_window = make_array();
		for (int slot = 0; slot < kGroupWorkingCapitalWindowDays; ++slot) {
			b2b_window.append(group.b2b_spend_window[slot]);
		}
		entry["b2b_spend_window"] = b2b_window;
		// §12 (R6, aditivo): credito de CAPACIDADE. O earmark do dia
		// (`credit_reopen_today`/`_day`) tem de sobreviver ao load no meio do
		// dia, senao o dividendo da fase fiscal captura o caixa do emprestimo.
		entry["credit_reopen_total"] = group.credit_reopen_total;
		entry["credit_reopen_outstanding"] = group.credit_reopen_outstanding;
		entry["credit_reopen_today"] = group.credit_reopen_today;
		entry["credit_reopen_count"] = group.credit_reopen_count;
		entry["credit_reopen_day"] = group.credit_reopen_day;
		// §13 (R6, aditivo): credito de SAFRA. So' grava quando ha estado,
		// para o caminho OFF manter o save byte-identico ao anterior. As tres
		// folhas monetarias sao `Money` e passam pela porta unica.
		if (group.credit_season_total.ticks > 0
				|| group.credit_season_outstanding.ticks > 0
				|| group.credit_season_today.ticks > 0
				|| group.credit_season_count > 0
				|| group.credit_season_day >= 0) {
			money_to_save(entry["credit_season_total"],
				group.credit_season_total,
				"groups[*].credit_season_total");
			money_to_save(entry["credit_season_outstanding"],
				group.credit_season_outstanding,
				"groups[*].credit_season_outstanding");
			money_to_save(entry["credit_season_today"],
				group.credit_season_today,
				"groups[*].credit_season_today");
			entry["credit_season_count"] = group.credit_season_count;
			entry["credit_season_day"] = group.credit_season_day;
		}
		groups.append(entry);
	}
	data["groups"] = groups;
	// Ordem determinística por nação (o mapa é unordered; iterar direto mudaria
	// a ordem do array a cada load e quebraria o round-trip byte a byte).
	Array group_flows = make_array();
	std::vector<std::string> group_flow_keys;
	group_flow_keys.reserve(ws.group_flows.size());
	for (const auto& row : ws.group_flows) {
		group_flow_keys.push_back(row.first);
	}
	std::sort(group_flow_keys.begin(), group_flow_keys.end());
	for (const std::string& nation : group_flow_keys) {
		const GroupFlow& flow = ws.group_flows.at(nation);
		Dictionary entry = make_object();
		entry["nation"] = sim_str(nation.c_str());
		entry["repatriated_out"] = flow.repatriated_out;
		entry["repatriated_in"] = flow.repatriated_in;
		entry["dividends"] = flow.dividends;
		entry["taxes"] = flow.taxes;
		entry["subsidy"] = flow.subsidy;
		group_flows.append(entry);
	}
	data["group_flows"] = group_flows;
	Array fdi_policies = make_array();
	for (const FdiPolicy& policy : ws.fdi_policies) {
		Dictionary entry = make_object();
		entry["nation"] = sim_str(policy.nation.c_str());
		entry["sector"] = sim_str(policy.sector.c_str());
		entry["mode"] = policy.mode;
		entry["min_local"] = policy.min_local;
		fdi_policies.append(entry);
	}
	data["fdi_policies"] = fdi_policies;
	Array incentives = make_array();
	for (const SectorIncentive& incentive : ws.incentives) {
		Dictionary entry = make_object();
		entry["nation"] = sim_str(incentive.nation.c_str());
		entry["sector"] = sim_str(incentive.sector.c_str());
		entry["tax_holiday"] = incentive.tax_holiday;
		entry["subsidy"] = incentive.subsidy;
		incentives.append(entry);
	}
	data["sector_incentives"] = incentives;
	// Ordem determinística por nação (unordered_map -> array estável).
	Array confidence = make_array();
	std::vector<std::string> confidence_keys;
	confidence_keys.reserve(ws.confidence.size());
	for (const auto& row : ws.confidence) {
		confidence_keys.push_back(row.first);
	}
	std::sort(confidence_keys.begin(), confidence_keys.end());
	for (const std::string& nation : confidence_keys) {
		Dictionary entry = make_object();
		entry["nation"] = sim_str(nation.c_str());
		entry["value"] = ws.confidence.at(nation);
		const auto penalty = ws.confidence_penalty_day.find(nation);
		entry["penalty_day"] = penalty == ws.confidence_penalty_day.end()
			? 0 : penalty->second;
		confidence.append(entry);
	}
	data["confidence"] = confidence;
	// F7: política salarial (save v9). `minimum_wages` por nação (ausente/0 =
	// piso desligado) e a rigidez diária configurável. Ordem por nação.
	Array minimum_wages = make_array();
	std::vector<std::string> wage_keys;
	wage_keys.reserve(ws.minimum_wages.size());
	for (const auto& row : ws.minimum_wages) {
		if (row.second > 0.0) {
			wage_keys.push_back(row.first);
		}
	}
	std::sort(wage_keys.begin(), wage_keys.end());
	for (const std::string& nation_tag : wage_keys) {
		Dictionary entry = make_object();
		entry["nation"] = sim_str(nation_tag.c_str());
		entry["value"] = ws.minimum_wages.at(nation_tag);
		minimum_wages.append(entry);
	}
	data["minimum_wages"] = minimum_wages;
	data["wage_rigidity"] = ws.wage_rigidity;

	// Portos: identidade + capacidade/fila/obra. Campos aditivos (v3 continua
	// válido; save anterior não tem a chave e o loader mantém os portos do
	// mundo, recalculando a capacidade).
	Array ports = make_array();
	for (const Port& port : ws.ports) {
		Dictionary entry = make_object();
		entry["id"] = sim_str(port.id.c_str());
		entry["name"] = sim_str(port.name.c_str());
		entry["nation"] = sim_str(port.nation.c_str());
		entry["landmass"] = sim_str(port.landmass.c_str());
		entry["host_city"] = sim_str(port.host_city.c_str());
		entry["x"] = port.center.x;
		entry["y"] = port.center.y;
		entry["base_capacity_t_per_day"] = port.base_capacity_t_per_day;
		entry["capacity_t_per_day"] = port.capacity_t_per_day;
		entry["pending_capacity_t_per_day"] = port.pending_capacity_t_per_day;
		entry["pending_days"] = port.pending_days;
		ports.append(entry);
	}
	data["ports"] = ports;
	// G2 (save aditivo, sem bump): cache mensal do piso de demanda potencial.
	// Esparso (só células não nulas) para não inflar o arquivo; ausente quando
	// o piso não rodou (brain/piso desligado) e em saves antigos.
	if (potential_cache != nullptr && potential_cache->needs_loaded
			&& potential_cache->day >= 0 && potential_cache->cities > 0
			&& potential_cache->products > 0
			&& potential_cache->values.size()
				== static_cast<std::size_t>(potential_cache->cities)
					* static_cast<std::size_t>(
						potential_cache->products)) {
		Dictionary floor = make_object();
		floor["day"] = potential_cache->day;
		floor["cities"] = potential_cache->cities;
		floor["products"] = potential_cache->products;
		floor["recipes"] = static_cast<long long>(potential_cache->recipes);
		floor["needs_levels"] =
			static_cast<long long>(potential_cache->needs_levels);
		floor["government_products"] =
			static_cast<long long>(potential_cache->government_products);
		floor["durable_decay"] = potential_cache->durable_decay;
		floor["discount"] = potential_cache->discount;
		floor["cap"] = potential_cache->cap;
		Array entries = make_array();
		const int products = potential_cache->products;
		for (std::size_t cell = 0; cell < potential_cache->values.size();
				++cell) {
			const double value = potential_cache->values[cell];
			if (value == 0.0) {
				continue;  // esparso: zero é ausência de piso
			}
			Array cell_value = make_array();
			cell_value.append(static_cast<long long>(
				static_cast<int>(cell) / products));
			cell_value.append(static_cast<long long>(
				static_cast<int>(cell) % products));
			cell_value.append(value);
			entries.append(cell_value);
		}
		floor["values"] = entries;
		data["potential_cache"] = floor;
	}
	// R3e (save v45): BoP/fx_private. So entra com a flag `bop` ligada; um save
	// OFF continua com o mesmo conteudo do v44 (o arquivo v45 muda apenas o
	// campo `version`; nenhum bloco novo e' gravado).
	if (ws.external_rework.bop) {
		Dictionary block = make_object();
		block["version"] = 1;
		block["day"] = static_cast<long long>(ws.bop.day);
		block["closed_day"] = static_cast<long long>(ws.bop.closed_day);
		const auto put_map = [](Dictionary& target, const char* key,
				const std::map<std::string, double>& values) {
			Dictionary out = make_object();
			for (const auto& row : values) {
				out[sim_str(row.first.c_str())] = row.second;
			}
			target[key] = out;
		};
		put_map(block, "ca", ws.bop.ca);
		put_map(block, "ka", ws.bop.ka);
		put_map(block, "dr", ws.bop.dr);
		put_map(block, "df", ws.bop.df);
		put_map(block, "ca_currency", ws.bop.ca_currency);
		put_map(block, "ka_currency", ws.bop.ka_currency);
		put_map(block, "dr_currency", ws.bop.dr_currency);
		put_map(block, "df_currency", ws.bop.df_currency);
		put_map(block, "ca_day", ws.bop.ca_day);
		put_map(block, "ka_day", ws.bop.ka_day);
		put_map(block, "dr_day", ws.bop.dr_day);
		put_map(block, "df_day", ws.bop.df_day);
		put_map(block, "ca_currency_day", ws.bop.ca_currency_day);
		put_map(block, "ka_currency_day", ws.bop.ka_currency_day);
		put_map(block, "dr_currency_day", ws.bop.dr_currency_day);
		put_map(block, "df_currency_day", ws.bop.df_currency_day);
		put_map(block, "flow_day", ws.bop.flow_day);
		put_map(block, "fx_private", ws.bop.fx_private);
		put_map(block, "settlement", ws.bop.settlement);
		put_map(block, "settlement_day", ws.bop.settlement_day);
		put_map(block, "fx_private_shortfall", ws.bop.fx_private_shortfall);
		put_map(block, "fx_private_shortfall_day",
			ws.bop.fx_private_shortfall_day);
		block["foreign_start"] = ws.bop.foreign_start;
		block["dx_day"] = ws.bop.dx_day;
		block["identity_residual"] = ws.bop.identity_residual;
		block["mirror_residual"] = ws.bop.mirror_residual;
		block["max_abs_residual"] = ws.bop.max_abs_residual;
		block["nation_residual_day"] = ws.bop.nation_residual_day;
		block["nation_residual_worst"] =
			sim_str(ws.bop.nation_residual_worst.c_str());
		block["max_abs_nation_residual"] = ws.bop.max_abs_nation_residual;
		block["nation_violations"] =
			static_cast<long long>(ws.bop.nation_violations);
		block["violations"] = static_cast<long long>(ws.bop.violations);
		block["unclosed"] = ws.bop.unclosed;
		block["reserves_financing_day"] = ws.bop.reserves_financing_day;
		block["gold_swap_day"] = ws.bop.gold_swap_day;
		data["bop"] = block;
	}
	// H5 (D-ESC-28): estado EXATO da ancora da comida. O `initialize_world`
	// multiplica `base_prices` dos alimentos por `applied` (definicao mutada no
	// boot, nao uma definicao pura do goods.json). Sem bloco, o load refazia
	// `base_prices` do catalogo (sem o k) e o preco do dia seguinte divergia no
	// RT (`base` entra no piso de custo e no passo diario do `phase_prices`).
	// So' entra com a flag ON: um save OFF continua byte-identico ao anterior.
	if (ws.food_price_anchor) {
		Dictionary block = make_object();
		block["version"] = 1;
		block["applied"] = ws.food_price_anchor_applied;
		block["solvency"] = ws.food_price_anchor_solvency;
		block["binding_nation"] =
			sim_str(ws.food_price_anchor_binding_nation.c_str());
		block["solvency_bound"] = ws.food_price_anchor_solvency_bound;
		block["solvency_above_one"] = ws.food_price_anchor_solvency_above_one;
		block["applied_done"] = ws.food_price_anchor_applied_done;
		Array prices = make_array();
		for (int index = 0; index < ws.products; ++index) {
			prices.append(ws.base_prices[index]);
		}
		block["base_prices"] = prices;
		data["food_price_anchor"] = block;
	}
	// R3e (save v45): anel do MA30 do preco mundial (divida do R3c). So entra
	// com `world_trade`; a flag OFF mantem o save anterior. Inclui o ultimo
	// fornecedor e a base do yoy para o matching continuar identico no load.
	if (ws.external_rework.world_trade) {
		Dictionary block = make_object();
		block["version"] = 1;
		block["products"] = static_cast<long long>(ws.world_price.products);
		block["min_volume_share"] = ws.world_price.min_volume_share;
		Array products = make_array();
		for (int product = 0; product < ws.world_price.products; ++product) {
			const std::size_t index = static_cast<std::size_t>(product);
			Dictionary entry = make_object();
			Array ring = make_array();
			for (const WorldPrice::Day& day : ws.world_price.ring[index]) {
				Array row = make_array();
				row.append(static_cast<long long>(day.day));
				row.append(day.has_data);
				row.append(day.value);
				row.append(day.volume);
				row.append(day.unit);
				row.append(day.p10);
				row.append(day.p90);
				row.append(day.unserved);
				row.append(static_cast<long long>(day.txns));
				ring.append(row);
			}
			entry["ring"] = ring;
			entry["day_value"] = ws.world_price.day_value[index];
			entry["day_volume"] = ws.world_price.day_volume[index];
			entry["day_unserved"] = ws.world_price.day_unserved[index];
			entry["day_txns"] = static_cast<long long>(
				ws.world_price.day_txns[index]);
			Array units = make_array();
			for (double value : ws.world_price.day_units[index]) {
				units.append(value);
			}
			entry["day_units"] = units;
			entry["yoy_start_ma30"] = ws.world_price.yoy_start_ma30[index];
			entry["yoy_start_day"] = static_cast<long long>(
				ws.world_price.yoy_start_day[index]);
			products.append(entry);
		}
		block["products_ring"] = products;
		Array suppliers = make_array();
		for (const auto& row : ws.world_price.last_supplier) {
			Array pair = make_array();
			pair.append(sim_str(row.first.c_str()));
			pair.append(sim_str(row.second.c_str()));
			suppliers.append(pair);
		}
		block["last_supplier"] = suppliers;
		Array history = make_array();
		for (const auto& row : ws.world_price.supplier_history) {
			Array entries = make_array();
			for (const WorldPrice::SupplierEntry& item : row.second) {
				Array pair = make_array();
				pair.append(static_cast<long long>(item.day));
				pair.append(sim_str(item.seller.c_str()));
				entries.append(pair);
			}
			Array pair = make_array();
			pair.append(sim_str(row.first.c_str()));
			pair.append(entries);
			history.append(pair);
		}
		block["supplier_history"] = history;
		Array changes = make_array();
		for (const auto& row : ws.world_price.supplier_change) {
			Array entry = make_array();
			entry.append(sim_str(row.first.c_str()));
			entry.append(static_cast<long long>(row.second.day));
			entry.append(sim_str(row.second.from.c_str()));
			changes.append(entry);
		}
		block["supplier_change"] = changes;
		Array flips = make_array();
		for (const auto& row : ws.world_price.flip_flop_day) {
			Array pair = make_array();
			pair.append(sim_str(row.first.c_str()));
			pair.append(static_cast<long long>(row.second));
			flips.append(pair);
		}
		block["flip_flop_day"] = flips;
		data["world_price"] = block;
	}
	// ESCALA §19.13 (b2b_v1): contadores do dia do canal de fluxo. Bloco
	// aditivo e ESPARSO (so' produto com valor); OFF nao grava nada e o save
	// continua byte-identico. O contador entra no digest (save+status).
	if (ws.external_rework.b2b_v1
			&& ws.external_rework.national_layer
			&& ws.external_rework.world_trade) {
		Dictionary block = make_object();
		block["version"] = 1;
		block["day"] = static_cast<long long>(ws.day);
		const std::size_t count = static_cast<std::size_t>(
			std::max(0, ws.products));
		const auto put = [&block, count](const char* key,
				const std::vector<double>& values) {
			Array rows = make_array();
			const std::size_t limit = std::min(count, values.size());
			for (std::size_t product = 0; product < limit; ++product) {
				if (values[product] == 0.0) {
					continue;
				}
				Array row = make_array();
				row.append(static_cast<long long>(product));
				row.append(values[product]);
				rows.append(row);
			}
			block[key] = rows;
		};
		put("demand_t", ws.b2b_demand_t);
		put("posted_t", ws.b2b_posted_t);
		put("matched_national_t", ws.b2b_matched_national_t);
		put("matched_world_t", ws.b2b_matched_world_t);
		put("matched_value", ws.b2b_matched_value);
		// a2: valor executado por camada e a decomposicao FOB/frete.
		put("matched_value_national", ws.b2b_matched_value_national);
		put("matched_value_world", ws.b2b_matched_value_world);
		put("matched_fob_national", ws.b2b_matched_fob_national);
		put("matched_fob_world", ws.b2b_matched_fob_world);
		put("matched_freight_national", ws.b2b_matched_freight_national);
		put("matched_freight_world", ws.b2b_matched_freight_world);
		// a1: janela do fator (vazia = caminho de 1 dia).
		block["window_cover"] = static_cast<long long>(
			ws.b2b_window_cover);
		block["window_pos"] = static_cast<long long>(ws.b2b_window_pos);
		block["window_filled"] = static_cast<long long>(
			ws.b2b_window_filled);
		block["agri_window_pos"] = static_cast<long long>(
			ws.agri_window_pos);
		block["agri_window_filled"] = static_cast<long long>(
			ws.agri_window_filled);
		block["agri_window_day"] = static_cast<long long>(
			ws.agri_window_day);
		{
			Array posted_window = make_array();
			for (const double value : ws.b2b_posted_window) {
				posted_window.append(value);
			}
			block["posted_window"] = posted_window;
			Array matched_window = make_array();
			for (const double value : ws.b2b_matched_window) {
				matched_window.append(value);
			}
			block["matched_window"] = matched_window;
			const auto put_window_map = [&block](
					const char* key,
					const std::map<std::string,
						std::vector<double>>& rows) {
				Dictionary out = make_object();
				for (const auto& row : rows) {
					Array values = make_array();
					for (const double value : row.second) {
						values.append(value);
					}
					out[sim_str(row.first.c_str())] = values;
				}
				block[key] = out;
			};
			put_window_map("agri_posted_window",
				ws.agri_posted_window);
			put_window_map("agri_consumed_window",
				ws.agri_consumed_window);
		}
		put("blocked_port_t", ws.b2b_blocked_port_t);
		put("blocked_cash_t", ws.b2b_blocked_cash_t);
		put("blocked_cash_value", ws.b2b_blocked_cash_value);
		put("blocked_fleet_t", ws.b2b_blocked_fleet_t);
		put("import_residual_t", ws.b2b_import_residual_t);
		data["b2b"] = block;
	}
	return data;
}

// Restaura o estado do cenário a partir de to_dict() (load + migrações).
void from_value(WorldState& ws, SimCore& core, const Dictionary& data,
		PotentialDemandCache* potential_cache) {
	// D-140 (QA b): cada load começa declarando que NÃO houve recusa; as três
	// saídas de recusa abaixo marcam `ws.load_refused` e o tick deixa de
	// auto-inicializar o cenário por cima do documento inválido.
	ws.load_refused = false;
	// Recusa save de versão futura (maior que a que este binário conhece).
	const int version = int(data.get("version", 0));
	if (version > kSaveVersion) {
		ws.active = false;
		ws.load_refused = true;
		return;
	}
	// B5c (doc §5.2): o diagnostico de dinheiro vale para ESTE load.
	reset_money_load_diagnostics();
	// BORDA (v48, doc §5.1): `money_scale`/`money_paths_version` sao
	// obrigatorios e validados. Escala diferente ou manifesto do futuro =
	// recusa fatal (o mundo nao fica ativo), nunca conversao silenciosa.
	if (version >= 48) {
		const long long scale =
			static_cast<long long>(data.get("money_scale", 0));
		const int paths_version = int(data.get("money_paths_version", 0));
		if (scale != static_cast<long long>(kMoneyScale)
				|| paths_version < 1
				|| paths_version > money_paths().version) {
			money_load_diagnostics().code = kMoneyScaleMismatch;
			money_load_diagnostics().path = "money_scale";
			money_load_diagnostics().detail =
				"money_scale=" + std::to_string(scale)
				+ " money_paths_version=" + std::to_string(paths_version)
				+ " (esperado " + std::to_string(kMoneyScale) + "/"
				+ std::to_string(money_paths().version) + ")";
			money_load_diagnostics().errors += 1;
			ws.active = false;
			ws.load_refused = true;
			return;
		}
	}
	// R3.0/R3a: a sonda e os acumuladores nacionais sao estado de RUNTIME
	// (fora do save). Zerar no load evita que totais da instancia anterior
	// sobrevivam quando o mesmo `WorldState` recebe um save; `enabled` (vindo
	// das flags) e preservado por `reset_all`. Nenhuma chave do save muda.
	ws.r3.reset_all();
	ws.world_price.reset();
	// ESCALA §19.13 (b2b_v1): contadores do canal sao derivados do bloco
	// aditivo; um save sem o bloco (ou com a flag OFF) nao ganha estado.
	ws.b2b_demand_t.clear();
	ws.b2b_posted_t.clear();
	ws.b2b_matched_national_t.clear();
	ws.b2b_matched_world_t.clear();
	ws.b2b_matched_value.clear();
	ws.b2b_matched_value_national.clear();
	ws.b2b_matched_value_world.clear();
	ws.b2b_matched_fob_national.clear();
	ws.b2b_matched_fob_world.clear();
	ws.b2b_matched_freight_national.clear();
	ws.b2b_matched_freight_world.clear();
	ws.b2b_posted_window.clear();
	ws.b2b_matched_window.clear();
	ws.b2b_window_cover = 0;
	ws.b2b_window_pos = 0;
	ws.b2b_window_filled = 0;
	ws.agri_posted_window.clear();
	ws.agri_consumed_window.clear();
	ws.agri_window_pos = 0;
	ws.agri_window_filled = 0;
	ws.agri_window_day = -1;
	ws.b2b_blocked_port_t.clear();
	ws.b2b_blocked_cash_t.clear();
	ws.b2b_blocked_cash_value.clear();
	ws.b2b_blocked_fleet_t.clear();
	ws.b2b_import_residual_t.clear();
	// FB b2: o marcador do bloco industrial e' derivado do save; recomeca -1
	// em todo load (nunca herda da instancia anterior).
	ws.investment_industry_day = -1;
	// R3b: a base de rateio da rampa do `transport_cash` tambem e runtime puro;
	// o estoque legado (que E serializado) continua no save e sera devolvido
	// conforme a atividade de frete medida daqui em diante.
	ws.freight_owner_activity.clear();
	// R3e (v45): BoP/fx_private e o anel do preco mundial. Um save v44 nao tem
	// as chaves: os dois ficam vazios (nada e' semeado para tras). A leitura
	// respeita a flag corrente: um save ON carregado com a flag OFF continua
	// inerte (o mundo do OFF nao ganha estado).
	ws.bop.reset_all();
	ws.bop.enabled = ws.external_rework.bop;
	// R5f: estado da trajetoria. Um save v46 sem a chave (ou com a flag OFF)
	// nao ganha estado; com a flag ON o bloco so' e' aceito com `ready` e a
	// ancora preenchida (marcador de prontidao, licao R5d). Divergencia vira
	// `migration_load_errors`, nunca correcao silenciosa.
	ws.migration_anchor_u0.clear();
	ws.migration_anchor_day = -1;
	ws.migration_anchor_base_year = 0;
	ws.migration_capped_months = 0;
	ws.migration_capped_nation.clear();
	ws.migration_unallocated_total = 0.0;
	ws.migration_flow_last = 0.0;
	ws.migration_flow_last_day = -1;
	ws.migration_diag.clear();
	ws.migration_load_errors = 0;
	// R6b: o marcador de semeadura do canal de servicos e' derivado do bloco
	// aditivo do save; recomeca FALSO em todo load (nunca herda da instancia).
	ws.services_demand_ready = false;
	if (ws.people_rework.migration && data.has("migration_trajectory")) {
		const Dictionary block = data.get("migration_trajectory", Dictionary());
		const bool ready = bool(block.get("ready", false));
		const int anchor_day = int(block.get("anchor_day", -1));
		const Dictionary nations = block.get("nations", Dictionary());
		if (!ready || anchor_day < 0 || nations.is_empty()) {
			++ws.migration_load_errors;
		} else {
			ws.migration_anchor_day = anchor_day;
			ws.migration_anchor_base_year = int(
				block.get("base_year", 0));
			for (const auto& row : nations.entries()) {
				if (row.first.empty() || row.second.get_type() == Variant::NIL) {
					++ws.migration_load_errors;
					continue;
				}
				const double u0 = double(row.second);
				if (!std::isfinite(u0) || u0 < 0.0 || u0 > 1.0) {
					++ws.migration_load_errors;
					continue;
				}
				ws.migration_anchor_u0[row.first] = u0;
			}
			ws.migration_capped_months = std::max(0,
				int(block.get("capped_months", 0)));
			const Value& capped = block.get(
				"capped_by_nation", Value());
			if (capped.get_type() == Value::DICTIONARY) {
				for (const auto& row : capped.entries()) {
					if (row.first.empty()
							|| row.second.get_type() == Variant::NIL) {
						++ws.migration_load_errors;
						continue;
					}
					ws.migration_capped_nation[row.first] =
						std::max(0, int(row.second));
				}
			}
			ws.migration_unallocated_total = std::max(0.0,
				double(block.get("unallocated", 0.0)));
			ws.migration_flow_last = double(
				block.get("flow_last", 0.0));
			ws.migration_flow_last_day = int(
				block.get("flow_last_day", -1));
			if (ws.migration_anchor_u0.empty()) {
				++ws.migration_load_errors;
			}
		}
	}
	if (version >= 45 && ws.external_rework.bop && data.has("bop")) {
		const Dictionary block = data.get("bop", Dictionary());
		const auto read_map = [](const Value& value,
				std::map<std::string, double>& out) {
			out.clear();
			if (value.get_type() != Value::DICTIONARY) {
				return;
			}
			for (const auto& row : value.entries()) {
				out[row.first] = double(row.second);
			}
		};
		read_map(block.get("ca", Value()), ws.bop.ca);
		read_map(block.get("ka", Value()), ws.bop.ka);
		read_map(block.get("dr", Value()), ws.bop.dr);
		read_map(block.get("df", Value()), ws.bop.df);
		read_map(block.get("ca_currency", Value()), ws.bop.ca_currency);
		read_map(block.get("ka_currency", Value()), ws.bop.ka_currency);
		read_map(block.get("dr_currency", Value()), ws.bop.dr_currency);
		read_map(block.get("df_currency", Value()), ws.bop.df_currency);
		read_map(block.get("ca_day", Value()), ws.bop.ca_day);
		read_map(block.get("ka_day", Value()), ws.bop.ka_day);
		read_map(block.get("dr_day", Value()), ws.bop.dr_day);
		read_map(block.get("df_day", Value()), ws.bop.df_day);
		read_map(block.get("ca_currency_day", Value()),
			ws.bop.ca_currency_day);
		read_map(block.get("ka_currency_day", Value()),
			ws.bop.ka_currency_day);
		read_map(block.get("dr_currency_day", Value()),
			ws.bop.dr_currency_day);
		read_map(block.get("df_currency_day", Value()),
			ws.bop.df_currency_day);
		read_map(block.get("flow_day", Value()), ws.bop.flow_day);
		read_map(block.get("fx_private", Value()), ws.bop.fx_private);
		read_map(block.get("settlement", Value()), ws.bop.settlement);
		read_map(block.get("settlement_day", Value()), ws.bop.settlement_day);
		read_map(block.get("fx_private_shortfall", Value()),
			ws.bop.fx_private_shortfall);
		read_map(block.get("fx_private_shortfall_day", Value()),
			ws.bop.fx_private_shortfall_day);
		ws.bop.day = int(block.get("day", -1));
		ws.bop.closed_day = int(block.get("closed_day", -1));
		ws.bop.foreign_start = double(block.get("foreign_start", 0.0));
		ws.bop.dx_day = double(block.get("dx_day", 0.0));
		ws.bop.identity_residual =
			double(block.get("identity_residual", 0.0));
		ws.bop.mirror_residual =
			double(block.get("mirror_residual", 0.0));
		ws.bop.max_abs_residual =
			double(block.get("max_abs_residual", 0.0));
		ws.bop.nation_residual_day =
			double(block.get("nation_residual_day", 0.0));
		ws.bop.nation_residual_worst = std::string(
			String(block.get("nation_residual_worst", String())).utf8().get_data());
		ws.bop.max_abs_nation_residual =
			double(block.get("max_abs_nation_residual", 0.0));
		ws.bop.nation_violations = int(block.get("nation_violations", 0));
		ws.bop.violations = int(block.get("violations", 0));
		ws.bop.unclosed = bool(block.get("unclosed", false));
		ws.bop.reserves_financing_day =
			double(block.get("reserves_financing_day", 0.0));
		ws.bop.gold_swap_day = double(block.get("gold_swap_day", 0.0));
	}
	// H5 (D-ESC-28): restaura o estado EXATO da ancora da comida (o `applied`
	// efetivo e os `base_prices` ja' re-escalados), em vez de refazer as
	// definicoes do catalogo. Layout verificado: so' restaura com o array
	// completo do catalogo ativo; save sem o bloco (antigo/OFF) mantem o
	// comportamento anterior (nenhuma migracao silenciosa).
	if (ws.food_price_anchor && data.has("food_price_anchor")) {
		const Dictionary block = data.get("food_price_anchor", Dictionary());
		const Array prices = block.get("base_prices", Array());
		if (prices.size() == ws.products) {
			for (int index = 0; index < ws.products; ++index) {
				const double value = double(prices[index]);
				if (std::isfinite(value)) {
					ws.base_prices[index] = value;
				}
			}
			const double applied = double(block.get("applied",
				ws.food_price_anchor_applied));
			if (std::isfinite(applied) && applied > 0.0) {
				ws.food_price_anchor_applied = applied;
			}
			ws.food_price_anchor_solvency = double(block.get("solvency",
				ws.food_price_anchor_solvency));
			ws.food_price_anchor_binding_nation = std::string(
				String(block.get("binding_nation", String())).utf8().get_data());
			ws.food_price_anchor_solvency_bound = bool(block.get(
				"solvency_bound", ws.food_price_anchor_solvency_bound));
			ws.food_price_anchor_solvency_above_one = bool(block.get(
				"solvency_above_one",
				ws.food_price_anchor_solvency_above_one));
			ws.food_price_anchor_applied_done = bool(block.get(
				"applied_done", ws.food_price_anchor_applied_done));
		}
	}
	if (version >= 45 && ws.external_rework.world_trade
			&& data.has("world_price")) {
		const Dictionary block = data.get("world_price", Dictionary());
		const int count = std::max(0, int(block.get("products", 0)));
		ws.world_price.ensure(count);
		ws.world_price.products = count;
		ws.world_price.min_volume_share = std::clamp(
			double(block.get("min_volume_share", WorldPrice::kMinVolumeShare)),
			0.0, 1.0);
		const Array rows = block.get("products_ring", Array());
		for (int product = 0; product < count; ++product) {
			const std::size_t index = static_cast<std::size_t>(product);
			if (index >= ws.world_price.ring.size()) {
				break;
			}
			ws.world_price.ring[index].clear();
			if (product >= rows.size()) {
				continue;
			}
			const Dictionary entry = rows[product];
			const Array ring = entry.get("ring", Array());
			for (int item = 0; item < ring.size(); ++item) {
				const Array row = ring[item];
				if (row.size() < 9) {
					continue;
				}
				WorldPrice::Day day;
				day.day = int(row[0]);
				day.has_data = bool(row[1]);
				day.value = double(row[2]);
				day.volume = double(row[3]);
				day.unit = double(row[4]);
				day.p10 = double(row[5]);
				day.p90 = double(row[6]);
				day.unserved = double(row[7]);
				day.txns = int(row[8]);
				ws.world_price.ring[index].push_back(day);
			}
			while (static_cast<int>(ws.world_price.ring[index].size())
					> WorldPrice::kWindowDays) {
				ws.world_price.ring[index].erase(
					ws.world_price.ring[index].begin());
			}
			ws.world_price.day_value[index] =
				double(entry.get("day_value", 0.0));
			ws.world_price.day_volume[index] =
				double(entry.get("day_volume", 0.0));
			ws.world_price.day_unserved[index] =
				double(entry.get("day_unserved", 0.0));
			ws.world_price.day_txns[index] = int(entry.get("day_txns", 0));
			const Array units = entry.get("day_units", Array());
			ws.world_price.day_units[index].clear();
			for (int unit = 0; unit < units.size(); ++unit) {
				ws.world_price.day_units[index].push_back(double(units[unit]));
			}
			if (index < ws.world_price.yoy_start_ma30.size()) {
				ws.world_price.yoy_start_ma30[index] =
					double(entry.get("yoy_start_ma30", 0.0));
			}
			if (index < ws.world_price.yoy_start_day.size()) {
				ws.world_price.yoy_start_day[index] =
					int(entry.get("yoy_start_day", -1));
			}
		}
		ws.world_price.last_supplier.clear();
		const Array suppliers = block.get("last_supplier", Array());
		for (int item = 0; item < suppliers.size(); ++item) {
			const Array pair = suppliers[item];
			if (pair.size() != 2) {
				continue;
			}
			ws.world_price.last_supplier[
				std::string(String(pair[0]).utf8().get_data())] =
				std::string(String(pair[1]).utf8().get_data());
		}
		ws.world_price.supplier_history.clear();
		const Array history = block.get("supplier_history", Array());
		for (int item = 0; item < history.size(); ++item) {
			const Array pair = history[item];
			if (pair.size() != 2) {
				continue;
			}
			const std::string key(String(pair[0]).utf8().get_data());
			const Array entries = pair[1];
			std::vector<WorldPrice::SupplierEntry>& out =
				ws.world_price.supplier_history[key];
			for (int sub = 0; sub < entries.size(); ++sub) {
				const Array entry = entries[sub];
				if (entry.size() != 2) {
					continue;
				}
				WorldPrice::SupplierEntry row;
				row.day = int(entry[0]);
				row.seller = std::string(String(entry[1]).utf8().get_data());
				out.push_back(row);
			}
		}
		ws.world_price.supplier_change.clear();
		const Array changes = block.get("supplier_change", Array());
		for (int item = 0; item < changes.size(); ++item) {
			const Array entry = changes[item];
			if (entry.size() != 3) {
				continue;
			}
			WorldPrice::SupplierChange row;
			row.day = int(entry[1]);
			row.from = std::string(String(entry[2]).utf8().get_data());
			ws.world_price.supplier_change[
				std::string(String(entry[0]).utf8().get_data())] = row;
		}
		ws.world_price.flip_flop_day.clear();
		const Array flips = block.get("flip_flop_day", Array());
		for (int item = 0; item < flips.size(); ++item) {
			const Array pair = flips[item];
			if (pair.size() != 2) {
				continue;
			}
			ws.world_price.flip_flop_day[
				std::string(String(pair[0]).utf8().get_data())] = int(pair[1]);
		}
	}
	// ESCALA §19.13 (b2b_v1): contadores esparsos do canal de fluxo. So' com
	// a flag ON e bloco presente; nunca semeia para tras.
	if (version >= 47 && ws.external_rework.b2b_v1
			&& ws.external_rework.national_layer
			&& ws.external_rework.world_trade
			&& data.has("b2b")) {
		const Dictionary block = data.get("b2b", Dictionary());
		const std::size_t count = static_cast<std::size_t>(
			std::max(0, ws.products));
		const auto read = [&block, count](const char* key,
				std::vector<double>& out) {
			out.assign(count, 0.0);
			const Array rows = block.get(key, Array());
			for (int item = 0; item < rows.size(); ++item) {
				const Array row = rows[item];
				if (row.size() != 2) {
					continue;
				}
				const int product = int(row[0]);
				if (product < 0
						|| static_cast<std::size_t>(product) >= count) {
					continue;
				}
				const double value = double(row[1]);
				out[static_cast<std::size_t>(product)] =
					std::isfinite(value) ? value : 0.0;
			}
		};
		read("demand_t", ws.b2b_demand_t);
		read("posted_t", ws.b2b_posted_t);
		read("matched_national_t", ws.b2b_matched_national_t);
		read("matched_world_t", ws.b2b_matched_world_t);
		read("matched_value", ws.b2b_matched_value);
		read("matched_value_national", ws.b2b_matched_value_national);
		read("matched_value_world", ws.b2b_matched_value_world);
		read("matched_fob_national", ws.b2b_matched_fob_national);
		read("matched_fob_world", ws.b2b_matched_fob_world);
		read("matched_freight_national",
			ws.b2b_matched_freight_national);
		read("matched_freight_world", ws.b2b_matched_freight_world);
		read("blocked_port_t", ws.b2b_blocked_port_t);
		read("blocked_cash_t", ws.b2b_blocked_cash_t);
		read("blocked_cash_value", ws.b2b_blocked_cash_value);
		read("blocked_fleet_t", ws.b2b_blocked_fleet_t);
		read("import_residual_t", ws.b2b_import_residual_t);
		// a1: janela do fator (aditiva; ausente = caminho de 1 dia).
		ws.b2b_window_cover = std::max(0,
			int(block.get("window_cover", 0)));
		ws.b2b_window_pos = std::max(0,
			int(block.get("window_pos", 0)));
		ws.b2b_window_filled = std::max(0,
			int(block.get("window_filled", 0)));
		ws.agri_window_pos = std::max(0,
			int(block.get("agri_window_pos", 0)));
		ws.agri_window_filled = std::max(0,
			int(block.get("agri_window_filled", 0)));
		ws.agri_window_day = int(block.get("agri_window_day", -1));
		const auto read_full = [&block](const char* key,
				std::vector<double>& out) {
			out.clear();
			const Array rows = block.get(key, Array());
			out.reserve(static_cast<std::size_t>(rows.size()));
			for (int item = 0; item < rows.size(); ++item) {
				const double value = double(rows[item]);
				out.push_back(std::isfinite(value) ? value : 0.0);
			}
		};
		read_full("posted_window", ws.b2b_posted_window);
		read_full("matched_window", ws.b2b_matched_window);
		const auto read_window_map = [&block](
				const char* key,
				std::map<std::string, std::vector<double>>& out) {
			out.clear();
			const Dictionary rows = block.get(key, Dictionary());
			for (const auto& row : rows.entries()) {
				if (row.second.get_type() != Variant::ARRAY) {
					continue;
				}
				const Array values = row.second;
				std::vector<double> parsed;
				parsed.reserve(static_cast<std::size_t>(values.size()));
				for (int item = 0; item < values.size(); ++item) {
					const double value = double(values[item]);
					parsed.push_back(std::isfinite(value) ? value : 0.0);
				}
				out[row.first] = std::move(parsed);
			}
		};
		read_window_map("agri_posted_window", ws.agri_posted_window);
		read_window_map("agri_consumed_window",
			ws.agri_consumed_window);
	}
	// G2: restaura o cache mensal do piso (chave aditiva; save antigo ou
	// brain desligado não a tem e o cache fica vazio = recalculado no dia).
	if (potential_cache != nullptr) {
		*potential_cache = PotentialDemandCache{};
		const Dictionary floor = data.get("potential_cache", Dictionary());
		if (floor.size() > 0) {
			const int day = int(floor.get("day", -1));
			const int cities = int(floor.get("cities", 0));
			const int products = int(floor.get("products", 0));
			const Array entries = floor.get("values", Array());
			const std::size_t cells =
				static_cast<std::size_t>(std::max(cities, 0))
				* static_cast<std::size_t>(std::max(products, 0));
			if (day >= 0 && cities > 0 && products > 0) {
				potential_cache->values.assign(cells, 0.0);
				for (int index = 0; index < entries.size(); ++index) {
					const Array cell_value = entries[index];
					if (cell_value.size() != 3) {
						continue;
					}
					const int city = int(cell_value[0]);
					const int product = int(cell_value[1]);
					if (city < 0 || city >= cities || product < 0
							|| product >= products) {
						continue;
					}
					potential_cache->values[
						static_cast<std::size_t>(city * products + product)]
						= double(cell_value[2]);
				}
				potential_cache->cities = cities;
				potential_cache->products = products;
				potential_cache->day = day;
				potential_cache->recipes = static_cast<std::size_t>(
					int(floor.get("recipes", 0)));
				potential_cache->needs_levels = static_cast<std::size_t>(
					int(floor.get("needs_levels", 0)));
				potential_cache->government_products =
					static_cast<std::size_t>(
						int(floor.get("government_products", 0)));
				potential_cache->durable_decay =
					double(floor.get("durable_decay", 0.0));
				potential_cache->discount = double(floor.get("discount", -1.0));
				potential_cache->cap = double(floor.get("cap", -1.0));
				potential_cache->needs_loaded = true;
			}
		}
	}
	// Saves v1/v2 (antes da remoção de farinha/pão) trazem índices de produto
	// no layout antigo (farinha=1, pão=2, ferro=3...): remapeia para o layout
	// atual (ferro=1, arroz=2...), descartando farinha/pão.
	//
	// Saves v7 trazem a lista `products` com 114 ids (inclui `body_armor`).
	// Quando ela existe, a migração é POR ID (o nome do produto vence o
	// índice), então remoções futuras não deslocam estoques, mercados,
	// construções ou cargas em trânsito.
	const Array saved_products = data.get("products", Array());
	const bool has_saved_products = saved_products.size() > 0;
	const bool needs_legacy_migration = !has_saved_products && version < 3;
	// F0 (save v39): o bem generico `fuel` foi separado em gasoline/diesel/
	// jet_fuel. No caminho normal o mundo ja veio com a lista NOVA de bens
	// (set_goods antes do load), entao o indice antigo de `fuel` nao resolve:
	// o estoque e rateado nas fracoes da refinaria e a frota pelo consumo de
	// cada modal. Num snapshot antigo a lista de bens vem do proprio arquivo e
	// `fuel` continua existindo — ai nada e migrado (o mundo antigo segue
	// inteiro, com o seu proprio motor).
	const int legacy_gasoline = core.product_index("gasoline");
	const int legacy_diesel = core.product_index("diesel");
	const int legacy_jet = core.product_index("jet_fuel");
	const bool legacy_fuel_migration = version < 39
		&& core.product_index("fuel") < 0
		&& legacy_gasoline >= 0 && legacy_diesel >= 0 && legacy_jet >= 0;
	int legacy_fuel_index = -1;
	if (legacy_fuel_migration && has_saved_products) {
		for (int index = 0; index < saved_products.size(); ++index) {
			if (String(saved_products[index]) == "fuel") {
				legacy_fuel_index = index;
				break;
			}
		}
	}
	// Produto do save antigo que era `fuel`: vira gasoline (produto principal
	// da refinaria). Usado por construcoes, obras e cargas; o estoque de
	// mercado/armazem usa a divisao pelas fracoes, nao este substituto.
	const auto legacy_substitute = [&](int old_index) -> int {
		if (!legacy_fuel_migration || !has_saved_products
				|| old_index < 0 || old_index >= saved_products.size()) {
			return -1;
		}
		return String(saved_products[old_index]) == "fuel"
			? legacy_gasoline : -1;
	};
	std::vector<int> product_remap;
	if (has_saved_products) {
		product_remap.resize(
			static_cast<std::size_t>(saved_products.size()), -1);
		for (int index = 0; index < saved_products.size(); ++index) {
			product_remap[static_cast<std::size_t>(index)] =
				core.product_index(std::string(String(saved_products[index]).utf8().get_data()));
		}
	}
	const auto migrate_array = [&](const Array& old) -> Array {
		if (has_saved_products) {
			return remap_product_array(old, product_remap, ws.products);
		}
		if (needs_legacy_migration) {
			return migrate_product_array(old, ws.products);
		}
		return old;
	};
	const auto migrate_index = [&](int old_index) -> int {
		if (has_saved_products) {
			if (old_index < 0
					|| old_index >= static_cast<int>(product_remap.size())) {
				return -1;
			}
			return product_remap[static_cast<std::size_t>(old_index)];
		}
		if (needs_legacy_migration) {
			return migrate_product_index(old_index);
		}
		return old_index;
	};
	ws.active = bool(data.get("active", true));
	ws.world_mode = bool(data.get("world_mode", false));
	// A6: cadência por sistema. Save v14 e anteriores não têm o bloco: ficam com
	// os padrões do `WorldState` (semana 7, mês 30) — sem migração de cursor.
	ws.cadence = CadenceState{};
	if (data.has("cadence")) {
		const Dictionary cadence = data.get("cadence", Dictionary());
		ws.cadence.weekly_period =
			std::max(0, int(cadence.get("weekly_period", 7)));
		ws.cadence.monthly_period =
			std::max(0, int(cadence.get("monthly_period", 30)));
	}
	ws.day = int(data.get("day", 0));
	// BORDA: leitura pela porta unica. `transport_cash`/`construction_cash` sao
	// contas `cash` do manifesto (nao podem negativar); v47 chega FLOAT em
	// unidades e e' convertido UMA vez (`llround`), v48 chega INT em ticks.
	if (!money_from_save(data.get("transport_cash", 0), version,
			"transport_cash", ws.transport_cash)) {
		ws.transport_cash = Money{};
	}
	// B5c: unica porta de LEITURA de dinheiro (conta assinada, C1).
	if (!money_from_save(data.get("foreign_cash", 0), version,
			"foreign_cash", ws.foreign_cash)) {
		ws.foreign_cash = Money{};
	}
	if (!money_from_save(data.get("construction_cash", 0), version,
			"construction_cash", ws.construction_cash)) {
		ws.construction_cash = Money{};
	}
	// D-126: contador do M1 criado pelo crédito. Ausente em save v40 e em
	// fixtures antigas: 0 (nada inventado para trás).
	ws.bank_money_delta_total =
		double(data.get("bank_money_delta_total", 0.0));
	ws.bankruptcies = int(data.get("bankruptcies", 0));
	// D-099: a composição das falências é diagnóstico de RUNTIME, não vai ao
	// save/fluxo de dicionário — carregar um mundo zera os contadores.
	for (int product = 0; product < kMaxProducts; ++product) {
		ws.bankrupt_by_output[product] = 0;
	}
	ws.bankrupt_planned_primary = 0;
	ws.depleted_mines = int(data.get("depleted_mines", 0));
	ws.industry_seeded = bool(data.get("industry_seeded", false));
	// ESCALA §17 (G2): restaura o relatorio publicado. O load NUNCA
	// re-semeia; se o bloco falta, o mundo e' legado e o seed nao roda.
	ws.day0_goods_seeded = false;
	ws.day0_goods_report = GoodsSeedReport{};
	if (ws.day0_goods && data.has("day0_goods_seed")) {
		const Dictionary block = data.get("day0_goods_seed", Dictionary());
		ws.day0_goods_seeded = bool(block.get("seeded", false));
		ws.day0_goods_report.enabled = true;
		ws.day0_goods_report.seeded = ws.day0_goods_seeded;
		ws.day0_goods_report.source =
			std::string(String(block.get("source", "")).utf8().get_data());
		ws.day0_goods_report.target_value =
			double(block.get("target_value", 0.0));
		ws.day0_goods_report.seed_value =
			double(block.get("seed_value", 0.0));
		ws.day0_goods_report.icons = double(block.get("icons", 0.0));
		ws.day0_goods_report.aggregates =
			double(block.get("aggregates", 0.0));
		ws.day0_goods_report.icon_capacity =
			double(block.get("icon_capacity", 0.0));
		ws.day0_goods_report.aggregate_capacity =
			double(block.get("aggregate_capacity", 0.0));
		ws.day0_goods_report.firm_count =
			double(block.get("firm_count", 0.0));
		ws.day0_goods_report.shortfall_land =
			double(block.get("shortfall_land", 0.0));
		ws.day0_goods_report.shortfall_jobs =
			double(block.get("shortfall_jobs", 0.0));
		ws.day0_goods_report.icon_capped_share =
			double(block.get("icon_capped_share", 0.0));
		const Value& coverage = block.get("coverage", Value());
		if (coverage.get_type() == Value::DICTIONARY) {
			for (const auto& row : coverage.entries()) {
				ws.day0_goods_report.coverage[row.first] =
					double(row.second);
			}
		}
		// §17.12 leva A (candidata 2): raiz do seed. Ausente em save antigo =
		// zero (nada inventado).
		ws.day0_goods_report.root_capacity =
			double(block.get("root_capacity", 0.0));
		ws.day0_goods_report.roots = double(block.get("roots", 0.0));
		ws.day0_goods_report.root_local_t =
			double(block.get("root_local_t", 0.0));
		ws.day0_goods_report.root_data_t =
			double(block.get("root_data_t", 0.0));
		ws.day0_goods_report.root_imported_t =
			double(block.get("root_imported_t", 0.0));
		auto read_root_map = [&block](const char* key,
				std::map<std::string, double>& out) {
			out.clear();
			const Value& rows = block.get(key, Value());
			if (rows.get_type() != Value::DICTIONARY) {
				return;
			}
			for (const auto& row : rows.entries()) {
				out[row.first] = double(row.second);
			}
		};
		read_root_map("root_local_by_good",
			ws.day0_goods_report.root_local_by_good);
		read_root_map("root_data_by_good",
			ws.day0_goods_report.root_data_by_good);
		read_root_map("root_imported_by_good",
			ws.day0_goods_report.root_imported_by_good);
		// G4 (save aditivo): restaura a demanda financiada do dia anterior.
		// Save antigo (ou mundo legado) sem o campo mantem o buffer vazio e
		// reaproveita o reaquecimento documentado; nunca inventa sinal.
		const Value& demand = block.get("goods_demand_prev", Value());
		ws.goods_demand_prev.clear();
		if (demand.get_type() == Value::ARRAY) {
			ws.goods_demand_prev.reserve(
				static_cast<std::size_t>(demand.size()));
			for (int index = 0; index < demand.size(); ++index) {
				ws.goods_demand_prev.push_back(
					std::max(0.0, double(demand[index])));
			}
		}
	}
	// D-126 (v41): parâmetros e contadores da sobrevivência em crise. Save v40
	// e anteriores não têm o bloco: o WorldState mantém os defaults declarados
	// e nenhuma reação em curso é inventada.
	if (version >= 41 && data.has("crisis")) {
		const Dictionary block = data.get("crisis", Dictionary());
		const Value& params_variant = block.get("params", Value());
		if (params_variant.get_type() == Variant::DICTIONARY) {
			const Dictionary params = params_variant;
			std::map<std::string, double> values;
			for (const auto& row : params.entries()) {
				values[row.first] = double(row.second);
			}
			crisis::apply_params(ws, values);
		}
		ws.crisis_layoffs = std::max(0, int(block.get("layoffs", 0)));
		ws.crisis_jobs_cut = safe_nonneg(double(block.get("jobs_cut", 0.0)));
		// B9: unica porta de LEITURA das folhas monetarias do bloco (v47 vem
		// FLOAT em unidades; o valor e' quantizado na entrada do ledger).
		Money severance;
		if (!money_from_save(block.get("severance_paid", 0), version,
				"crisis.severance_paid", severance)) {
			severance = Money{};
		}
		ws.crisis_severance_paid = money_clamp_nonneg(severance);
		Money loans;
		if (!money_from_save(block.get("loans", 0), version,
				"crisis.loans", loans)) {
			loans = Money{};
		}
		ws.crisis_loans = money_clamp_nonneg(loans);
		ws.crisis_renegotiations = std::max(0,
			int(block.get("renegotiations", 0)));
		Money penalty;
		if (!money_from_save(block.get("penalty_paid", 0), version,
				"crisis.penalty_paid", penalty)) {
			penalty = Money{};
		}
		ws.crisis_penalty_paid = money_clamp_nonneg(penalty);
		ws.crisis_liquidations = std::max(0,
			int(block.get("liquidations", 0)));
		ws.crisis_liquidated_t = safe_nonneg(
			double(block.get("liquidated_t", 0.0)));
		Money liquidated_value;
		if (!money_from_save(block.get("liquidated_value", 0), version,
				"crisis.liquidated_value", liquidated_value)) {
			liquidated_value = Money{};
		}
		ws.crisis_liquidated_value = money_clamp_nonneg(liquidated_value);
		ws.crisis_mothballs = std::max(0,
			int(block.get("mothballs", 0)));
		ws.crisis_reopens = std::max(0, int(block.get("reopens", 0)));
		Money reopen_paid;
		if (!money_from_save(block.get("reopen_paid", 0), version,
				"crisis.reopen_paid", reopen_paid)) {
			reopen_paid = Money{};
		}
		ws.crisis_reopen_paid = money_clamp_nonneg(reopen_paid);
		ws.crisis_auctions = std::max(0, int(block.get("auctions", 0)));
		Money auction_value;
		if (!money_from_save(block.get("auction_value", 0), version,
				"crisis.auction_value", auction_value)) {
			auction_value = Money{};
		}
		ws.crisis_auction_value = money_clamp_nonneg(auction_value);
		ws.crisis_auctions_unsold = std::max(0,
			int(block.get("auctions_unsold", 0)));
		ws.crisis_farm_area_reductions = std::max(0,
			int(block.get("farm_area_reductions", 0)));
		ws.crisis_power_auctions = std::max(0,
			int(block.get("power_auctions", 0)));
		Money power_auction_value;
		if (!money_from_save(block.get("power_auction_value", 0), version,
				"crisis.power_auction_value", power_auction_value)) {
			power_auction_value = Money{};
		}
		ws.crisis_power_auction_value =
			money_clamp_nonneg(power_auction_value);
		// §12.3.9 (R6): credito de CAPACIDADE. Save anterior chega com 0 e a
		// janela vazia (nada e' inventado para tras).
		ws.reopen_credit_granted = safe_nonneg(
			double(block.get("reopen_credit_granted", 0.0)));
		ws.reopen_credit_count = std::max(0,
			int(block.get("reopen_credit_count", 0)));
		ws.reopen_credit_repaid = safe_nonneg(
			double(block.get("reopen_credit_repaid", 0.0)));
		ws.reopen_credit_defaults = std::max(0,
			int(block.get("reopen_credit_defaults", 0)));
		ws.reopen_credit_day = int(block.get("reopen_credit_day", -1));
		ws.reopen_credit_per_nation_today.clear();
		const Array reopen_nations = block.get("reopen_credit_per_nation",
			Array());
		for (int index = 0; index < reopen_nations.size(); ++index) {
			const Dictionary entry = reopen_nations[index];
			const std::string nation = std::string(
				String(entry.get("nation", "")).utf8().get_data());
			if (!nation.empty()) {
				ws.reopen_credit_per_nation_today[nation] = std::max(0,
					int(entry.get("count", 0)));
			}
		}
		ws.reopen_credit_refused.clear();
		const Array reopen_refused = block.get("reopen_credit_refused",
			Array());
		for (int index = 0; index < reopen_refused.size(); ++index) {
			const Dictionary entry = reopen_refused[index];
			const std::string reason = std::string(
				String(entry.get("reason", "")).utf8().get_data());
			if (!reason.empty()) {
				ws.reopen_credit_refused[reason] = std::max(0,
					int(entry.get("count", 0)));
			}
		}
		// §13 (R6): credito de safra — aditivo; save anterior/sem chave chega
		// zerado (nada inventado para tras).
		ws.seasonal_credit_granted = Money{};
		ws.seasonal_credit_refunded = Money{};
		ws.seasonal_credit_repaid = Money{};
		if (block.has("seasonal_credit_granted")) {
			if (!money_from_save(block.get("seasonal_credit_granted", 0),
					version, "crisis.seasonal_credit_granted",
					ws.seasonal_credit_granted)) {
				ws.seasonal_credit_granted = Money{};
			}
			if (!money_from_save(block.get("seasonal_credit_refunded", 0),
					version, "crisis.seasonal_credit_refunded",
					ws.seasonal_credit_refunded)) {
				ws.seasonal_credit_refunded = Money{};
			}
			if (!money_from_save(block.get("seasonal_credit_repaid", 0),
					version, "crisis.seasonal_credit_repaid",
					ws.seasonal_credit_repaid)) {
				ws.seasonal_credit_repaid = Money{};
			}
		}
		ws.seasonal_credit_granted = money_clamp_nonneg(
			ws.seasonal_credit_granted);
		ws.seasonal_credit_refunded = money_clamp_nonneg(
			ws.seasonal_credit_refunded);
		ws.seasonal_credit_repaid = money_clamp_nonneg(
			ws.seasonal_credit_repaid);
		ws.seasonal_credit_count = std::max(0,
			int(block.get("seasonal_credit_count", 0)));
		ws.seasonal_credit_defaults = std::max(0,
			int(block.get("seasonal_credit_defaults", 0)));
		ws.seasonal_credit_day = int(block.get("seasonal_credit_day", -1));
		ws.seasonal_credit_per_nation_today.clear();
		const Array seasonal_nations = block.get(
			"seasonal_credit_per_nation", Array());
		for (int index = 0; index < seasonal_nations.size(); ++index) {
			const Dictionary entry = seasonal_nations[index];
			const std::string nation = std::string(
				String(entry.get("nation", "")).utf8().get_data());
			if (!nation.empty()) {
				ws.seasonal_credit_per_nation_today[nation] = std::max(0,
					int(entry.get("count", 0)));
			}
		}
		ws.seasonal_credit_refused.clear();
		const Array seasonal_refused = block.get(
			"seasonal_credit_refused", Array());
		for (int index = 0; index < seasonal_refused.size(); ++index) {
			const Dictionary entry = seasonal_refused[index];
			const std::string reason = std::string(
				String(entry.get("reason", "")).utf8().get_data());
			if (!reason.empty()) {
				ws.seasonal_credit_refused[reason] = std::max(0,
					int(entry.get("count", 0)));
			}
		}
		// §12.6.3-C (R6): FUNDO de capitalizacao do banco publico. Save
		// anterior chega com 0 (nada e' inventado para tras).
		ws.capacity_fund_allocated = safe_nonneg(
			double(block.get("capacity_fund_allocated", 0.0)));
		ws.capacity_fund_treasury = safe_nonneg(
			double(block.get("capacity_fund_treasury", 0.0)));
		ws.capacity_fund_debt = safe_nonneg(
			double(block.get("capacity_fund_debt", 0.0)));
		ws.capacity_fund_events = std::max(0,
			int(block.get("capacity_fund_events", 0)));
		ws.capacity_fund_day = int(block.get("capacity_fund_day", -1));
		ws.capacity_fund_today = safe_nonneg(
			double(block.get("capacity_fund_today", 0.0)));
		ws.capacity_fund_events_today = std::max(0,
			int(block.get("capacity_fund_events_today", 0)));
		ws.capacity_fund_month = int(block.get("capacity_fund_month", -1));
		ws.capacity_fund_stock.clear();
		const Array fund_stock = block.get("capacity_fund_stock", Array());
		for (int index = 0; index < fund_stock.size(); ++index) {
			const Dictionary entry = fund_stock[index];
			const std::string nation = std::string(
				String(entry.get("nation", "")).utf8().get_data());
			if (!nation.empty()) {
				ws.capacity_fund_stock[nation] = safe_nonneg(
					double(entry.get("value", 0.0)));
			}
		}
		ws.capacity_fund_month_cash.clear();
		const Array fund_month = block.get("capacity_fund_month_cash",
			Array());
		for (int index = 0; index < fund_month.size(); ++index) {
			const Dictionary entry = fund_month[index];
			const std::string nation = std::string(
				String(entry.get("nation", "")).utf8().get_data());
			if (!nation.empty()) {
				ws.capacity_fund_month_cash[nation] = safe_nonneg(
					double(entry.get("value", 0.0)));
			}
		}
	}

	finance::read_money(ws, core, data, version);
	finance::read_tariffs(ws, core, data);
	// F9 (save v11): grupos e política. Save v10 e anteriores não têm as
	// chaves: os grupos são semeados a partir dos ativos privados no fim do
	// load (regra determinística de seed_groups).
	ws.groups.clear();
	ws.group_lookup.clear();
	const Array saved_groups = data.get("groups", Array());
	for (int index = 0; index < saved_groups.size(); ++index) {
		const Dictionary entry = saved_groups[index];
		Group group;
		group.id = std::string(String(entry.get("id", "")).utf8().get_data());
		if (group.id.empty()) {
			continue;
		}
		group.name = std::string(String(entry.get("name", "")).utf8().get_data());
		group.origin_nation = std::string(
			String(entry.get("origin_nation", "")).utf8().get_data());
		group.sector = std::string(String(entry.get("sector", "")).utf8().get_data());
		// D-139 (leva 2): leitura pela porta única (v47 FLOAT vira tick uma
		// vez; v48+ exige INT). Caixa/distribuível nunca negativos.
		if (!money_from_save(entry.get("cash", 0), version,
				"groups[*].cash", group.cash)) {
			group.cash = Money{};
		}
		if (!money_from_save(entry.get("distributable", 0), version,
				"groups[*].distributable", group.distributable)) {
			group.distributable = Money{};
		}
		group.cash = std::max(Money{}, group.cash);
		group.distributable = std::max(Money{}, group.distributable);
		group.revenue_total = std::max(0.0,
			double(entry.get("revenue_total", 0.0)));
		group.profit_total = double(entry.get("profit_total", 0.0));
		group.dividends_total = std::max(0.0,
			double(entry.get("dividends_total", 0.0)));
		group.taxes_total = std::max(0.0, double(entry.get("taxes_total", 0.0)));
		group.capex_total = std::max(0.0, double(entry.get("capex_total", 0.0)));
		group.fleet_freight_total = Money{};
		group.fleet_freight_today = Money{};
		if (ws.fleet_freight && entry.has("fleet_freight_total")) {
			if (!money_from_save(entry.get("fleet_freight_total", 0),
					version, "groups[*].fleet_freight_total",
					group.fleet_freight_total)) {
				group.fleet_freight_total = Money{};
			}
		}
		if (ws.fleet_freight && entry.has("fleet_freight_today")) {
			if (!money_from_save(entry.get("fleet_freight_today", 0),
					version, "groups[*].fleet_freight_today",
					group.fleet_freight_today)) {
				group.fleet_freight_today = Money{};
			}
		}
		group.fleet_freight_total = money_clamp_nonneg(
			group.fleet_freight_total);
		group.fleet_freight_today = money_clamp_nonneg(
			group.fleet_freight_today);
		group.fleet_capex_total = Money{};
		if (ws.fleet_acquisition && entry.has("fleet_capex_total")) {
			if (!money_from_save(entry.get("fleet_capex_total", 0), version,
					"groups[*].fleet_capex_total",
					group.fleet_capex_total)) {
				group.fleet_capex_total = Money{};
			}
		}
		group.fleet_capex_total = money_clamp_nonneg(group.fleet_capex_total);
		group.fleet_capex_reserve = Money{};
		if (ws.fleet_acquisition && entry.has("fleet_capex_reserve")) {
			if (!money_from_save(entry.get("fleet_capex_reserve", 0), version,
					"groups[*].fleet_capex_reserve",
					group.fleet_capex_reserve)) {
				group.fleet_capex_reserve = Money{};
			}
		}
		group.fleet_capex_reserve = money_clamp_nonneg(
			group.fleet_capex_reserve);
		group.fleet_month_profit_base = 0.0;
		if (ws.fleet_acquisition && entry.has("fleet_month_profit_base")) {
			group.fleet_month_profit_base =
				double(entry.get("fleet_month_profit_base", 0.0));
		}
		group.state_owned = bool(entry.get("state_owned", false));
		// C3 (D-107): migração v29 → v30 carrega com dívida 0 (nada inventado
		// para trás); o crédito ligado é estado salvo.
		if (!money_from_save(entry.get("debt", 0), version,
				"groups[*].debt", group.debt)) {
			group.debt = Money{};
		}
		group.credit_arrears = std::max(0.0,
			double(entry.get("credit_arrears", 0.0)));
		group.credit_total = std::max(0.0,
			double(entry.get("credit_total", 0.0)));
		group.credit_repaid = std::max(0.0,
			double(entry.get("credit_repaid", 0.0)));
		group.credit_default_days = std::max(0,
			int(entry.get("credit_default_days", 0)));
		group.credit_defaults = std::max(0,
			int(entry.get("credit_defaults", 0)));
		// D-126 (v41): v40 e anteriores chegam sem prêmio/renegociação.
		group.credit_rate_add = version >= 41
			? std::max(0.0, double(entry.get("credit_rate_add", 0.0))) : 0.0;
		group.credit_renegotiations = version >= 41
			? std::max(0, int(entry.get("credit_renegotiations", 0))) : 0;
		group.credit_arrears_days = version >= 41
			? std::max(0, int(entry.get("credit_arrears_days", 0))) : 0;
		// R2a (v44): depósito de funding do grupo. Save anterior chega com 0.
		if (!money_from_save(entry.get("bank_deposit", 0), version,
				"groups[*].bank_deposit", group.bank_deposit)) {
			group.bank_deposit = Money{};
		}
		group.deposit_bank_id = std::string(
			String(entry.get("deposit_bank_id", "")).utf8().get_data());
		// R2b1 (fix A1): claims de divida por credor (chave aditiva do v44).
		// Save sem a chave chega vazio; `bank::rebuild_claims_after_load`
		// reconstroi a atribuicao legada.
		load_bank_claims(group.debt_claims,
			entry.get("debt_claims", Array()), version,
			"groups[*].debt_claims[*].principal");
		const Array by_host = entry.get("profit_by_host", Array());
		for (int host_index = 0; host_index < by_host.size(); ++host_index) {
			const Dictionary host = by_host[host_index];
			const std::string nation = std::string(
				String(host.get("nation", "")).utf8().get_data());
			if (!nation.empty()) {
				group.profit_by_host[nation] = double(host.get("profit", 0.0));
			}
		}
		// R6 (aditivo): reserva de capital de giro. Save anterior (sem as
		// chaves) chega com a janela vazia: reserva 0 e reconstrucao pelo
		// fecho diario, sem valor inventado para tras.
		group.b2b_spend_today = std::max(0.0,
			double(entry.get("b2b_spend_today", 0.0)));
		group.b2b_spend_day = int(entry.get("b2b_spend_day", -1));
		group.b2b_spend_window_pos = std::clamp(
			int(entry.get("b2b_spend_window_pos", 0)), 0,
			kGroupWorkingCapitalWindowDays - 1);
		group.b2b_spend_window_count = std::clamp(
			int(entry.get("b2b_spend_window_count", 0)), 0,
			kGroupWorkingCapitalWindowDays);
		group.b2b_spend_window_sum = std::max(0.0,
			double(entry.get("b2b_spend_window_sum", 0.0)));
		const Array b2b_window = entry.get("b2b_spend_window", Array());
		for (int slot = 0; slot < b2b_window.size()
				&& slot < kGroupWorkingCapitalWindowDays; ++slot) {
			group.b2b_spend_window[slot] = std::max(0.0,
				double(b2b_window[slot]));
		}
		// §12 (R6, aditivo): credito de capacidade. Save anterior chega com 0
		// (nada e' inventado para tras).
		group.credit_reopen_total = safe_nonneg(
			double(entry.get("credit_reopen_total", 0.0)));
		group.credit_reopen_outstanding = safe_nonneg(
			double(entry.get("credit_reopen_outstanding", 0.0)));
		group.credit_reopen_today = safe_nonneg(
			double(entry.get("credit_reopen_today", 0.0)));
		group.credit_reopen_count = std::max(0,
			int(entry.get("credit_reopen_count", 0)));
		group.credit_reopen_day = int(entry.get("credit_reopen_day", -1));
		// §13 (R6, aditivo): credito de safra. Save anterior/sem chave chega
		// zerado (nada inventado para tras).
		group.credit_season_total = Money{};
		group.credit_season_outstanding = Money{};
		group.credit_season_today = Money{};
		if (entry.has("credit_season_total")) {
			if (!money_from_save(entry.get("credit_season_total", 0),
					version, "groups[*].credit_season_total",
					group.credit_season_total)) {
				group.credit_season_total = Money{};
			}
		}
		if (entry.has("credit_season_outstanding")) {
			if (!money_from_save(entry.get("credit_season_outstanding", 0),
					version, "groups[*].credit_season_outstanding",
					group.credit_season_outstanding)) {
				group.credit_season_outstanding = Money{};
			}
		}
		if (entry.has("credit_season_today")) {
			if (!money_from_save(entry.get("credit_season_today", 0),
					version, "groups[*].credit_season_today",
					group.credit_season_today)) {
				group.credit_season_today = Money{};
			}
		}
		group.credit_season_total = money_clamp_nonneg(
			group.credit_season_total);
		group.credit_season_outstanding = money_clamp_nonneg(
			group.credit_season_outstanding);
		group.credit_season_today = money_clamp_nonneg(
			group.credit_season_today);
		group.credit_season_count = std::max(0,
			int(entry.get("credit_season_count", 0)));
		group.credit_season_day = int(entry.get("credit_season_day", -1));
		ws.group_lookup[group.id] = static_cast<int>(ws.groups.size());
		ws.groups.push_back(std::move(group));
	}
	finance::read_stock(ws, data);
	finance::read_bank_crisis(ws, data, version);
	ws.fdi_policies.clear();
	ws.fdi_lookup.clear();
	const Array saved_policies = data.get("fdi_policies", Array());
	for (int index = 0; index < saved_policies.size(); ++index) {
		const Dictionary entry = saved_policies[index];
		FdiPolicy policy;
		policy.nation = std::string(
			String(entry.get("nation", "")).utf8().get_data());
		policy.sector = std::string(
			String(entry.get("sector", "")).utf8().get_data());
		policy.mode = std::clamp(int(entry.get("mode", 0)), 0, 3);
		policy.min_local = std::clamp(double(entry.get("min_local", 0.0)), 0.0, 1.0);
		if (policy.nation.empty()) {
			continue;
		}
		ws.fdi_lookup[policy.nation + "|" + policy.sector] =
			static_cast<int>(ws.fdi_policies.size());
		ws.fdi_policies.push_back(std::move(policy));
	}
	ws.incentives.clear();
	ws.incentive_lookup.clear();
	const Array saved_incentives = data.get("sector_incentives", Array());
	for (int index = 0; index < saved_incentives.size(); ++index) {
		const Dictionary entry = saved_incentives[index];
		SectorIncentive incentive;
		incentive.nation = std::string(
			String(entry.get("nation", "")).utf8().get_data());
		incentive.sector = std::string(
			String(entry.get("sector", "")).utf8().get_data());
		incentive.tax_holiday = std::clamp(
			double(entry.get("tax_holiday", 0.0)), 0.0, 1.0);
		incentive.subsidy = std::max(0.0, double(entry.get("subsidy", 0.0)));
		if (incentive.nation.empty()) {
			continue;
		}
		ws.incentive_lookup[incentive.nation + "|" + incentive.sector] =
			static_cast<int>(ws.incentives.size());
		ws.incentives.push_back(std::move(incentive));
	}
	ws.confidence.clear();
	ws.confidence_penalty_day.clear();
	const Array saved_confidence = data.get("confidence", Array());
	for (int index = 0; index < saved_confidence.size(); ++index) {
		const Dictionary entry = saved_confidence[index];
		const std::string nation = std::string(
			String(entry.get("nation", "")).utf8().get_data());
		if (nation.empty()) {
			continue;
		}
		ws.confidence[nation] = std::clamp(
			double(entry.get("value", 1.0)), 0.0, 1.0);
		const int penalty = int(entry.get("penalty_day", 0));
		if (penalty > 0) {
			ws.confidence_penalty_day[nation] = penalty;
		}
	}
	ws.group_flows.clear();
	const Array saved_flows = data.get("group_flows", Array());
	for (int index = 0; index < saved_flows.size(); ++index) {
		const Dictionary entry = saved_flows[index];
		const std::string nation = std::string(
			String(entry.get("nation", "")).utf8().get_data());
		if (nation.empty()) {
			continue;
		}
		GroupFlow flow;
		flow.repatriated_out = std::max(0.0,
			double(entry.get("repatriated_out", 0.0)));
		flow.repatriated_in = std::max(0.0,
			double(entry.get("repatriated_in", 0.0)));
		flow.dividends = std::max(0.0, double(entry.get("dividends", 0.0)));
		flow.taxes = std::max(0.0, double(entry.get("taxes", 0.0)));
		flow.subsidy = std::max(0.0, double(entry.get("subsidy", 0.0)));
		ws.group_flows[nation] = flow;
	}
	// F7: política salarial. Save v8 e anteriores não têm as chaves: piso
	// desligado e rigidez padrão (1%/dia).
	ws.minimum_wages.clear();
	Array saved_minimum_wages = data.get("minimum_wages", Array());
	for (int index = 0; index < saved_minimum_wages.size(); ++index) {
		const Dictionary entry = saved_minimum_wages[index];
		const String tag = String(entry.get("nation", ""));
		const double value = std::clamp(double(entry.get("value", 0.0)),
			0.0, 100.0);
		if (!tag.is_empty() && value > 0.0) {
			ws.minimum_wages[std::string(tag.utf8().get_data())] = value;
		}
	}
	ws.wage_rigidity = std::clamp(
		double(data.get("wage_rigidity", ws.wage_rigidity)), 0.0, 0.25);

	Array produced = migrate_array(data.get("produced_total", Array()));
	Array consumed = migrate_array(data.get("consumed_total", Array()));
	for (int index = 0; index < ws.products; ++index) {
		ws.produced[index] = index < produced.size() ? double(produced[index]) : 0.0;
		ws.consumed_total[index] =
			index < consumed.size() ? double(consumed[index]) : 0.0;
		ws.produced_today[index] = 0.0;
		ws.consumed_today[index] = 0.0;
	}

	city::read(ws, core, data, version, migrate_array,
		migrate_index, legacy_substitute, has_saved_products,
		needs_legacy_migration, legacy_fuel_index,
		legacy_gasoline, legacy_diesel, legacy_jet);
	// R1a: aplica a flag do caixa unico regional DEPOIS das cidades. A flag do
	// save vence a configuracao; cidade sem `private_cash` (save anterior) e
	// sincronizada a partir dos dois espelhos, preservando o total.
	core.apply_regional_cash_after_load(
		bool(data.get("regional_cash", false)),
		data.has("regional_cash"));
	ws.in_transit.clear();
	Array transit = data.get("in_transit", Array());
	for (int index = 0; index < transit.size(); ++index) {
		Dictionary entry = transit[index];
		Shipment shipment;
		shipment.to_city =
			std::string(String(entry.get("to_city", "")).utf8().get_data());
		shipment.product = int(entry.get("product", 0));
		if (has_saved_products || needs_legacy_migration) {
			const int legacy_product = legacy_substitute(shipment.product);
			const int migrated = migrate_index(shipment.product);
			if (migrated < 0) {
				if (legacy_product >= 0) {
					// F0: carga de `fuel` em transito -> gasoline (a tonelagem e
					// preservada; a reserva de frota do pedido nao muda).
					shipment.product = legacy_product;
				} else {
					// Produto removido da cadeia em trânsito (farinha/pão ou
					// body_armor): carga descartada.
					continue;
				}
			} else {
				shipment.product = migrated;
			}
		}
		shipment.amount = double(entry.get("amount", 0.0));
		shipment.arrival_day = int(entry.get("arrival_day", 0));
		// F4: reserva da frota (save v5). Save anterior: frota livre ao carregar.
		shipment.fleet_nation =
			std::string(String(entry.get("fleet_nation", "")).utf8().get_data());
		shipment.fleet_trucks = double(entry.get("fleet_trucks", 0.0));
		shipment.fleet_ships = double(entry.get("fleet_ships", 0.0));
		shipment.fleet_planes = double(entry.get("fleet_planes", 0.0));
		// F0: combustivel do trecho por grau. Save v38 e anterior guardava um
		// total (`fuel`): rateia pelo consumo diario que o modal declararia
		// (avião -> querosene; caminhao/navio -> diesel) — campo de auditoria,
		// nao afeta a reserva (ja debitada no embarque).
		shipment.diesel = safe_nonneg(double(entry.get("diesel", 0.0)));
		shipment.jet_fuel = safe_nonneg(double(entry.get("jet_fuel", 0.0)));
		// R8.5 iteracao 3: destino pool do embarque (save v55, aditivo;
		// ausente em saves anteriores = embarque comum).
		shipment.fleet_pool_id = std::string(
			String(entry.get("fleet_pool_id", "")).utf8().get_data());
		if (version < 39 && entry.has("fuel")) {
			const double legacy_fuel = safe_nonneg(double(entry.get("fuel", 0.0)));
			const double jet_day = shipment.fleet_planes * kFleetFuelPerPlaneDay;
			const double diesel_day = shipment.fleet_trucks * kFleetFuelPerTruckDay
				+ shipment.fleet_ships * kFleetFuelPerShipDay;
			const double total_day = jet_day + diesel_day;
			const double jet_share = total_day > 1e-12 ? jet_day / total_day : 0.0;
			shipment.diesel += legacy_fuel * (1.0 - jet_share);
			shipment.jet_fuel += legacy_fuel * jet_share;
		}
		ws.in_transit.push_back(shipment);
	}

	// Portos (campo aditivo, ausente em saves anteriores ao porto): o save
	// preserva capacidade, expansão em obra e fila do dia. Sem "ports", mantém
	// os portos do mundo já carregado e recalcula a capacidade pela população
	// que veio no save (save antigo é compatível: comportamento anterior).
	const bool has_saved_ports = data.has("ports");
	if (has_saved_ports) {
		ws.ports.clear();
		Array ports = data.get("ports", Array());
		for (int index = 0; index < ports.size(); ++index) {
			Dictionary entry = ports[index];
			Port port;
			port.id = std::string(String(entry.get("id", "")).utf8().get_data());
			port.name = std::string(String(entry.get("name", "")).utf8().get_data());
			port.nation = std::string(String(entry.get("nation", "")).utf8().get_data());
			port.landmass =
				std::string(String(entry.get("landmass", "")).utf8().get_data());
			port.host_city =
				std::string(String(entry.get("host_city", "")).utf8().get_data());
			port.center = {double(entry.get("x", 0.0)), double(entry.get("y", 0.0))};
			port.base_capacity_t_per_day =
				safe_nonneg(double(entry.get("base_capacity_t_per_day", 0.0)));
			port.capacity_t_per_day =
				safe_nonneg(double(entry.get("capacity_t_per_day",
					port.base_capacity_t_per_day)));
			port.pending_capacity_t_per_day =
				safe_nonneg(double(entry.get("pending_capacity_t_per_day", 0.0)));
			port.pending_days = std::max(0, int(entry.get("pending_days", 0)));
			ws.ports.push_back(std::move(port));
		}
	}

	core.rebuild_indexes();
	if (!has_saved_ports && !ws.ports.empty()) {
		core.init_port_capacities();
	}
	power::read(ws, data, version);
	// Recompte os membros da rede e valide o índice de cidade das usinas: a
	// carga pode trazer cidade que não existe mais (usina fica órfã, fora do
	// despacho — declarado no status).
	ogs::after_load(ws);
	// B7 (save v22): migração v21 → v22. Save anterior não tem os blocos: a
	// informalidade é semeada do dado da nação (ou âncora de renda), a
	// referência de saúde do dado (ou kHealthAccessDefault) e os contadores
	// (excesso, fome) nascem zerados. `satisfaction_prev` parte da satisfação
	// carregada (a do último dia).
	if (version < 22 && ws.world_mode) {
		for (City& city : ws.cities) {
			core.seed_informality(city);
			city.pop.satisfaction_prev = city.pop.satisfaction;
			city.region.satisfaction_prev = city.region.satisfaction;
		}
	}
	// F4: frota (save v5). Save anterior não tem o bloco: deriva de
	// população/PIB, documentado como `source: derived`.
	ws.fleets.clear();
	ws.fleet_order.clear();
	const Array saved_fleets = data.get("fleets", Array());
	for (int index = 0; index < saved_fleets.size(); ++index) {
		Dictionary entry = saved_fleets[index];
		const std::string nation =
			std::string(String(entry.get("nation", "")).utf8().get_data());
		if (nation.empty()) {
			continue;
		}
		Fleet fleet;
		fleet.trucks = safe_nonneg(double(entry.get("trucks", 0.0)));
		fleet.ships = safe_nonneg(double(entry.get("ships", 0.0)));
		fleet.planes = safe_nonneg(double(entry.get("planes", 0.0)));
		fleet.target_trucks = safe_nonneg(double(entry.get("target_trucks", 0.0)));
		fleet.target_ships = safe_nonneg(double(entry.get("target_ships", 0.0)));
		fleet.target_planes = safe_nonneg(double(entry.get("target_planes", 0.0)));
		// F0 (v39): estoque por grau. Save v38 e anterior guarda um `fuel`
		// unico: rateia pelo consumo diario de cada modal (caminhao/navio ->
		// diesel, aviao -> querosene), a mesma regra de init_fleets.
		fleet.diesel = safe_nonneg(double(entry.get("diesel", 0.0)));
		fleet.diesel_target = safe_nonneg(
			double(entry.get("diesel_target", 0.0)));
		fleet.jet_fuel = safe_nonneg(double(entry.get("jet_fuel", 0.0)));
		fleet.jet_target = safe_nonneg(double(entry.get("jet_target", 0.0)));
		const double legacy_diesel_day = fleet.trucks * kFleetFuelPerTruckDay
			+ fleet.ships * kFleetFuelPerShipDay;
		const double legacy_jet_day = fleet.planes * kFleetFuelPerPlaneDay;
		const double legacy_total_day = legacy_diesel_day + legacy_jet_day;
		const double legacy_jet_share = legacy_total_day > 1e-12
			? legacy_jet_day / legacy_total_day : 0.0;
		if (version < 39 && entry.has("fuel")) {
			const double legacy_fuel = safe_nonneg(
				double(entry.get("fuel", 0.0)));
			const double legacy_target = safe_nonneg(
				double(entry.get("fuel_target", 0.0)));
			fleet.diesel += legacy_fuel * (1.0 - legacy_jet_share);
			fleet.jet_fuel += legacy_fuel * legacy_jet_share;
			fleet.diesel_target += legacy_target * (1.0 - legacy_jet_share);
			fleet.jet_target += legacy_target * legacy_jet_share;
		}
		fleet.spare_parts = safe_nonneg(double(entry.get("spare_parts", 0.0)));
		Array health = entry.get("health", Array());
		for (int mode = 0; mode < 3; ++mode) {
			fleet.health[mode] = mode < health.size()
				? std::clamp(double(health[mode]), kFleetHealthFloor, 1.0) : 1.0;
		}
		fleet.fuel_used_total = double(entry.get("fuel_used_total", 0.0));
		fleet.fuel_bought_total = double(entry.get("fuel_bought_total", 0.0));
		fleet.diesel_used_total =
			double(entry.get("diesel_used_total", 0.0));
		fleet.jet_used_total =
			double(entry.get("jet_used_total", 0.0));
		fleet.diesel_bought_total =
			double(entry.get("diesel_bought_total", 0.0));
		fleet.jet_bought_total =
			double(entry.get("jet_bought_total", 0.0));
		if (version < 39 && !entry.has("diesel_used_total")) {
			// F0: contadores historicos do save antigo divididos pela mesma
			// proporcao de consumo (auditoria; nao entra no dia).
			fleet.diesel_used_total =
				fleet.fuel_used_total * (1.0 - legacy_jet_share);
			fleet.jet_used_total =
				fleet.fuel_used_total * legacy_jet_share;
			fleet.diesel_bought_total =
				fleet.fuel_bought_total * (1.0 - legacy_jet_share);
			fleet.jet_bought_total =
				fleet.fuel_bought_total * legacy_jet_share;
		}
		fleet.parts_used_total = double(entry.get("parts_used_total", 0.0));
		fleet.vehicles_bought_total =
			double(entry.get("vehicles_bought_total", 0.0));
		fleet.derived = bool(entry.get("derived", false));
		fleet.freight_total = Money{};
		fleet.freight_today = Money{};
		if (ws.fleet_freight && entry.has("freight_total")) {
			if (!money_from_save(entry.get("freight_total", 0), version,
					"fleets[*].freight_total", fleet.freight_total)) {
				fleet.freight_total = Money{};
			}
		}
		if (ws.fleet_freight && entry.has("freight_today")) {
			if (!money_from_save(entry.get("freight_today", 0), version,
					"fleets[*].freight_today", fleet.freight_today)) {
				fleet.freight_today = Money{};
			}
		}
		fleet.freight_total = money_clamp_nonneg(fleet.freight_total);
		fleet.freight_today = money_clamp_nonneg(fleet.freight_today);
		fleet.capex_total = Money{};
		if (ws.fleet_acquisition && entry.has("capex_total")) {
			if (!money_from_save(entry.get("capex_total", 0), version,
					"fleets[*].capex_total", fleet.capex_total)) {
				fleet.capex_total = Money{};
			}
		}
		fleet.capex_total = money_clamp_nonneg(fleet.capex_total);
		ws.fleets.emplace(nation, fleet);
		ws.fleet_order.push_back(nation);
	}
	ws.fleet_freight_paid_total = Money{};
	if (ws.fleet_freight && data.has("fleet")) {
		const Dictionary fleet_world = data.get("fleet", Dictionary());
		if (fleet_world.has("freight_paid_total")) {
			if (!money_from_save(fleet_world.get("freight_paid_total", 0),
					version, "fleet.freight_paid_total",
					ws.fleet_freight_paid_total)) {
				ws.fleet_freight_paid_total = Money{};
			}
		}
		ws.fleet_freight_paid_total = money_clamp_nonneg(
			ws.fleet_freight_paid_total);
	}
	// Reserva das cargas em trânsito: reconstrói os veículos ocupados.
	for (const Shipment& shipment : ws.in_transit) {
		if (shipment.fleet_nation.empty()) {
			continue;
		}
		TransportDemand busy;
		busy.trucks = shipment.fleet_trucks;
		busy.ships = shipment.fleet_ships;
		busy.planes = shipment.fleet_planes;
		const auto found = ws.fleets.find(shipment.fleet_nation);
		if (found == ws.fleets.end()) {
			continue;
		}
		found->second.trucks_busy += busy.trucks;
		found->second.ships_busy += busy.ships;
		found->second.planes_busy += busy.planes;
	}
	if (ws.fleets.empty()) {
		core.init_fleets();
	} else {
		// Índices dos bens da frota (products já carregados antes do load).
		// F0 (t145): snapshot v38 e anterior usa o `fuel` genérico no lugar de
		// diesel/querosene — o papel volta ao id antigo em vez de -1.
		ws.fleet_product_diesel = product_or_legacy(core, "diesel", "fuel");
		ws.fleet_product_jet = product_or_legacy(core, "jet_fuel", "fuel");
		ws.fleet_product_truck = core.product_index(std::string(String("truck").utf8().get_data()));
		ws.fleet_product_ship = core.product_index(std::string(String("cargo_ship").utf8().get_data()));
		ws.fleet_product_plane = core.product_index(std::string(String("cargo_plane").utf8().get_data()));
		ws.fleet_product_parts = core.product_index(std::string(String("spare_parts").utf8().get_data()));
	}

	// R8.1 (save v51, aditivo): pools de frota com dono. So' existem com a
	// flag ON e bloco no save; save v50/antigo (ou bloco ausente) com a flag
	// ON semeia deterministicamente depois dos grupos (ver abaixo). OFF
	// ignora/limpa o estado novo (I7).
	ws.fleet_pools.clear();
	const bool has_saved_fleet_entities =
		version >= 51 && data.has("fleet_entities");
	if (ws.fleet_entities && has_saved_fleet_entities) {
		const Array saved_pools = data.get("fleet_entities", Array());
		for (int index = 0; index < saved_pools.size(); ++index) {
			const Dictionary entry = saved_pools[index];
			FleetEntity entity;
			entity.id = std::string(
				String(entry.get("id", "")).utf8().get_data());
			if (entity.id.empty()) {
				continue;
			}
			entity.owner_group_id = std::string(
				String(entry.get("owner_group_id", "")).utf8().get_data());
			entity.owner_kind = std::string(
				String(entry.get("owner_kind", "")).utf8().get_data());
			entity.owner_reason = std::string(
				String(entry.get("owner_reason", "")).utf8().get_data());
			entity.nation = std::string(
				String(entry.get("nation", "")).utf8().get_data());
			entity.base_city = std::string(
				String(entry.get("base_city", "")).utf8().get_data());
			entity.modal = std::string(
				String(entry.get("modal", "")).utf8().get_data());
			entity.cargo_class = std::string(
				String(entry.get("cargo_class", "")).utf8().get_data());
			entity.vehicles = safe_nonneg(
				double(entry.get("vehicles", 0.0)));
			entity.health = std::clamp(
				double(entry.get("health", 1.0)), 0.0, 1.0);
			entity.busy = safe_nonneg(double(entry.get("busy", 0.0)));
			entity.diesel = safe_nonneg(double(entry.get("diesel", 0.0)));
			entity.jet_fuel = safe_nonneg(
				double(entry.get("jet_fuel", 0.0)));
			entity.spare_parts = safe_nonneg(
				double(entry.get("spare_parts", 0.0)));
			entity.freight_total = Money{};
			entity.freight_today = Money{};
			if (ws.fleet_freight && entry.has("freight_total")) {
				if (!money_from_save(entry.get("freight_total", 0), version,
						"fleet_entities[*].freight_total",
						entity.freight_total)) {
					entity.freight_total = Money{};
				}
			}
			if (ws.fleet_freight && entry.has("freight_today")) {
				if (!money_from_save(entry.get("freight_today", 0), version,
						"fleet_entities[*].freight_today",
						entity.freight_today)) {
					entity.freight_today = Money{};
				}
			}
			entity.freight_total = money_clamp_nonneg(entity.freight_total);
			entity.freight_today = money_clamp_nonneg(entity.freight_today);
			entity.month_baixas = 0.0;
			if (ws.fleet_acquisition && entry.has("month_baixas")) {
				entity.month_baixas = safe_nonneg(
					double(entry.get("month_baixas", 0.0)));
			}
			entity.prev_month_baixas = 0.0;
			if (ws.fleet_acquisition && entry.has("prev_month_baixas")) {
				entity.prev_month_baixas = safe_nonneg(
					double(entry.get("prev_month_baixas", 0.0)));
			}
			ws.fleet_pools.push_back(std::move(entity));
		}
	}

	// F8: negócios de serviço (save v10). Save v9 e anteriores não têm o bloco:
	// semeia os negócios como num mundo novo (migração declarada).
	city::read_services(ws, core, data);
	// F9: save v10 e anteriores não têm grupos. Semeia a partir dos ativos
	// privados (id determinístico); os nomes entram pelo cliente no próximo
	// boot, como no mundo recém-criado.
	if (ws.groups.empty()) {
		ws.groups_seeded = false;
		core.seed_groups();
	} else {
		ws.groups_seeded = true;
	}
	// R8.1: pools de frota com dono. Save antigo (sem bloco) com a flag ON
	// semeia deterministicamente da frota nacional carregada (migracao em
	// sombra; proprietario e' grupo existente ou estatal declarado). OFF nao
	// mantem estado novo.
	if (ws.fleet_entities) {
		if (!has_saved_fleet_entities) {
			core.init_fleet_entities();
		}
	} else {
		ws.fleet_pools.clear();
	}

	// §19 (save v13): solo urbano, moradia e prefeitura por cidade. O save v12
	// e anteriores não têm a chave: os vetores ficam como estão (vazios num load
	// frio ou com os padrões carregados pelo set_urban), sem lógica diária
	// a reconstruir. O casamento é por id, não por posição.
	city::read_urban(ws, data, version);

	// §19 (W2): prefeitura em operação (bloco próprio). Save v13 anterior ao W2
	// não tem a chave: fica sem repasse calibrado e sem obra, que é o estado
	// honesto (a próxima carga dos JSON preenche revenue_pct_gdp).
	city::read_city_gov(ws, data, version);

	// §19 W3 — estado do mercado de moradia (bloco `housing`, aditivo). Save
	// anterior ao W3 não tem a chave: os campos ficam no padrão (0 = mercado
	// ainda não rodou) e a fase deriva a base de domicílios do estoque.
	city::read_housing(ws, data, version);
	// B2: cidade que não trouxe o bloco `strata` (save v16 ou cenário
	// sintético) semeia agora, DEPOIS do bloco `urban` (posse de moradia já
	// carregada). A poupança escalar existente é repartida pela renda.
	for (City& city : ws.cities) {
		if (!city.pop.strata_ready) {
			core.seed_strata(city, nullptr);
		}
	}
	// R1b: Tesouro Nacional — so DEPOIS de todo o load por cidade. O
	// `government_budget` vem de `city::read` e o caixa de obras
	// (`CityGov::cash`) so existe depois de `read_urban`; aplicar antes (QA
	// t173) fazia o 1o reconcile ler resto de obras = 0, tratar o caixa da
	// prefeitura como receita do Tesouro (criando dinheiro) e zerar a dotacao
	// de obras do mes. A flag do save vence a configuracao, mas so vale com
	// `regional_cash` ligada (o core trata ON sem regional como config
	// invalida e desliga). Saldos/acumulados vem do bloco `treasury`
	// (versionado); save sem o bloco = Tesouro vazio (ou migracao v42->v43:
	// o caixa publico municipal e absorvido, ver
	// `apply_national_treasury_after_load`).
	{
		std::map<std::string, Money> treasury_balances;
		double collected_total = 0.0;
		double spent_total = 0.0;
		const Variant block_variant = data.get("treasury", Dictionary());
		if (block_variant.get_type() == Variant::DICTIONARY) {
			const Dictionary& block = block_variant;
			collected_total = double(block.get("collected_total", 0.0));
			// v1 (envelopes) guardava `distributed_total`; v2 usa `spent_total`.
			spent_total = double(block.get("spent_total",
				block.get("distributed_total", 0.0)));
			const Variant nations_variant = block.get("nations", Dictionary());
			if (nations_variant.get_type() == Variant::DICTIONARY) {
				const Dictionary& nations = nations_variant;
				for (const auto& row : nations.entries()) {
					if (row.first.empty()) {
						continue;
					}
					// B5c: unica porta de LEITURA de dinheiro (conta assinada,
					// C1). Em recusa `balance` fica zero e o save inteiro e'
					// invalidado no fim do load.
					Money balance = Money{};
					money_from_save(row.second, version,
						"treasury.nations." + row.first, balance);
					treasury_balances[row.first] = balance;
				}
			}
		}
		core.apply_national_treasury_after_load(
			bool(data.get("national_treasury", false)),
			data.has("national_treasury"), treasury_balances,
			collected_total, spent_total);
	}
	// R1c: a flag das empresas-do-caixa-proprio do save vence a configuracao,
	// mas so vale com `regional_cash` ligada (o core trata ON sem regional como
	// config invalida e desliga).
	core.apply_firms_own_cash_after_load(
		bool(data.get("firms_own_cash", false)),
		data.has("firms_own_cash"));
	// R2a: bloco dos bancos. O save v44 traz a política; o v43 chega sem a
	// chave e usa a configuração, sem seed retroativo (`loaded_save`).
	const Variant banks_block = data.get("banks", Variant());
	const bool banks_has_rework = banks_block.get_type() == Variant::DICTIONARY
		&& Dictionary(banks_block).has("rework");
	core.apply_banks_rework_after_load(banks_has_rework);
	// G (v24) — estado da safra por (cidade, produto, safra). Save v23 e
	// anteriores não têm o bloco: o estado nasce zerado (a safra do ano
	// corrente recomeça do zero no dia do load; nada é inventado para trás).
	if (version >= 24) {
		const Dictionary agriculture = data.get("agriculture", Dictionary());
		ws.agri_month_key = int(agriculture.get("month_key", 0));
		const Array plans = agriculture.get("plans", Array());
		for (int index = 0; index < plans.size(); ++index) {
			const Dictionary entry = plans[index];
			const std::string city = std::string(
				String(entry.get("city", String())).utf8().get_data());
			const std::string product = std::string(
				String(entry.get("product", String())).utf8().get_data());
			if (city.empty() || product.empty()) {
				continue;
			}
			const auto product_found = ws.product_lookup.find(product);
			if (product_found == ws.product_lookup.end()) {
				continue;
			}
			const auto plan_found = ws.crop_plan_lookup.find(
				city + "|" + std::to_string(product_found->second));
			if (plan_found == ws.crop_plan_lookup.end()) {
				continue;
			}
			CropPlan& plan = ws.crop_plans[
				static_cast<std::size_t>(plan_found->second)];
			// D-126 (v41): área efetiva do plano. v40 e anteriores chegam com
			// área cheia (1.0) — nada inventado para trás.
			plan.area_scale = version >= 41
				? std::clamp(double(entry.get("area_scale", 1.0)), 0.10, 1.0)
				: 1.0;
			const Array seasons = entry.get("seasons", Array());
			const int count = std::min(plan.season_count, seasons.size());
			for (int slot = 0; slot < count; ++slot) {
				const Dictionary item = seasons[slot];
				CropSeasonState& state = plan.state[slot];
				state.planted_year = int(item.get("planted_year", 0));
				state.yield_scale = std::clamp(
					double(item.get("yield_scale", 1.0)), 0.0, 1.0);
				state.harvest_yield_scale = std::clamp(
					double(item.get("harvest_yield_scale",
						double(item.get("yield_scale", 1.0)))), 0.0, 1.0);
				state.fertilizer_t = safe_nonneg(
					double(item.get("fertilizer_t", 0.0)));
				state.harvest_year = int(item.get("harvest_year", 0));
				state.delivered_t = safe_nonneg(
					double(item.get("delivered_t", 0.0)));
				state.loss_month_t = safe_nonneg(
					double(item.get("loss_month_t", 0.0)));
				state.loss_month_key = int(item.get("loss_month_key", 0));
				state.planted_area_scale = version >= 41
					? std::clamp(double(item.get("planted_area_scale", 1.0)),
						0.10, 1.0) : 1.0;
				state.harvest_area_scale = version >= 41
					? std::clamp(double(item.get("harvest_area_scale", 1.0)),
						0.10, 1.0) : 1.0;
			}
		}
	}
	// G2 (v25) — ARMAZENAGEM. Save v24 e anteriores não têm o bloco: nenhuma
	// capacidade ou tonelada é inventada para trás; o StorageService reaplica a
	// capacidade inicial (dado ou regra declarada) depois do load.
	if (version >= 25 && data.has("storage")) {
		const Dictionary storage = data.get("storage", Dictionary());
		ws.storage_month_key = int(storage.get("month_key", 0));
		const Array sites = storage.get("sites", Array());
		ws.storage_sites.clear();
		ws.storage_sites.reserve(static_cast<std::size_t>(sites.size()));
		for (int index = 0; index < sites.size(); ++index) {
			const Dictionary entry = sites[index];
			const std::string city = std::string(
				String(entry.get("city", String())).utf8().get_data());
			const std::string type_name = std::string(
				String(entry.get("type", String())).utf8().get_data());
			const std::string owner = std::string(
				String(entry.get("owner", String())).utf8().get_data());
			int type = -1;
			int scope = -1;
			if (city.empty()
					|| !storage_type_from_name(type_name, type)
					|| !storage_scope_from_name(owner, scope)) {
				continue;
			}
			const auto city_found = ws.city_lookup.find(city);
			if (city_found == ws.city_lookup.end()) {
				continue;
			}
			StorageSite site;
			site.city = city;
			site.city_index = city_found->second;
			site.type = type;
			site.scope = scope;
			site.capacity_t = safe_nonneg(
				double(entry.get("capacity_t", 0.0)));
			site.stock.assign(static_cast<std::size_t>(ws.products), 0.0);
			site.inflow_stock.assign(
				static_cast<std::size_t>(ws.products), 0.0);
			const Array stock = entry.get("stock", Array());
			for (int slot = 0; slot < stock.size(); ++slot) {
				const Dictionary item = stock[slot];
				const std::string product = std::string(
					String(item.get("product", String())).utf8().get_data());
				// F0: estoque do `fuel` generico no armazem de um save antigo:
				// rateado nas tres grades (mesmas fracoes da refinaria).
				if (legacy_fuel_migration && product == "fuel") {
					const double tons = safe_nonneg(
						double(item.get("tons", 0.0)));
					const double inflow = std::min(tons,
						safe_nonneg(double(item.get("inflow_t", 0.0))));
					site.stock[legacy_gasoline] +=
						tons * kLegacyFuelGasolineShare;
					site.stock[legacy_diesel] +=
						tons * kLegacyFuelDieselShare;
					site.stock[legacy_jet] += tons * kLegacyFuelJetShare;
					site.inflow_stock[legacy_gasoline] +=
						inflow * kLegacyFuelGasolineShare;
					site.inflow_stock[legacy_diesel] +=
						inflow * kLegacyFuelDieselShare;
					site.inflow_stock[legacy_jet] +=
						inflow * kLegacyFuelJetShare;
					continue;
				}
				const auto product_found = ws.product_lookup.find(product);
				if (product_found == ws.product_lookup.end()) {
					continue;
				}
				const std::size_t product_index =
					static_cast<std::size_t>(product_found->second);
				if (product_index >= site.stock.size()) {
					continue;
				}
				const double tons = safe_nonneg(
					double(item.get("tons", 0.0)));
				const double inflow = std::min(tons,
					safe_nonneg(double(item.get("inflow_t", 0.0))));
				site.stock[product_index] += tons;
				site.inflow_stock[product_index] += inflow;
			}
			ws.storage_sites.push_back(std::move(site));
		}
	}
	// C2c (v31/D-108) — REGIMES REAIS e SUCESSÃO de moeda.
	// 1. O bloco salvo (v31) manda; save v30 e anteriores fica com o que o
	//    `set_fx_regimes` carregou do arquivo ANTES do load (o mundo antigo
	//    recebe os regimes reais — decisão D-108a).
	if (data.has("fx_regimes")) {
		// v31: o bloco do save substitui o que veio do arquivo.
		ws.fx_regime.clear();
		ws.fx_no_policy_nations.clear();
		ws.fx_regime_source.clear();
		const Dictionary block = data.get("fx_regimes", Dictionary());
		ws.fx_regime_source = std::string(
			String(block.get("source", "")).utf8().get_data());
		const Variant no_policy_variant = block.get("no_policy", Array());
		if (no_policy_variant.get_type() == Variant::ARRAY) {
			const Array no_policy = no_policy_variant;
			for (int index = 0; index < no_policy.size(); ++index) {
				const std::string tag(String(no_policy[index]).utf8().get_data());
				if (!tag.empty()) {
					ws.fx_no_policy_nations.push_back(tag);
				}
			}
		}
		const Variant rows_variant = block.get("currencies", Dictionary());
		if (rows_variant.get_type() == Variant::DICTIONARY) {
			const Dictionary rows = rows_variant;
			for (const auto& row_entry : rows.entries()) {
				if (row_entry.first.empty()
						|| row_entry.second.get_type()
							!= Variant::DICTIONARY) {
					continue;
				}
				const std::string code(
					String(row_entry.first).utf8().get_data());
				const Dictionary row = row_entry.second;
				FxRegimeInfo info;
				info.regime = central_bank::regime_from_name(
					std::string(String(row.get("regime", "")).utf8().get_data()),
					central_bank::kRegimeBand);
				info.anchor = std::string(String(row.get("anchor", ""))
					.utf8().get_data());
				info.anchor_type = std::string(String(row.get("anchor_type",
					"none")).utf8().get_data());
				info.anchor_source = std::string(String(row.get(
					"anchor_source", "")).utf8().get_data());
				info.issuer = std::string(String(row.get("issuer", ""))
					.utf8().get_data());
				info.locked = bool(row.get("locked", false));
				info.source = std::string(String(row.get("source", ""))
					.utf8().get_data());
				const Variant basket_variant = row.get("basket", Variant());
				if (basket_variant.get_type() == Variant::DICTIONARY) {
					const Dictionary basket = basket_variant;
					for (const auto& unit : basket.entries()) {
						const std::string unit_code(
							String(unit.first).utf8().get_data());
						const double weight = double(unit.second);
						if (!unit_code.empty() && std::isfinite(weight)
								&& weight > 0.0) {
							info.basket[unit_code] = weight;
						}
					}
				}
				ws.fx_regime[code] = std::move(info);
			}
		}
	}
	// 2. O regime SALVO da moeda acompanha o regime real (o dado vence o
	//    "peg administrativo" que o save v30 carregava por default).
	for (Currency& currency : ws.currencies) {
		const auto found = ws.fx_regime.find(currency.code);
		if (found == ws.fx_regime.end()) {
			continue;
		}
		currency.exchange_regime = found->second.regime;
		currency.floating = found->second.regime
			!= central_bank::kRegimePeg;
	}
	// 3. Moeda extinta (D-108e): funde no substituto conservando valor.
	for (const CurrencySuccession& row : kCurrencySuccessions) {
		exchange::migrate_currency(ws, row.from, row.to,
			row.units_per_target);
	}
	// 4. Paridade cruzada onde o save antigo não tinha paridade.
	exchange::initialize_anchors(ws);
	// Índices derivados dos planos (cidade × produto) e a resolução do bem
	// `fertilizer`: só agora as cidades existem.
	core.rebuild_crop_indexes();
	// G2: mapeamento produto→tipo e índice de cidade dos armazéns carregados.
	rebuild_storage_indexes(ws);
	// B5c (doc §5.2/§5.4, `save_mixed_refused`): uma folha monetaria do
	// manifesto recusada (tipo errado, conta negativa fora da lista assinada,
	// caminho fora do manifesto) INVALIDA o save. Nada de conversao silenciosa:
	// o mundo nao fica ativo e o resto do load (migracoes de pos-carga) nao
	// roda sobre um estado que nao corresponde ao documento.
	if (money_load_diagnostics().errors > 0) {
		ws.active = false;
		ws.load_refused = true;
		return;
	}
	// BORDA (doc §5.2): a migracao de leitura v47 -> v48 converteu `migrated`
	// folhas com `llround` (uma vez por conta). O numero vai para o log de
	// diagnostico (so' com `OGS_MONEY_TRACE`), nunca para o save.
	if (version < 48 && money_load_diagnostics().migrated > 0
			&& std::getenv("OGS_MONEY_TRACE") != nullptr) {
		std::fprintf(stdout, "[money-migration] version=%d leaves=%d\n",
			version, money_load_diagnostics().migrated);
	}
	// C5 (D-112): v32 e anteriores recebem a bolsa criada aqui (preço =
	// patrimônio medido, carteira do default declarado); v33+ só completa
	// linhas novas. Depende de grupos, construções e bancos já carregados.
	stock::after_load(ws, version);
	// C6 (D-114): v33 e anteriores recebem os bancos CALMOS (confianca 1,0),
	// fundo 0 e nenhum evento; v34+ carrega o estado salvo.
	bank_crisis::after_load(ws, version);
	// R6b (rework.services_demand, D7): sem bloco (save antigo ou ON novo) a
	// transicao e' semeada pelo estado CORRENTE — dia 0 = estado atual, sem
	// salto (legado = service_jobs - Sigma business.jobs; EMA = demanda do
	// dia). `seed_services_demand` pula cidade com marcador, entao um save com
	// bloco nunca e' re-semeado. Com a flag OFF nada e' tocado.
	if (ws.services_demand) {
		core.seed_services_demand();
	}
	// R6c (rework.informality_endogenous, D7): sem bloco (save antigo/ON novo)
	// a semeadura usa o estado CORRENTE (dia 0 = estado atual): estoque =
	// inf x desemprego, faixas do fluxo vazias, rampa = 12. Cidade com bloco
	// nunca e' re-semeada (`informal_endogenous_ready`). Com a flag OFF nada
	// e' tocado e o load continua byte-identico.
	if (ws.informality_endogenous) {
		core.seed_informality_endogenous();
	}
}

} // namespace ogs::save