#pragma once
// C4 (D-110) — BANCOS COM DONO: público, privado nacional e estrangeiro.
// Desenho e contrato: docs/economy/C4_banks.md.
//
// A C3 (D-107) tinha "1 banco agregado por nação" como credor mínimo, sem
// depósito e sem capital. A C4 o substitui por até três bancos com dono:
//
//   * PÚBLICO   — dono o Estado/Tesouro da nação (`owner_kind = state`);
//   * PRIVADO   — dono as famílias da nação (`owner_kind = national`);
//   * ESTRANGEIRO — dono a nação de origem (`owner_kind = foreign`), só existe
//     quando banks.json declara a presença (nunca inventado).
//
// Dinheiro bancário: o empréstimo cria DEPÓSITO (passivo do banco, caixa do
// tomador), não M0 — `money_total` sobe e `M0` não (M1 = M0 + depósitos). O
// pagamento do principal e o juro DESTROEM depósito; o juro vira patrimônio do
// banco; o calote vira perda no patrimônio (C6 resolve, não esta fase).
//
// Cada grupo tem UM banco credor (regra declarada no §3 do doc): grupo estatal
// → banco público (crédito dirigido); os demais → papel sorteado por hash
// estável do id contra as participações declaradas. Isso mantém a matemática
// da C3 por par banco↔grupo e `Σ group.debt = Σ bank.loans`.
//
// Default do jogo: crédito DESLIGADO (`enabled = false`) — o mundo default não
// muda. Os bancos existem com posição zero; nada é inventado.

#include "world_state.h"

#include <string>
#include <vector>

namespace ogs {

namespace balance {
struct GroupSheet;
}
class SimCore;

namespace bank {

// --- Defaults de jogo (espelho de data/definitions/economy/bank_credit.json)
constexpr double kSpreadDefault = 0.02;          // 2 p.p. sobre a taxa básica
constexpr double kLeverageCapDefault = 1.0;      // dívida ≤ 1 × patrimônio
constexpr double kInterestCoverDefault = 2.0;    // lucro anual ≥ 2 × juro anual
constexpr int kDefaultDaysDefault = 30;          // dias insolvente até o calote
constexpr int kInterestArrearsDaysDefault = 90;  // dias de juros em atraso ate o calote
constexpr double kRepayShareDefault = 0.5;       // metade do excedente por dia
constexpr double kDaysPerYear = 365.0;
constexpr double kWorkingCapitalDays = 30.0;     // caixa de giro protegido
// §12.3.7 (R6): cap anti-explosão de reaberturas FINANCIADAS por nação/dia.
// Default de balanceamento declarado (bank_credit.json, `default de jogo`):
// o baseline medido reabriu 262 minas em 90 d (2,91/dia no mundo inteiro);
// 4 por nação/dia é o teto declarado a calibrar no gate 90 d.
constexpr int kReopenCreditMaxPerNationDayDefault = 4;
// §13 (R6): crédito de safra (custeio). Defaults de jogo declarados
// (bank_credit.json, `source: default de jogo`): a feature nasce DESLIGADA;
// lead 10 dias antes do início da janela de plantio; teto de 0,5 da receita
// esperada da safra; cap de 24 contratos por nação/dia (calibrável no gate).
constexpr bool kSeasonalCreditEnabledDefault = false;
constexpr int kSeasonalCreditLeadDaysDefault = 10;
constexpr double kSeasonalCreditRevenueShareDefault = 0.5;
constexpr int kSeasonalCreditMaxPerNationDayDefault = 24;
// R7.3 (docs/economy/housing_r7.md secao 5.1-E8): limites declarados do perfil
// hipotecario (espelho de bank_credit.json, `source: default de jogo`).
constexpr int kHousingCreditMaxPerNationDayDefault = 8;
constexpr double kHousingCreditMaxShareOfLoansDefault = 0.30;

// --- C4: papéis, participações e dividendo (default de jogo declarado, §3/§4)
constexpr int kRolePublic = 0;
constexpr int kRolePrivate = 1;
constexpr int kRoleForeign = 2;
constexpr double kSharePublic = 0.45;   // com banco estrangeiro
constexpr double kSharePrivate = 0.40;
constexpr double kShareForeign = 0.15;
constexpr double kDividendPayoutDefault = 0.5;  // metade do lucro retido
constexpr int kDividendPeriodDays = 30;         // fechamento mensal

struct Policy {
	bool enabled = false;
	double spread = kSpreadDefault;
	double leverage_cap = kLeverageCapDefault;
	double interest_cover = kInterestCoverDefault;
	int default_days = kDefaultDaysDefault;
	int interest_arrears_days = kInterestArrearsDaysDefault;
	double repay_share = kRepayShareDefault;
	double dividend_payout = kDividendPayoutDefault;
};

// Política efetiva: estado salvo (ligado/desligado) + parâmetros de regra
// declarados (0 = default de sim/bank.h).
Policy policy(const WorldState& ws);

// Moeda da nação (vazio quando a nação não aparece em nenhuma moeda).
const std::string& currency_of_nation(const WorldState& ws,
	const std::string& nation);

// Taxa ANUAL do empréstimo = taxa básica efetiva da moeda (C2b1) + spread.
double loan_rate(const WorldState& ws, const std::string& nation);

// --- Identidade e papéis
const char* role_key(int role);                    // "public" | "private" | "foreign"
int role_from_key(const std::string& key);         // -1 = inválido
std::string bank_id(const std::string& nation, int role);

// Banco do papel; cria a linha zerada na primeira chamada (nome vazio =
// `no_data`, participação do default declarado).
Bank& ensure(WorldState& ws, const std::string& nation, int role);
Bank& ensure(WorldState& ws, const std::string& nation);  // papel público
const Bank* find(const WorldState& ws, const std::string& nation, int role);
const Bank* find(const WorldState& ws, const std::string& nation);
const Bank* find_id(const WorldState& ws, const std::string& id);

// Participação declarada de cada papel quando os três existem (renormaliza
// entre os existentes; 0 para papel ausente).
double declared_share(const WorldState& ws, const std::string& nation,
	int role);

// --- Definições (banks.json → nomes/estrangeiro). O parsing do JSON fica na
// fachada (`EconomySim::set_bank_definitions`); aqui só a regra.
struct NameData {
	std::string nation;
	std::string public_name;
	bool public_present = false;
	std::string private_name;
	bool private_present = false;
	std::string foreign_name;
	bool foreign_present = false;
	std::string foreign_origin;  // ISO3 do país de origem
};
// Cria/renomeia os bancos de cada nação do dado, renormaliza as participações
// e — quando o dado NÃO declara banco estrangeiro — funde o papel estrangeiro
// no privado CONSERVANDO todos os valores. Nunca inventa banco estrangeiro.
void apply_definitions(WorldState& ws, const std::vector<NameData>& defs);

// Patrimônio do banco: caixa + empréstimos + juros a receber − dívida com o
// BC − depósitos. Pode ser negativo: é a perda medida (§6 do doc).
double equity(const Bank& bank);
// Lucro retido = patrimônio − capital pago pelo dono (capital não é lucro).
double retained(const Bank& bank);

// Limite de crédito do grupo = min(alavancagem sobre o patrimônio,
// cobertura de juros do lucro anual). `sheet` pode vir pré-calculado.
double credit_limit(const WorldState& ws, const balance::GroupSheet& sheet,
	double rate = -1.0);
double credit_limit(const WorldState& ws, const Group& group,
	double rate = -1.0);

// §12.3.2 (R6): limite de crédito para REABERTURA DE CAPACIDADE. Mesma
// fórmula de `credit_limit`, trocando o lucro do último dia (≈ 0 numa planta
// hibernada — exatamente o caso que se quer financiar) pela margem PROJETADA
// anualizada da capacidade a reabrir:
//   annual = max(0, price - custo unitário) * qty * 365
//   limit  = min(leverage_cap * net_worth, annual / (rate * interest_cover))
//            - debt - payables
// `projected_annual_flow` é o valor anual já calculado pelo chamador (o
// portão tem preço, custo unitário, backlog e capacidade operável). A versão
// antiga continua bit a bit quando nenhum override é passado.
double credit_limit_for_capacity(const WorldState& ws,
	const balance::GroupSheet& sheet, double projected_annual_flow,
	double rate = -1.0);
double credit_limit_for_capacity(const WorldState& ws, const Group& group,
	double projected_annual_flow, double rate = -1.0);

// §12.3.7: cap de reaberturas financiadas por nação/dia (0 no estado = default
// compilado `kReopenCreditMaxPerNationDayDefault`).
int reopen_credit_max_per_nation_day(const WorldState& ws);
// §13: parâmetros efetivos do perfil de safra (0/não declarado = default
// compilado de bank_credit.json).
bool seasonal_credit_enabled(const WorldState& ws);
int seasonal_credit_lead_days(const WorldState& ws);
double seasonal_credit_revenue_share(const WorldState& ws);
int seasonal_credit_max_per_nation_day(const WorldState& ws);

// R7.3 (docs/economy/housing_r7.md secao 5.1): tabela declarada por rating do
// perfil hipotecario — LTV maximo (A 0.90, BBB 0.80, BB 0.70, B 0.60, CCC
// 0.40) e premio de taxa (A +0.00, BBB +0.01, BB +0.02, B +0.03, CCC +0.05).
double housing_ltv_max(const std::string& rating);
double housing_rate_premium(const std::string& rating);
// Taxa do contrato = oferta do banco escolhido (`offer_rate`) + premio.
double housing_credit_rate(const WorldState& ws, const Bank& bank,
	const std::string& rating);
// Limites efetivos do perfil (0 no estado = default compilado).
int housing_credit_max_per_nation_day(const WorldState& ws);
double housing_credit_max_share_of_loans(const WorldState& ws);
// Exposicao hipotecaria (principal em aberto) de um banco, somando os
// contratos das cidades.
double housing_credit_exposure(const WorldState& ws,
	const std::string& bank_id);
// Perna de credito da origem hipotecaria (mesmo modulo: escolha do banco por
// `choose_credit_bank`/`offer_rate`/`capacity`, capital ratio sem caso
// especial, criacao de M1 com o MESMO `Money` via out_money/out_bank_id,
// tudo-ou-nada e teto de exposicao por banco). Nao paga o vendedor.
bool lend_housing(WorldState& ws, const std::string& nation, Money amount,
	Money* out_money, std::string* out_bank_id, std::string* error);
// Origem mensal do perfil hipotecario por cidade (elegibilidade E1-E8):
// financiamento de UMA unidade FIRM no tier alvo do quintil; entrada sai da
// poupanca ao vendedor (soma-zero), principal M1 do banco ao vendedor,
// contrato CityHousingLoan e posse/tenure da venda (secao 4.3). Devolve o
// numero de contratos emitidos.
int originate_housing_month(WorldState& ws, SimCore& core,
	std::size_t city_index);
// Servico diario do perfil por cidade (secao 5.2): juro com carry, parcela
// por fracao de renda (kMortgageIncomeShare), pagamento da poupanca acima da
// reserva pela porta dos claims (queima de deposito ate bank.deposits, resto
// caixa), arrears/days_overdue e historico do quintil. Idempotente por dia
// (`CityHousing::service_day`). Devolve true quando rodou nesta chamada;
// `money_delta` recebe a queima de M1 em ticks (negativa).
bool service_housing_loans_city(WorldState& ws, const SimCore& core,
	std::size_t city_index, Money* money_delta);
// R7.3 etapa 3 (docs/economy/housing_r7.md secao 5.3): REO da retomada
// hipotecaria. `reo_holder` devolve o banco (ordem de id, primeiro com
// unidade REO no tier) que vende primeiro no mercado; `release_reo` baixa
// `units` do REO do banco no tier/cidade e o valor de livro proporcional em
// `Money` (audit). `reo_units_city`/`reo_book_value_city` sao leituras puras
// para o status (soma por cidade, valor de livro rateado por unidade).
void ensure_reo_shape(Bank& bank, std::size_t city_count);
// R7.3 (QA R7.3 bloqueio 3): move todo o REO (unidades por cidade/tier, dia
// de aquisicao mais antigo e valor de livro) de um banco para o sucessor
// (absorcao/charter/leilao/liquidacao). O REO nao some (spec 5.3); a casca
// absorvida fica com zero para `reo_holder` nao ficar sem destino.
void transfer_reo(Bank& from, Bank& to);
Bank* reo_holder(WorldState& ws, std::size_t city_index, int tier);
const Bank* reo_holder(const WorldState& ws, std::size_t city_index, int tier);
Money release_reo(Bank& bank, std::size_t city_index, int tier, double units);
double reo_units_city(const WorldState& ws, std::size_t city_index);
double reo_book_value_city(const WorldState& ws, std::size_t city_index);
// Leilao mensal das unidades REO com idade >= kReoHoldingDays ao preco de
// mercado x (1 - crisis.auction_discount), comprador institucional (pool de
// firmas da cidade) com caixa; produto -> bank.cash. Devolve unidades leiloadas.
int auction_reo_month(WorldState& ws, SimCore& core, std::size_t city_index);

// §12.3.9 (R6-diag): rotulo de DIAGNOSTICO de uma recusa de `lend`. Os cinco
// sub-motivos que o portao colapsava num contador unico "banco" ganham nome
// proprio (`banco_sem_capacidade`, `banco_sem_banco`, `banco_cortado_capital`,
// `banco_tudo_ou_nada`, `banco_sem_limite`); mensagem desconhecida cai em
// `banco_outro`. NAO muda regra economica: so' classifica o texto ja' recusado
// para o QA distinguir a recusa dominante do gate capcred.
const char* reopen_credit_refusal_reason(const std::string& error);

// Banco credor do grupo (regra declarada do §3). nullptr = nação sem banco.
const Bank* lender(const WorldState& ws, const Group& group);
Bank* lender(WorldState& ws, const Group& group);

// R2b1/R2b2 - competicao: taxa ofertada pelo banco (base + spread da
// politica + spread de solidez centrado na nacao, aditivo) e capacidade de
// credito nova = min(folga de capital, folga de liquidez). Sem a sub-flag
// `banks.deposits` a oferta e' exatamente `loan_rate` e a capacidade e'
// irrestrita (caminho de hoje).
double offer_rate(const WorldState& ws, const Bank& bank);
double capacity(const WorldState& ws, const Bank& bank);

// Empréstimo ao grupo, limitado pelo crédito disponível. Cria depósito
// (dinheiro bancário) e não M0. Devolve `false` com `error` quando recusado;
// `out_amount` é o concedido (pode ser menor).
// §12.3.2: `limit_override` (opcional) troca o limite do tomador pelo limite
// de CAPACIDADE calculado pelo portão; `min_amount` (tudo ou nada) recusa o
// empréstimo INTEIRO — nada é concedido — quando o valor disponível fica
// abaixo dele. O contrato antigo (sem os dois) é bit a bit.
// §13: opcionalmente devolve o MESMO `Money` desembolsado e o banco credor
// escolhido (sem segunda quantização no chamador).
bool lend(WorldState& ws, const std::string& group_id, double amount,
	double* out_amount, std::string* error,
	const double* limit_override = nullptr, double min_amount = 0.0,
	Money* out_money = nullptr, std::string* out_bank_id = nullptr);

// D-126: crédito de capital de giro das firmas privadas e dos serviços de uma
// cidade. O tomador é o caixa agregado da cidade (`firm_cash`); o passivo fica
// em `City::firm_debt` e a contraparte no banco PÚBLICO da nação (o mesmo
// credor da regra C4). Cria depósito (dinheiro bancário), nunca M0. O chamador
// já limita o pedido; aqui só se aplica o aperto de capital da C6.
bool lend_city(WorldState& ws, const std::string& city_id, double amount,
	double* out_amount, std::string* error);

// Capital pago pelo dono do banco (Tesouro, famílias ou exterior). Conservado:
// não cria dinheiro. `out_paid` = efetivamente pago.
double inject_capital(WorldState& ws, const std::string& nation, int role,
	double amount, double* out_paid, std::string* error);
// Compatibilidade C3: capital do banco público (dono Estado).
double inject_capital(WorldState& ws, const std::string& nation, double amount,
	double* out_paid, std::string* error);

// Juro do envelope de crédito da safra (D-105): o caixa do tomador já foi
// debitado pelo chamador; credita o banco público da nação. Sem banco público
// devolve 0 (o valor NÃO é cobrado; ausência declarada).
// B7: o valor e' `Money` — o tomador quantiza UMA vez (ticks), o banco credita
// o MESMO `Money` no caixa e no acumulador e devolve o EFETIVO creditado.
Money receive_harvest_interest(WorldState& ws, const std::string& nation,
	Money amount, const std::string& bank_id = std::string());

// --- R2a (rework.banks) — capital, adequação, depósitos de funding --------
// Depósito total (D_t = D_l + D_f): base da C6. `deposits` permanece só o
// criado por empréstimo; M0 usa apenas ele.
double total_deposits(const Bank& bank);
// Claim de funding somado nas cidades + grupos (deve ser == Σ D_f).
double deposit_claims_total(const WorldState& ws);
// Piso de liquidez do dividendo: min_reserve_ratio × D_t.
double liquidity_floor(const WorldState& ws, const Bank& bank);

// R2b1 (fix A1): migração do load. Save v44 antigo (sem `debt_claims` no
// grupo/cidade) tem a dívida agregada atribuída ao credor da regra de hoje
// (`lender()` para grupos, banco público para a cidade). Idempotente; só
// roda com `banks.deposits` ligado.
void rebuild_claims_after_load(WorldState& ws);

// Semeia o capital PAGO do papel privado no dia 0 por realocação
// (`pop.savings`), nunca por emissão. O papel público nasce com 0 e é
// capitalizado no fecho mensal por `capitalize_public_monthly`; nenhum papel
// `none`/`no_data` é capitalizado. Só roda em mundo novo (o chamador garante).
void seed_capital(WorldState& ws);
// Fecho mensal: `pay = min(alvo_restante, X × max(0, saldo − piso))`, com
// ticket mínimo; usa `treasury::spend` (nunca `government_budget` como caixa
// quando o Tesouro está ligado). Deve rodar ANTES de `treasury::start_month`.
void capitalize_public_monthly(WorldState& ws);

// Sweep diário do EXCESSO sobre o colchão protegido (cesta de
// `protected_food_months` + orçamento regional do mês) das regiões e das
// empresas. Move caixa para `bank.cash` e cria `deposits_funding` + claim;
// `money_total`, `M0_gross` e o broad ficam constantes.
void sweep_deposits(WorldState& ws);
// R2b1: realocacao MENSAL dos claims de funding entre os bancos presentes da
// nacao pelo score declarado (`deposits_alloc`: relacionamento/solidez/
// pendulo). Move o claim e o caixa de lastro JUNTOS (Δclaim = ΔD_f =
// Δbank.cash, `money_total` constante); `bank.deposits` (D_l) nao muda.
// Determinista: cidades/grupos e contas em ordem de id. Sem a sub-flag
// `deposits` e' no-op.
void allocate_deposits_monthly(WorldState& ws);
// Remove/reassocia claims quando um banco é absorvido (C6). Mantém
// `Σ claims == Σ D_f`.
void reassign_claims(WorldState& ws, const std::string& from_bank,
	const std::string& to_bank);
// R2c: move os claims de DIVIDA (loans/arrears dos tomadores) do credor que
// saiu para o comprador/charter, fundindo por tomador e mantendo a ordem por
// `bank_id`. Sem isto a carteira muda de dono e o claim fica orfao (t200).
void reassign_debt_claims(WorldState& ws, const std::string& from_bank,
	const std::string& to_bank);
// R2c: renormaliza as participacoes dos papeis ATIVOS (nao absorvidos) da
// nacao depois de um charter/entrada privada. Nao move dinheiro.
void refresh_shares(WorldState& ws, const std::string& nation);
// Corte pro rata de `amount` nos claims de funding do banco (bail-in D_f):
// reduz `D_f` e o claim na mesma proporção, sem tocar em caixa.
double cut_funding_claims(WorldState& ws, const std::string& bank_id,
	double amount);

// Fecho mensal do dividendo (mesma regra da fase, exposta para o teste):
// debita `bank.cash` e credita o dono; nunca cria depósito (ΔD = 0).
void pay_dividends(WorldState& ws);

// Fase do dia: juros, atraso, amortização, calote e dividendo mensal.// Devolve o nº de calotes. `bank_money_delta` (opcional) recebe a criação/
// destruição de dinheiro bancário que o invariante soma ao `money_total`:
// juro pago e amortização (−) e dividendo (+). O caixa tomado na execução
// apenas troca depósito por caixa do banco e não entra nesse fluxo.
// R7.3: `core` (opcional) permite o servico hipotecario diario dentro da fase
// (o chamador SimCore::phase_credit passa `this`; testes diretos usam o
// fallback local sem efeitos).
int phase(WorldState& ws, double* bank_money_delta = nullptr,
	const SimCore* core = nullptr);

struct Totals {
	double loans = 0.0;
	double arrears = 0.0;
	double deposits = 0.0;
	// R2a: D_f, alvo do modelo, seed e adequacao.
	double deposits_funding = 0.0;
	double capital_target = 0.0;
	double capital_ratio = 0.0;
	double paid_in_ratio = 0.0;
	double bc_borrowing = 0.0;
	double cash = 0.0;
	double capital = 0.0;
	double equity = 0.0;
	double retained = 0.0;
	double writeoffs = 0.0;
	double interest_income = 0.0;
	double interest_expense = 0.0;
	double dividends = 0.0;
	double remittance = 0.0;
	double remittance_origin = 0.0;
	double harvest_interest = 0.0;
	int defaults = 0;
	int loans_count = 0;
	int banks = 0;
};
Totals totals(const WorldState& ws);
double total_group_debt(const WorldState& ws);
double total_group_arrears(const WorldState& ws);
double deposits_total(const WorldState& ws);

} // namespace bank
} // namespace ogs
