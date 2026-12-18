#pragma once
// Núcleo da simulação econômica (S5b do docs/economy/core_refactor_plan.md).
// C++ puro (só STL, via world_state.h/sim_types.h) — nada de godot_cpp.
//
// A classe `ogs::SimCore` recebe o `WorldState&` na construção e executa a
// ordem do dia: um prólogo (retrato, dinheiro, dia, obras, índices, preços de
// abertura) seguido de uma fase por etapa econômica. A fachada `EconomySim`
// (economy_sim.*) guarda UM `WorldState ws_` e UM `SimCore sim_core_{ws_}`,
// converte Godot <-> sim e loga os invariantes (o núcleo não emite push_error).
//
// S5b é fatiado: a cada commit um grupo de fases migra de `EconomySim` para
// cá. As fases que ainda não migraram continuam inline no `tick_core`.

#include "prices_cost.h"
#include "sim_labor.h"
#include "thread_pool.h"
#include "world_state.h"

#include <map>
#include <memory>
#include <unordered_map>
#include <utility>

namespace ogs {

// Token seguro para id determinístico (letras/números; o resto vira '-').
inline std::string sane_token(const std::string& text) {
	std::string out;
	out.reserve(text.size());
	for (const char c : text) {
		const unsigned char u = static_cast<unsigned char>(c);
		const bool ok = (u >= 'A' && u <= 'Z') || (u >= 'a' && u <= 'z')
			|| (u >= '0' && u <= '9');
		out.push_back(ok ? c : '-');
	}
	while (!out.empty() && out.back() == '-') {
		out.pop_back();
	}
	return out.empty() ? std::string("X") : out;
}

// S16 — buffer de redução por cidade para as fases de renda/consumo. As
// contribuições de cada cidade aos acumuladores globais (`foreign_cash`,
// `consumed_total`, `consumed_today`) são gravadas em slots disjuntos
// (índice da cidade × produto) e reduzidas em ordem crescente de cidade numa
// passada serial — reproduz a ordem de soma do loop serial original.
struct CityAccumScratch {
	// B5a: saidas para o exterior em `Money` (ticks) - o valor que a cidade
	// credita e' o MESMO que o fantasma debita no fecho.
	std::vector<Money> foreign;            // por cidade (saídas p/ o exterior)
	std::vector<double> consumed_total;   // cidade × produto
	std::vector<double> consumed_today;   // cidade × produto
	std::size_t n_products = 0;
	// R8.7 (vehicle_pop_demand): quantidade de veiculos comprada pelas pops
	// por cidade x modal (0 truck, 1 ship, 2 plane), reduzida serialmente.
	std::vector<double> vehicle_pop_units;
	// R5b: diag do Maslow por cidade. `allocate_maslow` roda dentro do
	// parallel_for da renda; gravar direto em `ws_.maslow_diag` era um
	// read-modify-write compartilhado (perdia incrementos e o status/hash
	// mudava entre N=1 e N>1). Cada cidade grava o seu slot e `phase_income`
	// reduz em ordem crescente de indice. Vazio = chamada direta (testes):
	// `allocate_maslow` cai no caminho antigo e actualiza o diag na hora.
	struct MaslowDiagSlot {
		bool checked = false;
		long long cells = 0;
		bool violation = false;
		double max_identity_error = 0.0;
		double max_budget_error = 0.0;
		double max_double_entry_error = 0.0;
	};
	std::vector<MaslowDiagSlot> maslow_diag;
	// R3d/D-139: credito ao Tesouro da nacao (net_tax > 0) na renda paralela.
	// Deferido para a passada serial em ordem de cidade, como no loop serial
	// original (evita escrita concorrente no mapa `nation_treasury`).
	std::vector<double> treasury_collect;
};

// R4b-1 (rework.prices.arbitrage): passada de arbitragem "comprar barato".
// A oferta e' a escada de custo ENTREGUE (ancora de origem x competitividade +
// frete; tarifa incluida e hoje zero) montada com o preco de ABERTURA dos dois
// lados (M9). A liquidacao e' a da R3c (trade_firm_pay/firm_receive/
// settle_freight); nada de governo e nada de moeda criada.
struct ArbOffer {
	int seller_index = -1;
	double origin_anchor = 0.0;
	double unit_freight = 0.0;
	double unit_tariff = 0.0;
	double delivered = 0.0;
	// Custo usado so' na ordenacao (R3c: entregue com o bonus de permanencia
	// de 1%). Sem bonus e' igual a `delivered`.
	double sort_cost = 0.0;
};

// R4b-1 (M1): parametros da escada compartilhada por `trade_national`,
// `trade_world` e `trade_arbitrage`. Cada chamador declara a fonte de preco,
// o escopo do par e o eventual bonus; a aritmetica e o desempate sao unicos.
enum class OfferPriceSource {
	Market,  // preco corrente do mercado do vendedor (R3a/R3c)
	Open,    // preco de ABERTURA do dia (R4b-1, M9)
};

enum class OfferScope {
	SameNation,        // R3a: so' cidades da mesma nacao
	CrossNation,       // R3c: so' cidades de outra nacao
	AnyWithWorldGate,  // R4b-1: qualquer par; cross-border exige `world_trade`
};

struct OfferLadderParams {
	OfferPriceSource price_source = OfferPriceSource::Market;
	OfferScope scope = OfferScope::AnyWithWorldGate;
	bool apply_tariff = false;
	bool supplier_bonus = false;
	std::string last_supplier;
};

// R4b-1 (M1): parametros da liquidacao compartilhada. Os modos preservam o
// caminho exato de cada camada (R3a inclui governo e frete historico; R3c e
// arbitragem usam caixa privado + `settle_freight`).
enum class ShipmentPaymentMode {
	FirmOnly,          // so' caixa privado (R3c e arbitragem)
	FirmAndGovernment, // firmas + orcamento (R3a, camada nacional)
};

enum class ShipmentFreightChannel {
	SettleFreight,   // R3c/arbitragem: `settle_freight` (R3b, BoP)
	NationalLegacy,  // R3a: `firm_receive`/`service_receive` pelo `freight_owner`
};

struct ShipmentParams {
	bool check_capacity = false;  // teto por habitante (R3a/R3c)
	bool cap_by_payable = true;   // corta a quantidade pelo caixa (R3a/R3c)
	ShipmentPaymentMode payment = ShipmentPaymentMode::FirmOnly;
	bool reconcile_to_paid = false;  // arbitragem: quantidade = pago / entregue
	bool freight_from_unit = true;   // R3: quantidade x frete unitario
	ShipmentFreightChannel freight_channel =
		ShipmentFreightChannel::SettleFreight;
	bool order_freight_from_legs = true;  // R3c/arbitragem: custo real das legs
	// ESCALA §17.13/B2: camadas nacional/mundial nao podem consumir o cais
	// reservado para a comida (`resto_p - r_p`). A comida e a arbitragem usam
	// o resto inteiro (a reserva ja' foi gasta ou liberada quando elas rodam).
	bool respect_food_reserve = false;
};

struct ArbShipmentResult {
	bool settled = false;
	double amount = 0.0;
	double paid = 0.0;
	double goods_value = 0.0;
	double freight = 0.0;
	double tariff = 0.0;
	// ESCALA §19.13 (b2b_v1): toneladas que cada cap RECUSOU antes de liquidar
	// (sempre zero no caminho OFF). O contrato B2B agrega estes numeros nos
	// contadores `b2b_blocked_*`; os demais chamadores ignoram.
	double blocked_port = 0.0;
	double blocked_cash = 0.0;
	double blocked_fleet = 0.0;
};

// Contadores de leitura do R4b-1 (runtime puro; nao entram no save nem no
// digest). `*_today` zeram quando o dia muda; os totais acumulam o run.
struct ArbStats {
	double tons = 0.0;
	double value = 0.0;
	double spread_sum = 0.0;
	double debit_sum = 0.0;
	double credit_sum = 0.0;
	int shipments = 0;
	int spread_le0 = 0;
	int days_active = 0;
	int last_day = -1;
	int last_active_day = -1;
	double tons_today = 0.0;
	double value_today = 0.0;
	double spread_sum_today = 0.0;
	int shipments_today = 0;
	int spread_le0_today = 0;
	int guard_blocked = 0;
	std::vector<double> spread_samples;
	std::vector<double> spread_samples_today;
	std::vector<double> tons_by_product;
	std::vector<double> value_by_product;
	std::vector<double> cif_over_ma30_sum;
	std::vector<int> cif_over_ma30_count;
	std::vector<int> shipments_by_product;
	std::vector<int> guard_blocked_by_product;
	// "": produto sem embarque; "local_pair" = sem MA30; "local_pair+ma30_guard"
	// = MA30 com dado (guarda 3x ativa).
	std::vector<std::string> reference;
	// R4b-2 (vender caro): publicacao SEPARADA da perna de compra. Os mesmos
	// campos, medidos so' na venda; o gate C continua lendo `tons`/`value` da
	// compra e o gate D le' os pares de estoque abaixo.
	double sell_tons = 0.0;
	double sell_value = 0.0;
	double sell_spread_sum = 0.0;
	double sell_debit_sum = 0.0;
	double sell_credit_sum = 0.0;
	int sell_shipments = 0;
	int sell_spread_le0 = 0;
	int sell_days_active = 0;
	int sell_last_active_day = -1;
	double sell_tons_today = 0.0;
	double sell_value_today = 0.0;
	double sell_spread_sum_today = 0.0;
	int sell_shipments_today = 0;
	int sell_spread_le0_today = 0;
	int sell_guard_blocked = 0;
	std::vector<double> sell_spread_samples;
	std::vector<double> sell_spread_samples_today;
	std::vector<double> sell_tons_by_product;
	std::vector<double> sell_value_by_product;
	std::vector<double> sell_cif_over_ma30_sum;
	std::vector<int> sell_cif_over_ma30_count;
	std::vector<int> sell_shipments_by_product;
	std::vector<int> sell_guard_blocked_by_product;
	std::vector<std::string> sell_reference;
	// D16 (R4b-2 t3): composicao da venda por escopo — tonelagem enviada a
	// destino da MESMA nacao (prioridade D16) x destino estrangeiro.
	double sell_national_tons = 0.0;
	double sell_foreign_tons = 0.0;
	int sell_national_shipments = 0;
	int sell_foreign_shipments = 0;
	// Gate D: pares (cidade vendedora, produto) com venda de arbitragem no run.
	// O estoque e' lido do `ws_` no diagnostico (serie diaria do vendedor).
	std::map<std::pair<int, int>, double> sell_stock_by_pair;
	// Tonelagem vendida no DIA por par (zerada na virada do dia).
	std::map<std::pair<int, int>, double> sell_today_by_pair;
	// Gate D: o par vendedor x produto e' insumo de receita EM USO na cidade
	// vendedora? Publicado junto da serie para o gate filtrar o PAR correto.
	std::map<std::pair<int, int>, bool> sell_essential_by_pair;
};

class SimCore {
public:
	explicit SimCore(WorldState& ws);

	// ------------------------------------------------------------------
	// S16 — paralelismo determinístico por cidade.
	// ------------------------------------------------------------------
	// Define o número de threads das fases por cidade: 1 = serial (default);
	// <= 0 = automático (min(núcleos - 2, 8)); > 1 = esse número. As fases
	// globais (trade, fiscal, câmbio, invariantes) seguem seriais.
	void set_sim_threads(int threads);
	int sim_threads() const { return sim_threads_; }
	// Pool proprio de threads (criado sob demanda com `effective_threads()`).
	// Usado pelas fases paralelas dentro do tick (writer unico); nunca por
	// get_status. Expoe o pool para fases fora do SimCore (ex.: IA de grupos
	// em THINK/ACT, docs/economy/parallel_sim.md sec 10.3).
	ThreadPool& thread_pool() { return pool(); }

	// ------------------------------------------------------------------
	// Fases da ordem do dia (crescem a cada fatia de S5b).
	// ------------------------------------------------------------------
	// Prólogo: retrato para reversão, dinheiro antes, avanço do dia, obras de
	// porto, remoção de falidos/esgotados, índices e preços de abertura.
	void prologue();
	// 1. Chegada das cargas pedidas no dia anterior.
	void phase_arrival();
	// 2. Zera os fluxos do dia.
	void phase_reset();
	// 2b-G. Agricultura sazonal (sim/agriculture.cpp): plantio/fertilizante,
	// colheita DENTRO da janela (fora dela o fluxo é zero), perda de
	// armazenagem mensal e perecibilidade dos bens da cadeia. Roda antes da
	// produção: a safra do dia já está no estoque quando o comércio abre.
	void phase_agriculture();
	// §13 (R6): crédito de safra (custeio). Desembolso quando
	// `plant_delta == seasonal_credit_lead_days`, sub-fase imediatamente ANTES
	// de `phase_agriculture` (o lote diário do plantio já vê o room). O
	// estorno do carimbo não usado roda no fim de `phase_trade`.
	void phase_seasonal_credit();
	// D-125: eficiência de produção (transição sem produção, combustível do
	// equipamento e maturação da planta). Roda depois do reset e antes da
	// agricultura/produção: a safra e a produção do dia já usam a eficiência
	// atualizada.
	void phase_efficiency();
	// 2a. B1: demografia — cadência mensal (A6) por cidade. Move as coortes
	// etárias um mês (nascimentos, mortes e envelhecimento) e reaplica o perfil
	// que depende da idade. Laço SERIAL (determinístico).
	void phase_demography();
	// 2b. F4: manutenção/compra mensal da frota e zera a fila do dia. Roda
	// antes do comércio para combustível/veículos comprados já valerem hoje.
	void phase_fleet();
	// R8.3 etapa 1 (rework.fleet_acquisition): passo diario determinista de
	// aquisicao a vista de veiculos pelo grupo dono do pool (ordem por id,
	// caixa do grupo -> vendedor, estoque real do mercado) e espelho no
	// agregado nacional. No-op com a flag OFF. Chamado por `phase_fleet`.
	void fleet_acquisition_step();
	// R8.4 etapa 1 (rework.fleet_acquisition): preco-ancora do veiculo por
	// modal na nacao (menor `market.price * competitiveness` entre cidades
	// vendedoras, mesma porta da compra R8.3; 0 sem vendedor, I6).
	double fleet_vehicle_anchor_price(const std::string& nation,
		int modal) const;
	// R8.4 iteracao 2: alvo diario da reserva de capex por grupo dono
	// (baixas do mes anterior x preco-ancora por modal; 1o mes usa as baixas
	// do mes corrente ou a estimativa pelo wear declarada). Nao move dinheiro.
	std::unordered_map<std::string, double>
		fleet_capex_reserve_targets_by_group() const;
	// R8.4 iteracao 2: virada de mes dos contadores de baixas dos pools
	// (`month_baixas` -> `prev_month_baixas`, zera o do mes corrente).
	void fleet_capex_reserve_advance_month();
	// 3. Mercado de trabalho e salários.
	void phase_labor();
	// 4. Produção: cada construção declara insumo e produto.
	void phase_production();
	// 4c-bis. R3a: camada nacional (no-op sem `rework.external.national_layer`).
	// O excedente de uma cidade atende primeiro a demanda insatisfeita de outra
	// cidade da mesma nação, antes da exportação ao fantasma.
	void phase_national();
	// 4c-ter. R3c: camada mundial de matching entre paises (bens nao
	// alimentares). Sem `rework.external.world_trade` e no-op bit-identico.
	void phase_world();
	// 2b-R3b. Frete ao dono da frota: devolve em parcelas determinísticas o
	// estoque LEGADO de `transport_cash` ao setor privado das regiões de
	// origem (pro rata à atividade de frete medida). No-op sem a flag
	// `rework.external.freight_owner`/`freight`; conserva o dinheiro (o valor
	// sai do vaso e entra no caixa privado, nunca é criado).
	void phase_freight_return();
	// R3b - frete ao dono da frota. `settle_freight` credita o frete de um
	// embarque: OFF mantém o caminho histórico (o comprador credita a si
	// mesmo); ON credita o canal R1 da ORIGEM (bolso de firmas, `firm_sub`, o
	// mesmo que pagou a carga; `service_sub` não compra comida) e registra a
	// atividade da cidade de origem para a rampa.
	// `settle_transport_fee` faz o mesmo para a taxa de acesso cobrada dentro
	// da própria região (comida regional e pulmão de armazenagem), que antes
	// ia ao vaso global `transport_cash`. Nos dois casos o pagador já debitou:
	// nada é criado.
	void settle_freight(City& buyer, City& seller, Money freight);
	// R8.2 etapa 1 (rework.fleet_freight): rateia o frete entre os pools donos
	// da nacao vendedora (maior-resto, ordem por id) e credita o grupo dono;
	// devolve false quando nao ha pool com grupo dono (cai no caminho legado
	// de origem, inclusive as nacoes sem grupo).
	bool settle_fleet_freight(City& buyer, City& seller, Money freight);
	// R8.2 etapa 1: demurrage continua NO CAMINHO LEGADO desta leva (secao 7
	// do doc: nao se muda fluxo de dinheiro sem decisao).
	void settle_demurrage(City& buyer, City& seller, Money value);
	void settle_transport_fee(City& origin, Money value);
	// 4c. Recursos brutos (minerais, soja, algodão e madeira): exportação.
	void phase_raw();
	// 5. Renda das famílias, impostos, transferências e consumo alimentar.
	void phase_income();
	// 5b. §19 W3: mercado de moradia (aluguel, construção e aperto). Roda
	// depois da comida (a POP já comprou a cesta) e antes de serviços/comércio:
	// o aluguel só usa a poupança acima da reserva de comida.
	void phase_housing();
	// F8. Serviços: demanda das classes, B2B, governo, exportação, produção dos
	// negócios, preço, entrada e saída — uma cidade por vez.
	void phase_services();
	// 5c3 (R3d). Serviços exportados liquidados com comprador REAL de outra
	// nação (caixa `service_external_room`, R1a/R2b1) depois da
	// `phase_services`. Sem `services_grant` é no-op bit-idêntico ao R3c.
	void phase_services_external();
	// 6. Comércio de alimento (cesta de calorias) e dos demais bens.
	void phase_trade();
	// R4b-1: passada de arbitragem por preco, ultimo passo de `phase_trade`
	// (depois de `trade_food`/`trade_goods` e antes de `finalize_day`). No-op
	// bit-identico quando `prices.arbitrage` esta OFF. Exposta para os testes
	// unitarios chamarem a passada isolada.
	void trade_arbitrage();
	// Leitura dos contadores da passada (diagnostico, sem estado de regra).
	const ArbStats& arb_stats() const { return arb_stats_; }
	void reset_arb_stats();
	// 7. Receita por construção, lucro, distribuição de capital e PIB.
	void phase_accounting();
	// 8. Preços reagem a estoque, oferta, demanda e custo de produção.
	void phase_prices();
	// 9. Limite diário único por mercado (depois de todas as regras de preço).
	void phase_clamp();
	// 9b. Redistribuição fiscal nacional + dividendos/repatriação dos grupos.
	void phase_fiscal();
	// 9c. Câmbio dinâmico: a balança comercial do dia move as moedas float.
	void phase_fx();
	// 9d. C2b1: taxa básica por moeda e emissão (compra de títulos do governo
	// pelo BC controlado), com o déficit do dia medido no caixa do governo.
	void phase_monetary();
	// 9e. C3 (D-107): crédito de empresa — juro, amortização, juros vencidos e
	// calote do banco agregado (perda no credor). Roda depois da política
	// monetária (a taxa do dia já existe) e antes dos invariantes.
	void phase_credit();
	// D-126: reacao deterministica a crise das firmas, servicos e usinas.
	void phase_crisis();
	// PARTE E (D-116): despacho por mérito, preço da rede e racionamento.
	// Antes do trabalho/produção: define o fator de energia de cada cidade
	// (indústria/serviços/insatisfação). `phase_power_settle` roda depois da
	// contabilidade e liquida as contas (consumidor → gerador, combustível,
	// O&M, salários e lucro do dono), sempre com soma zero.
	void phase_power();
	void phase_power_settle();
	// B1 (`power_fuel` ON): liquidacao com o caixa PROPRIO de cada usina.
	// A conta de luz coletada por cidade/rede vira receita da usina geradora;
	// a usina paga combustivel/O&M/salario do proprio caixa (D-126 como
	// reserva). OFF usa o caminho legado byte-identico.
	void phase_power_settle_plant_cash();
	// 10. Invariantes: se o tick corrompeu o estado, reverte o retrato.
	void phase_invariants();

	// ------------------------------------------------------------------
	// Helpers compartilhados com a fachada (públicos).
	// ------------------------------------------------------------------
	City* find_city(const std::string& id);
	const City* find_city(const std::string& id) const;
	// R1a - caixa unico regional. Liga/desliga a flag em `ws_.regional_cash` e
	// aplica a todas as cidades (ao ligar, `private_cash` nasce da soma dos
	// dois caixas e os sub-saldos `firm_sub`/`service_sub` sao semeados; ao
	// desligar, volta a 0). Chamado no fim de initialize_world e pelo setter
	// de definicoes; idempotente.
	// `external_subceiling` (R1a medicao: 0=off, 1=all, 2=nonessential) e
	// propagado para as cidades; default `off` = quem limita e o sub-saldo
	// (o modo por fatia t160-t163 segue no codigo como experimento superado).
	void set_regional_cash(bool enabled, int external_subceiling = 0);
	// R1b - TESOURO NACIONAL + ORCAMENTO REGIONAL
	// (`rework.national_treasury`). So vale com `regional_cash` ligada; ligar
	// com regional_cash desligada registra `treasury_config_error` e mantem a
	// flag desligada (config invalida). `share`, `floor_fraction`,
	// `works_share`, `maintenance_share` sao os parametros declarados do
	// orcamento regional (rework.json). Ao ligar, o caixa publico regional
	// existente e levado ao Tesouro e o primeiro mes e aberto; ao desligar, os
	// contadores regionais sao zerados e o Tesouro fica intacto (o dinheiro
	// nunca foi da regiao).
	void set_national_treasury(bool enabled, double budget_share = 1.0,
		double floor_fraction = 0.5, double works_share = 0.35,
		double maintenance_share = 0.5);
	// R1c - EMPRESAS OPERAM 100% DO CAIXA PROPRIO (`rework.firms_own_cash`).
	// So vale com `regional_cash` ligada; ligar com regional_cash desligada
	// registra `firms_config_error` e mantem a flag desligada (config invalida).
	// Ligada, os aportes publicos automaticos a empresas/plantas morrem -
	// subsidio setorial, cobertura do prejuizo de planta estrategica e
	// cobertura do deficit tarifario do setor eletrico. Nao muda nenhum caixa
	// ao ligar/desligar: e so o gate dos fluxos.
	void set_firms_own_cash(bool enabled);
	// R2a (rework.banks): bloco de bancos. `capital`/`deposits` exigem
	// `enabled` e `regional_cash`; `deposits` exige `capital`. Configuração
	// inválida desliga a sub-flag e registra `banks_rework.config_error`.
	void set_banks_rework(const BanksRework& cfg);
	// Depois do load: revalida o bloco salvo (ou a configuração atual quando o
	// save é anterior ao v44) sem capitalizar retroativamente.
	void apply_banks_rework_after_load(bool has_saved_flag);
	// Fase do dia: sweep de depositos de funding (regioes + empresas). Sem a
	// sub-flag `deposits` nao escreve nada.
	void phase_bank_deposits();
	// Depois do load: a flag do save (quando presente) vence a configuracao,
	// com a mesma validacao de `set_firms_own_cash`.
	void apply_firms_own_cash_after_load(bool saved_flag, bool has_saved_flag);
	// Depois do load: a flag do save (ou a configuracao) manda; so vale com
	// `regional_cash` ligada. Saldos do save substituem os do mundo quando a
	// flag fica ligada; ao desligar, os contadores regionais sao zerados sem
	// tocar no Tesouro.
	void apply_national_treasury_after_load(bool saved_flag,
		bool has_saved_flag, const std::map<std::string, Money>& saved_balances,
		double collected_total, double spent_total);
	// `treasury::reconcile`: debita o Tesouro pelo gasto publico do intervalo
	// desde a ultima chamada (servicos + obras) e credita receitas publicas.
	// Chamado em fronteiras de fase (fiscal/monetaria/invariantes).
	void reconcile_regional_budget();
	// R1a (t163): liga o livro de medicao por cidade (`--r1-diag`). Com false
	// nada e escrito e o mundo e bit-identico ao de antes da sonda.
	void set_r1_diag(bool enabled);
	// R3.0: liga a sonda do setor externo (`--r3-diag`). Com false nenhuma
	// escrita acontece e o mundo e bit-identico ao de antes da sonda.
	void set_r3_diag(bool enabled);
	// R3c (§2.3): fracao minima do volume do bem na janela para o dia valer
	// como preco. Parametro de PUBLICACAO (0 desliga); default provisorio
	// WorldPrice::kMinVolumeShare, a calibrar pelo dono.
	void set_world_price_min_volume_share(double share);
	// R3 (rework.external): flags do bloco. No R3.0 so `probe` tem efeito; as
	// demais ficam reservadas (nenhuma regra as le ainda).
	void set_external_rework(const ExternalRework& flags);
	// ESCALA §17.13/B2: leitura de instrumentacao (sonda/status). Nao decide
	// nada; OFF devolve vazio/zero e o mundo continua byte-identico.
	bool port_budget_effective() const { return ws_.external_rework.port_budget; }
	// ESCALA §19.13 (b2b_v1): leitura dos contadores do dia. OFF devolve
	// vazio/zero; nao decide nada (status/sonda).
	bool b2b_effective() const {
		return ws_.external_rework.b2b_v1
			&& ws_.external_rework.national_layer
			&& ws_.external_rework.world_trade;
	}
	const std::vector<double>& b2b_demand_today() const { return ws_.b2b_demand_t; }
	const std::vector<double>& b2b_posted_today() const { return ws_.b2b_posted_t; }
	const std::vector<double>& b2b_matched_national_today() const {
		return ws_.b2b_matched_national_t;
	}
	const std::vector<double>& b2b_matched_world_today() const {
		return ws_.b2b_matched_world_t;
	}
	const std::vector<double>& b2b_matched_value_today() const {
		return ws_.b2b_matched_value;
	}
	const std::vector<double>& b2b_matched_value_national_today() const {
		return ws_.b2b_matched_value_national;
	}
	const std::vector<double>& b2b_matched_value_world_today() const {
		return ws_.b2b_matched_value_world;
	}
	const std::vector<double>& b2b_matched_fob_national_today() const {
		return ws_.b2b_matched_fob_national;
	}
	const std::vector<double>& b2b_matched_fob_world_today() const {
		return ws_.b2b_matched_fob_world;
	}
	const std::vector<double>& b2b_matched_freight_national_today() const {
		return ws_.b2b_matched_freight_national;
	}
	const std::vector<double>& b2b_matched_freight_world_today() const {
		return ws_.b2b_matched_freight_world;
	}
	const std::vector<double>& b2b_blocked_port_today() const {
		return ws_.b2b_blocked_port_t;
	}
	const std::vector<double>& b2b_blocked_cash_today() const {
		return ws_.b2b_blocked_cash_t;
	}
	const std::vector<double>& b2b_blocked_cash_value_today() const {
		return ws_.b2b_blocked_cash_value;
	}
	const std::vector<double>& b2b_blocked_fleet_today() const {
		return ws_.b2b_blocked_fleet_t;
	}
	const std::vector<double>& b2b_import_residual_today() const {
		return ws_.b2b_import_residual_t;
	}
	double port_food_reserve_today_t() const;
	const std::map<std::string, double>& port_blocked_by_nation() const {
		return port_blocked_by_nation_;
	}
	// R4a0 (rework.prices): guarda as flags do pilar de precos. Nenhuma regra
	// as consulta nesta sub-fase; e' so leitura/publicacao (sha-neutra).
	void set_prices_rework(const PricesRework& flags);
	// R5a: flags de `rework.people`. Defaults COMPILADOS OFF (PeopleRework{}).
	// A validacao de combinacao (N10) e' feita no loader e chega aqui apenas o
	// estado efetivo; o metodo so guarda (nenhuma regra nova no R5a alem de
	// `cohorts`).
	void set_people_rework(const PeopleRework& flags);
	// R6a (rework.basket_split): liga a reparticao corrigida da cesta. O
	// default continua false; a flag nao e' serializada (configuracao).
	void set_basket_split(bool on);
	// ESCALA §13.10/§13.11 (rework.basket_reanchor): re-ancora a cesta
	// NAO-SERVICO no dado ICP (t=food/HFCE, sigma=service/HFCE). Default
	// false; so' vale com `day0_realistic` ON (mundo novo). Configuracao de
	// fluxo: nao vai ao save. OFF mantem o caminho legado byte a byte.
	void set_basket_reanchor(bool on);
	// R6b (rework.services_demand): liga os servicos por demanda. A flag e'
	// configuracao (nao vai ao save); o estado novo (EMA + legado) so existe
	// com ela ON. `seed_services_demand` e' a transicao declarada (D3/D7): dia
	// 0 = estado corrente — EMA = demanda do dia, legado = service_jobs atual -
	// (Sigma business.jobs + Sigma aggregate.jobs). Nunca re-semeia cidade que
	// ja' tem marcador.
	void set_services_demand(bool on);
	void seed_services_demand();
	// ESCALA leva 4 (D-ESC-17): seed do dia 0 realista. A flag e' configuracao
	// de mundo novo (nao vai ao save); `seed_day0_realistic` so' roda uma vez,
	// chamado no fim de initialize_world. Nao re-semeia cidade/save que ja'
	// tem `day0_seeded` e e' no-op com a flag OFF.
	void set_day0_realistic(bool on);
	void seed_day0_realistic();
	// ESCALA §17 (rework.day0_goods): seed da industria de bens (16
	// categorias) por valor (`B_n`), icônicas + cauda agregada cidade x
	// categoria + fechadura transitiva dos insumos. Default OFF; so' vale com
	// `day0_realistic` ON, mundo novo e uma vez. Nao vai ao save como
	// configuracao; o estado resultante (predios/aggregate_count) sim.
	void set_day0_goods(bool on);
	void seed_goods_day0();
	void set_vehicle_pop_demand(bool on);
	// D-161 (rework.b2b_allocation): leva estrutural de alocacao do B2B.
	// Configuracao de fluxo; nao vai ao save/status. Invalida o cache diario
	// da regua operada usada pela reserva realizada.
	void set_b2b_allocation(bool on);
	// R8.6 (rework.vehicle_seed): semente dia-0 de veiculos + cadeia
	// companheira (docs/economy/vehicle_seed.md; D-158). Default OFF; so'
	// vale com day0_goods ON, mundo novo e uma vez. Nao vai ao save como
	// configuracao; o estado resultante (predios `private`) sim.
	void set_vehicle_seed(bool on);
	int seed_vehicle_day0();
	// R8.7 (rework.vehicle_inputs): semente dia-0 de tires + rubber (20+20
	// t/d, declarado) nos produtores reais; mesmo contrato de R8.6.
	void set_vehicle_inputs(bool on);
	int seed_vehicle_inputs_day0();
	// R8.7 (rework.vehicle_pop_demand): consumo pequeno de veiculos pelas
	// pops por quintil usando o caminho existente consume_goods_value.
	// Devolve as unidades totais consumidas (t) e grava o diag em scratch.
	double consume_pop_vehicles(City& city, std::size_t city_index,
		CityAccumScratch& scratch, const double* people_s,
		const double* needs_budget, double* spend_s);
	// H5 (D-ESC-24/28): re-ancora da comida pelo PRECO RELATIVO. Configuracao
	// de mundo novo (nao vai ao save); so' age com `day0_realistic` ON, antes
	// do seed. `factor` e' a definicao estatica (`rework.food_price_anchor.
	// factor`, default 1,0) e `k_min` o piso declarado. `apply` escala o
	// preco-base/mercados dos produtos de comida e guarda a resolucao de
	// solvencia da fazenda. `kNeedPerCapita` NAO muda (piso de subsistencia).
	void set_food_price_anchor(bool on, double factor, double k_min);
	void apply_food_price_anchor();
	// D-MEM-03: liga a cauda agregada cidade x setor. Configuracao de fluxo
	// (nao vai ao save). O caminho ON so' existe com `day0_realistic`; OFF e o
	// caminho por firma de hoje.
	void set_service_tail_aggregate(bool on);
	// D-MEM-04: compacta a cauda generica (owner_kind == tail) de
	// `service_businesses` em `service_aggregates`, preservando todas as somas.
	// Nao mexe em caixa/dinheiro; individuais (owner_kind != 0) ficam. Usado no
	// load de save antigo com a flag ON (uma vez) e nos testes de equivalencia.
	void compact_service_tail();
	// D-MEM-02: absorve um entrante generico no agregado cidade x setor
	// (cria o representante se ainda nao existe). `capital` e' o aporte da POP
	// e `capital_left` a equity total, como em ServiceBusiness.
	void service_absorb_aggregate(City& city, int sector, double capacity,
		double jobs, double capital, double capital_left);
	// D-MEM-04/09: fecha TODAS as firmas representadas por um agregado
	// (devolve o aporte da POP e conta as falencias pelo `count`).
	void service_close_aggregate(City& city, ServiceAggregate& aggregate);
	// R6c (rework.informality_endogenous): liga a informalidade endogena.
	// `seed_informality_endogenous` e a transicao declarada (D1/D7): dia 0 =
	// estado corrente (estoque = inf x desemprego, faixas do fluxo zeradas,
	// rampa = 12). Nunca re-semeia cidade com marcador. `advance_informality`
	// e' o passo MENSAL (rampa -> curva -> formalizacao) e
	// `sync_informality_after_labor` reconcilia o estoque com hires/separacoes
	// do dia na mesma proporcao do pool (conservacao de pessoas).
	void set_informality_endogenous(bool on);
	void seed_informality_endogenous();
	void seed_informality_endogenous_city(City& city);
	void advance_informality(City& city);
	void sync_informality_after_labor(City& city);
	// R6d (rework.underemployment): liga o subemprego D4. A flag e'
	// configuracao (nao vai ao save); a matriz 3x3 e' estado aditivo so' ON.
	// `refresh_underemployment` recomputa totais/taxas/renda a partir da
	// matriz (usado no load e nos testes); o passo diario vive em `labor_day`.
	void set_underemployment(bool on);
	void refresh_underemployment(Pop& pop) const;
	// Depois do load: a flag do save (ou a configuracao) manda; cidade que veio
	// sem `private_cash` e sincronizada a partir dos dois espelhos e os
	// sub-saldos sao normalizados.
	void apply_regional_cash_after_load(bool saved_flag, bool has_saved_flag);
	// Teto físico de capacidade agrícola (t/dia) de uma cidade para um produto.
	// Dado de GEOGRAFIA: não é serializado no save — chega do GeographyService
	// e viaja no bloco `definitions` do snapshot. Produto fora de
	// [0, ws_.products) ou cidade ausente é ignorado; valor é limitado a >= 0.
	void set_land_capacity(const std::string& city_id, int product, double value);

	// ------------------------------------------------------------------
	// PARTE E (D-116) — ENERGIA (sim/power.cpp). API de DECLARAÇÃO (antes do
	// dia 1 / depois do load) e de OBRA (fila §15). Nada aqui inventa número:
	// payload vazio = sem energia (ausência declarada).
	// ------------------------------------------------------------------
	void set_power_definitions(const PowerParams& params,
		const std::map<std::string, PowerNationDef>& nations,
		const std::map<std::string, PowerCityDef>& cities, bool only_missing);
	// Sobrescreve parâmetros de regra pelo nome do campo (laboratório).
	void set_power_params(const std::map<std::string, double>& values);
	// Leva P (etapa 1): combustivel da usina dentro do mercado + massa em
	// t/MWh + folha da usina no salario-dia do mundo. Default OFF; sem flag o
	// mundo, o save e o status ficam como antes.
	void set_power_fuel(bool enabled);
	// Usinas privadas (flag `rework.private_plants`, dependente de power_fuel).
	// ON: dono nominal/escrituração; OFF: limpa o livro e mantém o B1.
	void set_private_plants(bool enabled);
	// Catálogo de empresas de energia + mix estatal declarado. Merge por id:
	// um save ON que já tem caixa/contabilidade não é zerado pelo catálogo.
	// Devolve quantas empresas ficaram no livro.
	int set_energy_companies(const std::vector<EnergyCompany>& companies,
		const std::map<std::string, StateOwnershipDef>& ownership);
	void set_private_plants_config_error(const std::string& error);
	// T1 da energia por predio: flag de MEDICAO (default OFF) e mapa
	// produto -> MWh/t do dado `power_intensity_2026.json`. Nenhum dos dois e'
	// lido pelo tick; o status `by_building` e' o unico consumidor.
	void set_power_bybuilding(bool enabled);
	void set_power_intensity(const std::map<std::string, double>& values);
	// P1 (etapa 1): posta no mercado da cidade a tonelada de combustivel do
	// dia de cada usina ja' despachada (t/dia por cidade x produto) e o sinal
	// `desired`/`effective`. No-op com `power_fuel` OFF.
	void post_power_fuel_demand();
	// Teste/depuração: força o estado de conexão de uma cidade (não é atalho
	// de jogo: o caminho de jogo é a obra `build_power_line`).
	void set_power_city(const std::string& city_id, int connection,
		double line_mw, double access_pct);
	// Obra de usina/linha na fila §15 (paga pelo dono conforme avança). Devolve
	// false com `err` quando a fonte/cidade não existe ou o potencial acabou.
	// `instant` = hook de teste/depuração (mesmo `set_instant_construction`):
	// a usina entra em operação na hora, com o custo integral já debitado.
	bool build_power_plant(const std::string& city_id, const std::string& fuel,
		double mw, const std::string& group_id, std::string* err,
		bool instant = false);
	bool build_power_line(const std::string& city_id, double mw,
		const std::string& group_id, std::string* err);
	// E5 (D-117): declara as interconexões do ano-base (dado derivado) e a obra
	// de uma linha nova entre duas REDES NACIONAIS. A obra paga pelo caixa do
	// dono (grupo ou governo da maior cidade conectada de `nation_a`), consome
	// material no mercado dessa cidade e, ao concluir, soma capacidade ao par.
	void set_power_interconnects(const std::vector<InterconnectDef>& defs,
		bool only_missing);
	bool build_interconnect(const std::string& nation_a,
		const std::string& nation_b, double mw, const std::string& group_id,
		std::string* err);

	// ------------------------------------------------------------------
	// G — AGRICULTURA SAZONAL (sim/agriculture.cpp, D-096).
	// API de DECLARAÇÃO (antes do dia 1, como set_land_capacity): o dado é
	// reaplicado no load pelo `AgricultureService` / bloco `definitions`.
	// ------------------------------------------------------------------
	// Declara (ou substitui) o plano de safra de (cidade, produto): área
	// colhida em ha, rendimento t/ha e 1..kMaxCropSeasons janelas em dia do
	// ano com a fração do orçamento anual. Cidade/produto ausentes, área ou
	// rendimento <= 0 ou nenhuma janela válida = SEM plano (a produção diária
	// da fazenda continua; nada de safra vazia).
	void set_crop_plan(const std::string& city_id, int product, double area_ha,
		double yield_t_ha, const std::vector<CropSeasonPlan>& seasons);
	// Estoque inicial (t) de (cidade, produto) no dia 1: ASSIGNA (não soma),
	// para a chamada ser idempotente. Vem do `ending_stocks_t` observado ou da
	// regra de 60 dias de consumo do próprio dado (nunca de um número
	// inventado). Valor negativo é ignorado.
	void set_crop_initial_stock(const std::string& city_id, int product,
		double tons);
	// Perda pós-colheita do produto (% do que entra) e a fatia de armazenagem
	// declarada (% do total, ou < 0 = sem dado). Produto desconhecido é
	// ignorado; percentuais ficam em [0, 100].
	void set_crop_loss(int product, double loss_pct, double storage_share_pct);
	// Prazo de prateleira (dias) do bem: o estoque parado perde metade em
	// `days` dias. `days <= 0` = sem dado (não decai) mas o bem entra na lista
	// da cadeia.
	void set_shelf_life(int product, int days);
	// Fertilizante nitrogenado (kg N/ha) da cultura na cidade. Só tem efeito
	// quando o plano daquele (cidade, produto) já foi declarado.
	void set_fertilizer_n(const std::string& city_id, int product,
		double n_kg_ha);
	// Qualidade do armazém 0..1 (hook de infraestrutura). Sem chamada, a
	// qualidade é DERIVADA da infra B5 do estado (`city_storage_quality`).
	void set_storage_quality(const std::string& city_id, double quality);
	// Refaz o índice esparso (cidade × produto) dos planos ativos. Chamado
	// pelos setters e no fim do load; o tick só LÊ.
	void rebuild_crop_indexes();
	// Plano sazonal ativo para (índice de cidade, produto)? A produção diária
	// da fazenda é SUPRIMIDA nesse caso (sem contagem dupla).
	bool crop_planned_at(std::size_t city_index, int product) const;
	// D-096 — a fazenda sazonal TRABALHA hoje? `true` para todo par sem plano
	// (comportamento anterior) e, com plano, o bit de plantio/colheita do dia:
	// fora das duas janelas a equipe é liberada e o par não paga folha/opex.
	bool crop_working_at(std::size_t city_index, int product) const;
	// R5a (D-126, atrás de `people_rework.cohorts`): a fazenda primária com
	// ciclo de safra conhecido está na própria entressafra — fora de TODAS as
	// janelas de colheita do plano — e o plano promete safra (área × rendimento
	// positivos). Nesse período o relógio de execução da crise (`loss_days` ->
	// hibernação -> `mothball_grace_days` de manutenção impaga -> leilão) fica
	// PAUSADO: a carência cobre o ciclo até a próxima colheita. A dormência
	// sazonal em si continua (sem equipe, custo ocioso contabilizado); plantas
	// sem plano e o período de colheita seguem a regra de sempre.
	bool seasonal_offseason_grace(const Building& building) const;
	// D-099: valor (a `price`) da safra AINDA NÃO ENTREGUE do plano ativo de
	// (cidade, produto) — lavoura em pé + parcela da colheita em curso que
	// falta entregar. 0 para par sem plano. Ativo da fazenda na carência de
	// falência; não cria dinheiro (é avaliação, não venda).
	double crop_standing_value(const std::string& city_id,
		int product, double price) const;
	// D-099 (folha da safra): fator 0..1 aplicado à folha+opex de uma fazenda
	// primária com plano quando o custo diário cheio excede o que a safra
	// (estoque + lavoura em pé, na fatia da firma) paga em kLossDaysBeforeClose
	// dias. 1.0 para todo o resto. A folha devida é REDUZIDA (nada é criado).
	double crop_liquidity_factor(const City& city, const Building& building,
		double daily_cost) const;
	// Qualidade do armazém efetiva da cidade (explícita ou derivada da infra).
	static double city_storage_quality(const City& city);

	// ------------------------------------------------------------------
	// G2 — ARMAZENAGEM (sim/storage.cpp, D-100). API de DECLARAÇÃO (antes do
	// dia 1, como os set_* da geografia/agricultura): capacidade por cidade,
	// tipo e dono e o mapeamento produto→tipo do JSON da G2. O estado (estoque
	// guardado e capacidade instalada) é do save v25.
	// ------------------------------------------------------------------
	// ASSIGNA a capacidade (t) do armazém (cidade, tipo, dono). `scope`: 0 =
	// governo, 1 = privado. Tipo inválido/cidade ausente é ignorado; tipo de
	// estrutura (cofre/paiol) fica com capacidade 0 nesta parte.
	void set_storage_capacity(const std::string& city_id, int type, int scope,
		double tons);
	// D-101: ASSIGNA o estoque GUARDADO (t) de um produto no armazem
	// (cidade, tipo, dono) - a semente do dia 1 da reserva estrategica do
	// JSON (petroleo publico, graos publicos). So vale para tipo operacional
	// que aceita o produto do mapeamento; cofre/paiol nao guardam estoque.
	// Nada e criado nem destruido: o valor substitui o que existe naquele
	// produto e o chamador preserva o total (conservacao).
	void set_storage_stock(const std::string& city_id, int type, int scope,
		int product, double tons);
	// Override do tipo de um produto (carregador do JSON de mapeamento). Sem
	// chamada vale a tabela declarada por nome em storage.cpp.
	void set_storage_product_type(int product, int type);
	void rebuild_storage_indexes();
	// Fase diária: pulmão região→cidade, perdas, manutenção e liberação com
	// custo de acesso. Roda logo depois de `phase_agriculture`.
	void phase_storage();
	// A2: `full=false` é o caminho de todo tick (só o índice por cidade;
	// cidades/nações/tarifas só mudam no carregamento).
	void rebuild_indexes(bool full = true);
	double money_total() const;
	// QA t156: dump por bucket do dinheiro (so' com OGS_BANK_TRACE) para achar
	// qual caixa ganha/perde valor que nao veio de transferencia.
	void debug_money_buckets(const char* label) const;
	// C4 (D-110): M0 = money_total − depósitos à vista (M1 = money_total).
	double m0_total() const;
	// R2a (rework.banks): base BRUTA publicada (`T − Σ D_l`), claim monetário
	// do emissor (BC) e `broad = M1_legacy + Σ D_f`. Off = mesmos números da C4.
	double m0_gross() const;
	double monetary_claims() const;
	double broad_money() const;
	void init_pop_needs(Pop& pop) const;
	static double extraction_efficiency(const Deposit& deposit);
	double base_price(int product) const;
	// ------------------------------------------------------------------
	// R4a0 — CUSTO VARIAVEL UNITARIO (sim/prices_cost.cpp).
	// ------------------------------------------------------------------
	// `opex_factor`: multiplicador de profundidade da jazida (1.0 para quem
	// nao e' extracao com deposito rastreado). Extraido da lambda de
	// `labor.cpp` sem mudar semantica.
	double opex_factor(const City& owner_city, const Building& building) const;
	// `operating_of`: taxa de operacao da construcao (D-086/D-096/D-116).
	// `mothballed_stops = true` reproduz a lambda original (planta hibernada
	// opera 0). As copias inline da folha (`labor.cpp`) historicamente NAO
	// zeram a hibernada; elas chamam com `false` para manter o mundo bit a bit.
	double operating_of(const City& owner_city, const Building& building,
		bool mothballed_stops = true) const;
	// Custo variavel por tonelada do PRODUTO na cidade (agregado dos predios
	// do produto), na ordem de soma de `prices.cpp` (labor+input+power).
	UnitCostParts unit_cost_parts(const City& city, int product,
		PriceSource price_source,
		LaborCostSource labor_source = LaborCostSource::LegacyNominal) const;
	double unit_variable_cost(const City& city, int product,
		PriceSource price_source,
		LaborCostSource labor_source = LaborCostSource::LegacyNominal) const;
	// R4a (§2.1/D2): capacidade OPERADA dos predios do produto na cidade
	// (Σ capacity·output_scale·operating). Gatilho do ramo congelado D12.
	double unit_operated_capacity(const City& city, int product) const;
	// R4a (§2.1): alvo da regra de preco com piso = custo variavel. `parts`
	// e' a leitura OPERADA/OpenSnapshot do produto (o chamador ja' precisou
	// dela para o markup); `markup` e' o markup do dia, intocado. Devolve o
	// `var_unit`, a capacidade operada, os gatilhos D12/N1 e o `target`
	// (preco anterior sem markup no congelado; var·(1+markup) no normal,
	// ambos sujeitos ao teto da referencia de origem sem frete).
	PriceFloorTarget floor_price_target(const City& city, int product,
		const UnitCostParts& parts, double markup) const;
	// Folha+opex por unidade do produto (agregado por cidade x produto).
	double unit_labor_opex(const City& city, int product,
		LaborCostSource source) const;
	// Insumo por tonelada do produto (primeiro predio com receita; senao o
	// primeiro com insumo unico) — a mesma varredura de `prices.cpp`.
	double unit_input_cost(const City& city, int product,
		PriceSource source) const;
	// Versoes POR PREDIO usadas pela fase de producao (receita propria).
	double building_unit_labor_opex(const City& city, const Building& building,
		LaborCostSource source) const;
	double building_unit_input_cost(const City& city, const Building& building,
		int recipe_index, double out_yield, PriceSource source) const;
	double building_unit_byproduct_revenue(const City& city,
		const Building& building, int recipe_index, double out_yield,
		PriceSource source) const;
	// D-092: fração da necessidade que a demanda compra ao preço corrente
	// (elasticidade-preço por classe). 1.0 até o base; cai como
	// (preço/base)^-elasticidade acima dele, com piso declarado.
	static double price_demand_scale(double price, double base,
		double elasticity);
	int food_product(int slot) const;
	double food_calories(int product) const;
	// Multiplicador do opex pela profundidade da jazida (1.0 sem reserva).
	static double depth_opex_factor(const Deposit& deposit);
	// D-086 — produção relativa do ESTÁGIO de uma mina (0,05..1,0). 1,0 para
	// construção que não é mina (fazenda, indústria, produto sem jazida).
	// A curva é linear na reserva que o estágio ainda pode extrair:
	// `clamp(stage_remaining / stage_reserve, piso, 1)`.
	static double mine_stage_factor(const City& city, const Building& building);
	// true quando a construção é uma mina/poço de estágio: extração primária de
	// produto com jazida rastreada na cidade.
	static bool is_mine_building(const City& city, const Building& building);
	// Capacidade adicionada pelo próximo aprofundamento (t/dia).
	static double mine_deepen_capacity(const Building& building);
	// Custo (XGS) e prazo (dias) do aprofundamento que abriria
	// `building.stage + 1`. A profundidade e a qualidade da jazida entram no
	// custo; o estágio novo faz o custo crescer (mais fundo = mais caro).
	double mine_deepen_cost(const City& city, const Building& building) const;
	static int mine_deepen_days(const Building& building);
	// Abre o estágio `stage` numa mina: ele reivindica uma fatia da reserva
	// RESTANTE da jazida e começa cheio (produção 100% enquanto ela durar).
	static void set_mine_stage(City& city, Building& building, int stage);

	// F7 calibração: TFP efetiva da cidade (fator explícito ou derivado do
	// PIB PPP per capita real).
	double effective_productivity(const City& city) const;
	// F7: escolaridade das vagas por setor industrial (fallback da receita).
	static void education_mix_for_sector(const std::string& sector,
		double* mix);
	// F9: âncoras ILO interpoladas no log do índice de renda.
	void sector_anchor_values(double income, double* out) const;
	// F9: decompõe o emprego do dia em agro/indústria/serviços + informalidade.
	void update_sector_employment(City& city);
	// F7 calibração: recalcula os estratos de renda a partir da escolaridade.
	void refresh_strata(Pop& pop) const;
	// ------------------------------------------------------------------
	// B2 — ESTRATOS DE RENDA (sim/strata.cpp).
	// ------------------------------------------------------------------
	// Semeia os 5 quintis de uma cidade: população (20% cada), composição
	// educacional, dispersão salarial, participação no capital, posse de
	// moradia e patrimônio. `shares` (5) = quintis de renda observados (soma
	// ~1); `nullptr` = proxy lognormal do Gini declarado. Idempotente.
	void seed_strata(City& city, const double* shares);
	// Recalcula a população dos quintis a partir da população da cidade
	// (demografia muda o total; o mix de quintis é preservado).
	void rescale_strata_population(Pop& pop) const;
	// Reparte a renda do dia nos quintis (salário × composição educacional ×
	// dispersão, capital/aluguel pelos donos, transferência per capita). Soma
	// exatamente os totais da cidade (conservação por construção).
	void refresh_strata_income(City& city);
	// B7: calcula a renda de mercado dos quintis (com penalidade informal) e o
	// imposto total (só a parcela FORMAL do salário paga). Chamado no início da
	// fase de renda, antes de transferências/disponível/gasto em serviços.
	void refresh_strata_taxes(City& city);
	// Mobilidade mensal determinística entre quintis adjacentes (A6).
	void phase_strata();
	// Patrimônio mensal: poupança + imóvel (posse × preço §19) + participações.
	void update_strata_wealth(City& city);
	// Gini de renda dos quintis (0..1); 0 se não há estrato semeado.
	double strata_gini(const Pop& pop) const;
	// Taxa de poupança efetiva do estrato hoje (quintil × ciclo de vida).
	void refresh_saving_rates(City& city);
	// Cobrança/credito de dinheiro das famílias (fases posteriores à renda:
	// aluguel, importação, serviços) rateado pela poupança dos quintis — a
	// soma dos estratos acompanha `pop.savings` por construção.
	// B2: a porta quantiza UMA vez (o pedido e o campo sao `Money`); o debito
	// e' limitado ao caixa das familias e a funcao devolve o EFETIVO, que a
	// contraparte credita sem segunda conversao.
	Money charge_households(Pop& pop, Money want) const;
	void credit_households(Pop& pop, Money amount) const;
	// R3b: quanto `charge_households` consegue cobrar de fato — a MESMA base
	// que ele debita (soma dos quintis quando pronta; `pop.savings` quando
	// não). Usado pelo liquidador da comida com `freight_owner`: o frete agora
	// sai do bolso do comprador, então estimar pelo escalar e cobrar pelos
	// quintis criava dinheiro quando os dois divergiam. B1: a base e' soma
	// exata de ticks; o consumidor compara em unidades pela porta.
	double household_payable(const Pop& pop) const;

	// ------------------------------------------------------------------
	// B3 — REGIÃO (estados inteiros), bloco simplificado do interior.
	// ------------------------------------------------------------------
	// Semeia/reaplica a demografia do interior (5 coortes da estrutura
	// etária nacional). Idempotente; sem dado para a nação NÃO faz nada.
	void seed_region_demography(City& city);
	// Deriva os totais do interior a partir das coortes (region_pop = soma).
	// `project_from_cells=false` (R5a, só no load): as 5 faixas vêm exatas do
	// save e não são reescritas pela projeção das células (1 ulp).
	void apply_region_demography(City& city, bool project_from_cells = true,
		bool seed_if_missing = true);
	// Semeia os 5 quintis do interior: 20% de pessoas cada; `shares` (5) são
	// os quintis de renda observados (ou nullptr = 20% iguais — ausência
	// explícita). Idempotente.
	void seed_region_strata(City& city, const double* shares);
	// Recalcula o mix de emprego do interior a partir de `urban_share`
	// (fórmula declarada em sim_constants.h). Sem dado, mix neutro.
	void recompute_region_mix(City& city);
	// Semeia o bloco inteiro (demografia + estratos + mix) e reconcilia a
	// população exibida com o invariante urbano + interior.
	void seed_region(City& city);
	// Reconcilia `city.population` com o invariante B3:
	// urbano (simulation_population) + interior (region.region_pop).
	void reconcile_city_population(City& city);
	// Fase diária da região (cadência A6): consumo diário, emprego/salário/
	// renda semanais e estratos/poupança mensais. Implementada em region.cpp.
	void phase_region();

	// ------------------------------------------------------------------
	// B4 — MIGRAÇÃO (êxodo rural → polo urbano + cidade → cidade na mesma
	// nação). Fase MENSAL (cadência A6, mesma agenda da B3): cada cidade roda no
	// seu dia. Conserva pessoas (Σ urbano + Σ região invariante) e dinheiro
	// (poupança acompanha o migrante). Implementada em migration.cpp.
	// ------------------------------------------------------------------
	void phase_migration();
	// R5f: camada NACIONAL da trajetoria (D2). Roda todo dia para congelar a
	// ancora, mas so' aplica fluxo no inicio de cada janela mensal. Definida em
	// migration.cpp.
	void phase_migration_trajectory();

	// ------------------------------------------------------------------
	// B5 — INFRAESTRUTURA DA REGIÃO (estrada, energia, água). Multiplicadores
	// derivados da cobertura (0..kInfraMaxLevel), implementados em region.cpp.
	// Nenhum cria dinheiro: o custo de acesso é frete (vai ao transporte), a
	// produtividade só escala o salário já pago pelo caixa da firma e o êxodo
	// só escala o fluxo de PESSOAS (conservado).
	// ------------------------------------------------------------------
	// Nível total (0..kInfraTypeCount*kInfraMaxLevel) dos três tipos.
	static int infra_total_level(const Region& region);
	// Multiplicador de custo de acesso região↔polo (>= 1; cai com a estrada).
	// `penalty_max` é a penalidade máxima (estrada 0): o padrão é a constante de
	// balanceamento e o WorldState só a sobrescreve no A/B de laboratório.
	static double infra_access_multiplier(const Region& region,
		double penalty_max = kInfraAccessPenaltyMax);
	// Multiplicador de produtividade do trabalho primário (>= 1; 1 na base).
	static double infra_productivity_multiplier(const Region& region);
	// Multiplicador de êxodo (>= 1; 1 com infra máxima, > 1 com infra baixa).
	static double infra_exodus_multiplier(const Region& region);
	// Nível atual de um tipo de infra (0..kInfraMaxLevel); -1 se tipo inválido.
	static int infra_level(const Region& region, int type);
	// Sobe UM nível do tipo (saturado em kInfraMaxLevel). Devolve o novo nível.
	static int infra_level_up(Region& region, int type);

	// ------------------------------------------------------------------
	// B7 — INFORMALIDADE, SERVIÇOS INFORMAIS, MORTALIDADE E INSATISFAÇÃO
	// (sim/informality.cpp). O DADO é a taxa informal por nação e a cobertura
	// de saúde (definições no WorldState); o resto é MODELO declarado.
	// ------------------------------------------------------------------
	// Fração informal INICIAL da nação (dado ou âncora de renda ILO).
	double nation_informal_base(const City& city) const;
	// Cobertura de saúde de referência da nação (dado ou kHealthAccessDefault).
	double nation_health_access(const City& city) const;
	// R6b (rework.services_demand): participacao de SERVICOS no consumo da
	// nacao (0..1). Dado ICP 2021 `share_total` (definicao estatica no
	// WorldState) quando existe; sem dado, fallback declarado do grupo de renda
	// (mediana ICP) e, sem grupo, a mediana geral do ICP (INX/ausente). So' e'
	// lida no caminho ON (envelope D1 de `allocate_maslow`).
	double nation_service_share(const City& city) const;
	// ESCALA §13.10 (rework.basket_reanchor): share_food_hfce do ICP 2021
	// (definicao estatica `WorldState::food_consumption_shares`). Nacao sem
	// linha usa a mediana declarada do grupo de renda; sem grupo/mediana
	// devolve -1 (no_data), como `EconomySim::get_food_consumption_share`.
	double nation_food_share(const City& city) const;
	// Semeia a informalidade (urbano + interior) e a referência de saúde a
	// partir do dado nacional. Idempotente (guarda `informality_seeded`).
	void seed_informality(City& city);
	// Recalcula o agregado `informal_share` a partir dos quintis (peso por
	// pessoa). Preserva a soma/determinismo.
	void refresh_informal_aggregate(Pop& pop) const;
	void refresh_informal_aggregate(Region& region) const;
	// R6c: recalcula as DUAS leituras do estoque (R5d = stock/desemprego;
	// B7 = stock/forca por estrato). So' roda com a flag ON.
	void refresh_informality_endogenous_shares(Pop& pop) const;
	// R6c: distribui uma quantidade de pessoas pelos estratos na proporcao da
	// populacao (deterministico) e soma no estoque; usado pela rampa.
	void add_informal_stock_proportional(Pop& pop, double people);
	// Formalização mensal (cadência A6) do trabalho informal, urbano e interior.
	void formalize_informality(City& city);
	// Serviços informais agregados (sem firma): desvia uma fatia do gasto
	// doméstico em serviços para os trabalhadores informais (crédito nos
	// quintis). Devolve a receita desviada (o chamador reduz o pool formal).
	double compute_informal_services(City& city);
	void compute_region_informal_services(City& city);
	// Mortalidade mensal ligada a fome/saúde (urbano e interior). Preenche
	// `death_band` (mortes efetivas por faixa, já moduladas), atualiza os
	// contadores (deaths_expected/total, excess_deaths_*, famine_months) e
	// devolve as mortes base da tabela. O urbano usa `satisfaction_prev`; a
	// região usa a satisfação fresca do dia.
	double mortality_month(Pop& pop, const City& city, double* death_band) const;
	double region_mortality_month(Region& region, const City& city,
		double* death_band) const;
	// Insatisfação (medição 0..1) por quintil/cidade/região, calculada no fim
	// do dia (fase `phase_social`).
	void compute_dissatisfaction(City& city);
	// Fase social no fim do dia: insatisfação (medição pura, sem dinheiro/pessoas).
	void phase_social();

	// ------------------------------------------------------------------
	// B6 — PATRIMÔNIO IMOBILIÁRIO DA REGIÃO (sim/property.cpp). Terra
	// produtiva, moradia do interior e anel periurbano da cidade-polo.
	// Cadência MENSAL (A6). Valor de ativo NÃO é dinheiro: o único fluxo é o
	// aluguel do anel (débito e crédito dentro da região). D-095,
	// docs/economy/B6_region_property.md.
	// ------------------------------------------------------------------
	// Fase mensal: valoriza a terra (renda primária × infra B5 × commodities),
	// fecha preço/aluguel da moradia e do anel, cobra o aluguel do anel
	// (conservado), calcula a receita potencial do imposto e publica a
	// distribuição por quintil + patrimônio. Laço SERIAL determinístico.
	void phase_property();
	// Semeia os hectares e o Gini fundiário (dado + regra de rateio aplicada no
	// GDScript). Idempotente: só age quando `property_ready` é falso — um save
	// v23 carrega o estado gravado. Sem hectares > 0 não faz nada (ausência).
	void seed_region_property(City& city, double land_ha, double land_gini,
		bool gini_observed);
	// Valor de mercado dos ativos da região hoje (terra + moradia + anel).
	double region_property_value(const Region& region) const;
	// Vagas (pessoas/mês) do anel periurbano quando o polo está cheio: fração
	// declarada da população urbana. 0 sem dado de propriedade (B4 preservada
	// em save/cenário sem a B6).
	double ring_vacancy_people(const City& city) const;
	// Custo de moradia DIÁRIO por pessoa de quem vai para o anel (insumo do
	// diferencial de utilidade da B4). 0 sem dado.
	double ring_home_cost_per_day(const City& city) const;
	// Índice de commodities da região (preço ÷ base D0 dos primários da
	// cidade-polo, ponderado pela capacidade); 1.0 sem produtor primário.
	double region_commodity_index(const City& city) const;
	// Multiplicador de valor da terra pela infra B5 (>= 1; 1 sem cobertura).
	static double property_infra_multiplier(const Region& region);
	// Gini de uma distribuição por quintil (0..1); 0 sem massa.
	static double quintile_gini(const double* values, int count);
	// Crédito/débito no caixa da região repartidos pela renda/poupança dos
	// quintis (B3). Públicos para a B6 cobrar o aluguel do anel com a MESMA
	// regra de repartição do resto da região (o par soma zero: dinheiro
	// conservado). B1: a porta e' `Money` (ticks) — o rateio por maior-resto
	// garante que a soma das partes e' EXATAMENTE o valor debitado/creditado.
	void region_credit(Region& region, Money amount);
	void region_charge(Region& region, Money amount);

	// F7: fecha o dia do mercado de trabalho de uma cidade.
	double labor_day(City& city);
	// R5d: captura as demissões de uma planta que hiberna/fecha. Lê
	// `building.workers` do dia (phase_crisis roda depois de labor) e acumula
	// `pending_layoffs` por nível, consumido no próximo `labor_day`.
	void record_plant_layoffs(City& city, const Building& building);
	// F7 — custo diário da cesta completa de um nível de necessidade aos preços
	// que a cidade pratica, por substituto não-durável mais barato.
	double level_basket_cost(const City& city, int level_index) const;
	// F7 comida — custo efetivo da necessidade alimentar do dia: estoque local
	// na proporção da compra mais o resíduo ao CIF conhecido.
	void food_basket_cost(const City& city, double need,
		double& local_cost, double& import_cost, double& per_ge) const;
	// F3/F7: substituto preferido da categoria (sinal de desejo no mercado).
	bool category_top_market(City& city, const NeedsCategory& category,
		Market*& market, double& factor, double& durable_scale);
	// F3: registra o desejo da categoria sem comprar (sinal de escassez).
	void register_category_demand(City& city,
		const NeedsCategory& category, double want_ge);
	// R6a (rework.basket_split): reparticao corrigida da cesta alimentar —
	// alocacao proporcional por disponibilidade (A_i = S_i f_i), water-filling
	// deterministico com cap no estoque, elasticidade POR PRODUTO e orcamento
	// em ordem de custo/caloria crescente (desempate por slot). Publica
	// `desired`/`latent` como desejo fisico e `effective` como a quantidade
	// FINANCIADA (D-091/D-092). Nao cria nem destroi bem/dinheiro; produto
	// duplicado na lista e' tratado como conjunto (primeiro slot vence).
	void consume_food_basket_split(City& city, std::size_t city_index,
		double need_total, double& budget, double& consumed, double& spend,
		Money& spend_money, CityAccumScratch& scratch);
	// Mesma compra sem o acumulador `Money` (fixtures de teste que so'
	// conferem quantidade).
	void consume_food_basket_split(City& city, std::size_t city_index,
		double need_total, double& budget, double& consumed, double& spend,
		CityAccumScratch& scratch);
	// F3: consome uma categoria de necessidade e debita o orçamento do dia.
	// S16: grava as compras no scratch de redução por cidade (não no acumulador
	// global) para a fase de renda rodar paralela e determinística.
	double consume_category(City& city, const NeedsCategory& category,
		double want_ge, double& budget, double& spend,
		CityAccumScratch& scratch, std::size_t city_index,
		double elasticity);
	// ESCALA §17.4.1/G5: compra UM produto de bem final com um alvo de VALOR
	// (split COICOP do `B_n`) e um teto de orcamento tambem em valor. O
	// desejo (`want_value/preco`) vai a `desired`; a parcela financiada
	// (`min(want, budget)/preco`) a `effective`; a compra e' limitada por
	// estoque e orcamento. Devolve o valor pago (o mesmo que a firma recebe).
	// R8.7 iteracao 2: `sold_quantity` (opcional) recebe a MESMA quantidade
	// que o mercado soma em `sold` (antes da quantizacao do dinheiro), para o
	// varejo das pops ser descontado do bootstrap industrial sem ruido.
	double consume_goods_value(City& city, int product, double want_value,
		double budget_value, CityAccumScratch& scratch,
		std::size_t city_index, double* sold_quantity = nullptr);
	// F3: compra institucional do governo (paper/computer) no dia.
	void consume_government(City& city,
		CityAccumScratch& scratch, std::size_t city_index);
	// F7 calibração: classes de consumo a partir do Gini e da cesta básica.
	void refresh_income_classes(City& city) const;
	// F5: câmbio/tarifas consultados pela fase de serviços.
	const Currency* currency_for(const std::string& nation) const;
	double competitiveness(const std::string& nation) const;
	double fx_rate(const std::string& nation) const;
	const char* currency_code(const std::string& nation) const;
	// Refaz os índices code->moeda e nação->moeda depois de carregar a lista.
	void rebuild_currency_indexes();
	// Atualiza as taxas pela balança comercial do dia (moedas float).
	void tick_fx();
	double tariff_rate(const std::string& buyer_nation,
		const std::string& seller_nation, int product) const;
	// A2: mesma tarifa resolvida por índices de nação (caminho quente do
	// comércio) e o caminho textual original (fallback quando alguma linha não
	// é resolvível por índice).
	double tariff_rate_at_nation(int buyer_nation, int seller_nation,
		int product) const;
	double tariff_rate_text(const std::string& buyer_nation,
		const std::string& seller_nation, int product) const;
	// A2: tarifa no laço quente — índices quando a tabela está completa, senão
	// o caminho textual (mesmo resultado sempre).
	double tariff_rate_cities(const City& buyer_city, const City& seller_city,
		int product) const;
	int product_index(const std::string& product) const;
	const char* product_name(int product) const;
	// F8: serviços.
	int service_sector_index(const std::string& sector) const;
	void rebuild_service_indexes();
	// FIX da dieta (ESCALA §12.13): emprego formal de serviço da cidade =
	// Sigma business.jobs + Sigma aggregate.jobs. O agregado representa a
	// cauda migrada (D-MEM-01); seed, matching e status usam esta MESMA fonte,
	// senão o formal zera no dia 1 no caminho ON.
	double service_formal_jobs(std::size_t city_index) const;
	double city_food_reserve(const City& city) const;
	// R5b: custo per capita/dia da categoria (mesma escolha de substituto do
	// `level_basket_cost`, sem alterar a conta do caminho OFF).
	double category_basket_cost_per_capita(const City& city,
		const NeedsCategory& category) const;
	// R5b: cesta COMPLETA per capita/dia (comida do degrau 0 + níveis 0..2,
	// aluguel fora), usada pelo colchão de `cushion_months`.
	double full_basket_daily_pc(const City& city, double food_unit_cost) const;
	// R5b: alocador elástico dos 5 degraus (R5_plano.md §2.2). Escreve
	// `level_spend`/`maslow_spend` no MESMO ato e devolve `spend_s`.
	void allocate_maslow(City& city, std::size_t city_index,
		CityAccumScratch& scratch, const double* cumulative_cost,
		const double* need_s, const double* consumed_s,
		const double* people_s, double people_total,
		const double* food_spend_s, const double* needs_budget,
		double food_unit_cost, double* spend_s, double& needs_spent);
	// R5b: pool de serviços básicos do interior pela mesma forma elástica
	// (substitui a leitura de `kServiceSpendShare` quando maslow ON).
	// `basic_cost_pc` (opcional) devolve o custo per capita/dia da cesta
	// básica NÃO-alimentar — o chamador usa para decidir o degrau 2.
	double maslow_region_service_pool(const City& city,
		double* basic_cost_pc = nullptr) const;
	bool service_open(City& city, int sector, double capacity,
		double capital);
	// FB b1: cria o negocio ja' financiado (o caixa saiu no ato do funding;
	// aqui so' nasce o ativo, sem debitar de novo). `pop_capital` e' a parcela
	// da POP devolvida no fechamento, como em `service_open`.
	bool service_open_funded(City& city, int sector, double capacity,
		double capital, double pop_capital);
	void service_close(ServiceBusiness& business);
	void seed_services();
	// FB b1: liga o investimento endogeno de servicos (configuracao de fluxo).
	void set_investment_endogenous(bool on);
	// FB b1: observacao diaria da margem (fim do dia, serial por cidade).
	void service_investment_observe(City& city);
	// FB b1: conclusao diaria dos projetos prontos (serial por cidade).
	void service_investment_daily(City& city);
	// FB b1: fechamento mensal (depreciacao, saida, funding e novos projetos).
	void service_investment_monthly(City& city);
	// FB b1: tenta financiar um projeto da fila; devolve true se ficou em obra.
	bool service_investment_fund(City& city, ServiceCapexProject& project);
	// FB b2: liga o investimento endogeno INDUSTRIAL (sub-chave da mestra).
	void set_investment_industry(bool on);
	// FB b2: observacao diaria da margem por planta + ociosidade D-083.
	void industry_investment_observe(City& city);
	// FB b2: fechamento mensal (depreciacao, saida, orcamento e projetos).
	void industry_investment_monthly(City& city);
	// §2.1 (R6): accrual diario da manutencao + fator de eficiencia da
	// manutencao impaga. OFF (ambas as flags) nao executa.
	void phase_plant_maintenance();
	// FB b2: cria a expansao fisica ja' financiada (cash/savings/credit).
	void industry_start_project(City& city, int building_index,
		double capacity, double capital);

	// ------------------------------------------------------------------
	// S6b — helpers de load/setup movidos da fachada.
	// ------------------------------------------------------------------
	// Refaz a tabela `buyer|seller|product` -> taxa (set_tariff, save).
	void rebuild_tariff_lookup();
	// F7: preenche população, escolaridade, participação e salários iniciais.
	void apply_labor_profile(City& city);
	// B1: semeia as coortes etárias da cidade a partir da estrutura nacional
	// (age_structure_2026.json). Idempotente; sem dado para a nação não faz NADA
	// (a cidade fica no perfil paramétrico legado — ausência explícita).
	void seed_demography(City& city);
	// R5a: semeia as coortes 8×5 (urbano e interior) a partir da estrutura de
	// 8 faixas, com massa EXATA (Σ células == população do pool) e split
	// feminino do dado. Só roda com `rework.people.cohorts`; sem dado para a
	// nação o pool fica `cohorts_ready = false` (caminho legado).
	void seed_cohorts(City& city);
	void seed_region_cohorts(City& city);
	// R5a: migração v45→v46 — deriva as células das chaves antigas
	// (`age_band[5]` × `stratum_people[5]`), com as razões do dado de 8
	// faixas. Determinístico; resíduo na célula mais populosa da faixa.
	void seed_cohorts_from_legacy(City& city);
	void seed_region_cohorts_from_legacy(City& city);
	// R5e: semeia `edu_years` por celula a partir do Barro-Lee 2010 (D1).
	// So' roda com `people.education` + `education_seed = "barro_lee"` e
	// celulas prontas; nacao ausente = `education_source = "no_data"`, com a
	// sentinela -1 e o perfil parametrico legado (nada inventado).
	void seed_education(Pop& pop, const std::string& nation);
	void seed_region_education(Region& region, const std::string& nation);
	// Deriva `education[3]` (idade ativa) e `stratum_education_mix` das
	// celulas. Nao cria uma segunda classificacao: e' a MESMA matriz do R5d.
	void refresh_education(Pop& pop) const;
	bool education_on(const Pop& pop) const;
	bool education_on(const Region& region) const;
	// R5a: ressincroniza as projeções depois de mobilidade/migração (as
	// margens legadas de estrato mudam sem conhecer as 8 faixas).
	void sync_cohorts(Pop& pop) const;
	void sync_region_cohorts(Region& region) const;
	// R5a: fluxo mensal de 8 faixas (envelhecimento 1/largura, nascimentos
	// CBR e mortes CDR/legado repartidas nas 8 faixas). NÃO muda a regra
	// demográfica (TFR é R5c); só a estrutura que a recebe.
	void apply_cohorts_month(City& city);
	void apply_region_cohorts_month(City& city);
	// B1: deriva população total, idade ativa, aposentados, crianças, reserva
	// recrutável e os fatores de necessidade de saúde/educação das coortes.
	// Chama seed_demography; sem dado, retorna sem tocar em nada.
	// `project_from_cells=false` (R5a, só no load): as 5 faixas já vêm do save
	// EXATAS (a memória pode estar 1 ulp à frente da projeção das células após
	// `sync_people`/mobilidade); recalcula só os derivados a partir delas.
	// `seed_cohorts_if_missing=false` (R5d, só no load com o bloco de emprego):
	// NÃO cria células que a memória não tinha — o load devolve o estado
	// gravado, e a semeadura acontece no mesmo dia do caminho direto (cadência
	// mensal). Sem isso, um pool sem coortes no save ganhava células no load e
	// o motor de emprego (`cohorts_ready`) passava a rodar só no braço split.
	void apply_demography(City& city, bool project_from_cells = true,
		bool seed_cohorts_if_missing = true);
	// F9: semeia os grupos a partir dos ativos privados (idempotente).
	void seed_groups();
	// D4b: segunda passada da promocao (sem o guard de `groups_seeded`), para a
	// industria semeada DEPOIS do `seed_groups` do dia 0. So' promove predios
	// ainda `private`; sem eles e' no-op, entao repetir nao cria grupo novo.
	void promote_private_buildings_to_groups();
	// Id de receita -> índice no `recipe_lookup` (-1 se não existir).
	int recipe_index(const std::string& recipe_id) const;

	// ------------------------------------------------------------------
	// §15 — construção como projeto físico (sim/construction.cpp).
	// ------------------------------------------------------------------
	// Calcula materiais/prazo e empilha a obra. Chamado pela fachada (build,
	// grupo e expansão). `expand_existing` soma capacidade a um prédio existente
	// em vez de criar um novo.
	void add_construction_project(ConstructionProject& project);
	// Parcela de TERRA de um projeto (XGS): land_price da zona × área que a
	// obra ocupa. HOUSING: unidades × m²/unidade do padrão (ZONE_RES);
	// BUILDING urbano (receita/insumo declarado) e expansão: vagas ×
	// kUrbanFactoryM2PerWorker (ZONE_IND), limitada a
	// kConstructionLandShareMax do orçamento; fazenda/mina (solo rural,
	// sem zona) e URBAN_INFRA (a obra É a abertura do solo) = 0. Sem preço de
	// terra na cidade/zona devolve 0 (ausência explícita).
	double project_land_cost(const ConstructionProject& project) const;
	// Avança as obras do dia: materiais comprados do mercado, capacidade do
	// setor de construção, pagamento incremental do dono e conclusão.
	void tick_construction();
	// Índice de uma obra em andamento pelo id do prédio final (-1 se não há).
	int project_index(const std::string& building_id) const;
	// Marca a obra `strategic` (bootstrap industrial) pelo id do prédio final.
	void mark_project_strategic(const std::string& building_id);

	// ------------------------------------------------------------------
	// Geometria do mapa e frete (S5b).
	// ------------------------------------------------------------------
	// Capacidade/custo/tempo de cada modal (calibragem do porto).
	static const ModeSpec& spec(TransportMode mode);
	static const char* scope_name(MarketScope scope);
	/** Cria um trecho e calcula viagens, tempo e custo. */
	Leg make_leg(TransportMode mode, const std::string& from, const std::string& to,
		const MapPoint& from_point, const MapPoint& to_point, double load_tons) const;
	double distance_km(const MapPoint& a, const MapPoint& b) const;

	// ------------------------------------------------------------------
	// Porto (S5b): capacidade, fila e cobrança.
	// ------------------------------------------------------------------
	const Port* nearest_port(const std::string& nation,
		const std::string& landmass, const MapPoint& from) const;
	Port* find_port(const std::string& id);
	int city_index_near(const std::string& nation,
		const std::string& landmass, const MapPoint& from) const;
	void init_port_capacities();
	void reset_port_usage();
	// B8: `demurrage_out` e' `Money` (ticks). O porto acumula o MESMO valor
	// quantizado e o chamador paga exatamente ele (sem segunda conversao).
	double port_charge(Port& port, double tons, Money& demurrage_out);

	// ------------------------------------------------------------------
	// ESCALA §17.13/B2 (rework.external.port_budget): teto por cais.
	// ------------------------------------------------------------------
	bool port_budget_on() const;
	// Zera uso/fila/bloqueio UMA vez por dia (a comida ainda nao rodou).
	void ensure_port_budget_day();
	// Resto de um cais no dia. `subtract_reserve` e' o direito da comida:
	// camadas nacional/mundial enxergam `resto_p - r_p`.
	double port_remaining_tons(int port_index, bool subtract_reserve) const;
	// Limita o lote ao menor resto dos dois cais. Publica `port_blocked_t` na
	// nacao do cais que prendeu (ou do lado sem porto).
	double port_budget_limit(int seller_port, int buyer_port,
		const std::string& seller_nation, const std::string& buyer_nation,
		bool subtract_reserve, double tons);
	// Consome o cais depois da liquidacao (camadas que usam `settle_shipment`).
	void port_budget_consume(int port_index, double tons);
	// Guarda de laco derivada da frota: cada lote ocupa >= 1 veiculo.
	std::size_t fleet_iteration_guard() const;
	// Reserva de comida POR CAIS do dia (importacao + sobra exportavel da
	// cidade mapeada por pi(c), rateada pela capacidade do cais).
	void ensure_port_food_reserve();

	// ------------------------------------------------------------------
	// ESCALA §19.13 (rework.external.b2b_v1): canal de fluxo B2B.
	// ------------------------------------------------------------------
	bool b2b_on() const;
	// Fluxo diario comprador-grande -> produtor (cidade x produto, t/dia).
	// E' `city_input_demand` sem a parcela de bem final do varejo (o bloco G4
	// entra no `trade_goods` separado). Vazio com a flag OFF.
	std::vector<double> b2b_contract_demand() const;
	// Zera os contadores do dia uma vez (runtime; o dia e' a chave).
	void reset_b2b_counters_if_new_day();
	// Contrato de fluxo antes do spot. `cross_nation=false` = camada nacional;
	// `true` = mundial. Atualiza `in_transit` (sem dupla compra) e `shipments`.
	void trade_b2b_contracts(bool cross_nation, std::size_t shipment_cap,
		std::size_t& shipments,
		const std::vector<double>& city_demand,
		std::vector<double>& in_transit,
		const std::vector<int>& city_port,
		const std::vector<double>& city_to_port_dist);

	// ------------------------------------------------------------------
	// Frota nacional (F4 / S5b).
	// ------------------------------------------------------------------
	void init_fleets();
	// R8.1 (rework.fleet_entities): migra/atualiza os pools de frota com dono
	// a partir da frota nacional (sombra de titularidade; zero dinheiro).
	// Idempotente: duas chamadas com o mesmo estado produzem o mesmo vetor.
	void init_fleet_entities();
	// R8.1 (QA R8.1 bloqueio 1): os pools nascem em `initialize_world` ANTES
	// de `seed_industry`/D4b criar os grupos `sector == "transport"`. Esta
	// re-atribuicao determinista (mesma regra de `init_fleet_entities`:
	// transport privado primeiro, ordem por id) roda depois do D4b e preserva
	// veiculos/estoques/estado de cada pool.
	void reassign_fleet_entity_owners();
	void sync_fleet_entities();
	void sync_fleet_entities_for_nation(const std::string& nation);
	double nation_sim_population(const std::string& nation) const;
	double nation_income_index(const std::string& nation) const;
	bool nation_food_secure(const std::string& nation) const;
	TransportDemand route_demand(const City& seller,
		const City& buyer, int seller_port, int buyer_port, double tons) const;
	double fleet_capacity_scale(const std::string& nation,
		const TransportDemand& demand, bool& fuel_limited) const;
	void fleet_reserve(const std::string& nation,
		const TransportDemand& demand);
	double fleet_fuel_price(TransportMode mode) const;
	double leg_unit_freight(TransportMode mode,
		double distance_km_value) const;
	double leg_unit_freight_food(TransportMode mode,
		double distance_km_value) const;
	// Compra de frota: a fachada faz o parse de String e as validações de erro;
	// o núcleo compra no mercado interno da nação e credita a frota.
	double fleet_buy_core(const std::string& nation, int product_index,
		double amount, double budget_share, double& spent_out,
		double& unfilled_out);

	// F7: atualiza os salários por nível depois do lucro do dia (mercado
	// apertado/folgado, margem das firmas, âncora de renda do país, piso de
	// salário mínimo e rigidez). Chamado na fase de contabilidade.
	void update_wages(City& city, double building_margin);
	// F9: propriedade e grupos.
	int group_index(const std::string& id) const;
	Group* find_group(const std::string& id);
	const Group* find_group(const std::string& id) const;
	// Decompõe o dono de uma construção: kind 0 state, 1 national, 2 foreign,
	// 3 private (legado). Preenche grupo e nação de origem.
	int owner_kind(const std::string& owner, std::string* group_id,
		std::string* origin_nation) const;
	int fdi_mode(const std::string& nation, const std::string& sector) const;
	double sector_tax_holiday(const std::string& nation,
		const std::string& sector) const;
	double sector_subsidy(const std::string& nation,
		const std::string& sector) const;
	double nation_confidence(const std::string& nation) const;
	// Credita `amount` no capital das famílias da nação, ponderado pelo estrato
	// dono (topo), e devolve o total efetivamente creditado.
	double credit_nation_households(const std::string& nation, double amount);
	// Imposto corporativo + retenção: move o lucro do grupo da cidade para o
	// caixa dele (ou para o orçamento, se estatal). Chamado na contabilidade.
	void route_group_profit(int group_index, const std::string& host_nation,
		double profit, double revenue, City& city, double& firm_surplus);

	// Dinheiro antes do tick (para a fase de invariantes, ainda na fachada).
	double money_before() const { return money_before_; }
	// D-140 (QA a): contagem de CONSERVAÇÃO do engine em TICKS inteiros. Soma
	// exata das MESMAS folhas que `money_total()` (campos `Money` em ticks; o
	// único resto `double` é o fundo de obra da prefeitura, gravado a partir
	// de ticks e reconvertido pela porta explícita). É a base do invariante
	// diário com tolerância ZERO — não é número de display.
	std::int64_t money_total_ticks() const;
	// B4 (diagnostico, so leitura): `money_total` com a poupanca por ESTRATO
	// no lugar do escalar `pop.savings`. Durante o dia os salarios entram em
	// `pop.stratum_savings[]` e o escalar so' e' recomposto no fecho da renda;
	// medir a conservacao por fronteira de fase com o escalar mostra uma
	// oscilacao de dezenas de milhoes que NAO e' dinheiro criado. No fecho do
	// dia os dois valores coincidem (o escalar e' a soma dos estratos).
	double audit_money_total() const;
	// D-139 (diagnostico, so' leitura): a mesma soma do audit, mas em TICKS
	// inteiros + a fracao sub-tick das contas ainda `double`. A serie medida em
	// unidades `double` perde ~0,01 tick por amostra (ulp de 6,5e9), entao a
	// atribuicao por fase precisa dos ticks crus. `inflight` soma tambem as
	// contas de dinheiro "em voo" que ainda nao viraram poupanca (salario do
	// dia por nivel/quintil e a receita informal): sem elas o audit oscila
	// meio dia e nenhuma fase pode ser acusada.
	struct AuditTicks {
		std::int64_t ticks = 0;
		double extras = 0.0;
	};
	AuditTicks audit_money_ticks(bool inflight = false) const;
	// Preços de abertura (para a fase de clamp, ainda na fachada).
	const std::vector<std::vector<double>>& open_prices() const { return open_prices_; }

	// Invariantes rígidos do tick: devolve a lista de violações (vazia se o
	// estado está sadio). A fachada é quem loga (`push_error`).
	// D-140 (QA a): `money_before_ticks` é a contagem em ticks do prólogo; a
	// conservação de dinheiro e o `cash_residual` são comparados EXATAMENTE
	// (tolerância zero), com a criação/destruição legítima contada em ticks.
	std::vector<std::string> check_invariants(double money_before,
		std::int64_t money_before_ticks) const;
	// Aplica um retrato salvo, revertendo o tick corrompido.
	void restore_state(const Snapshot& in);

	// D-154 (diagnostico/teste): liquida um embarque isolado com os mesmos
	// parametros do caminho real (cobre o clamp do settle FirmOnly pre-pago).
	ArbShipmentResult settle_shipment_for_test(int product, int buyer_index,
			int seller_index, const ArbOffer& offer, double amount,
			int seller_port, int buyer_port, const ShipmentParams& params) {
		return settle_shipment(product, buyer_index, seller_index, offer,
			amount, seller_port, buyer_port, params);
	}

	// §17.16 (diagnostico/teste, somente leitura): demanda postada do dia e
	// demanda derivada da agricultura, ambas cidade x produto.
	std::vector<double> city_input_demand_for_diag() const {
		return city_input_demand();
	}
	std::vector<double> agriculture_input_demand_for_diag() const {
		return agriculture_input_demand();
	}

private:
	WorldState& ws_;
	double money_before_ = 0.0;
	// D-140 (QA a): o mesmo `money_before` em ticks (contagem de conservação).
	std::int64_t money_before_ticks_ = 0;
	// S16: número de threads configurado. 0 = automático (default,
	// min(núcleos-2, 8)); > 0 = esse número (1 = serial). O pool persistente é
	// criado sob demanda com o número efetivo de threads. Nunca usado fora do
	// tick (o writer já segura o mutex da fachada).
	int sim_threads_ = 0;
	std::unique_ptr<ThreadPool> pool_;
	// Número efetivo de threads (resolve o modo automático).
	int effective_threads() const;
	// Devolve o pool atual, recriando-o se o número de threads mudou.
	ThreadPool& pool();
	// Roda `process_city(city_index)` em paralelo agrupando as cidades por
	// nacao (ordem estavel de `fleet_order`, cidades em ordem crescente de
	// indice dentro da nacao). Fases que pagam/consultam banco precisam disso:
	// `deposit::withdraw_city`/`liquid_city` leem e escrevem o `Bank` da nacao
	// (estado compartilhado). Com todas as cidades de uma nacao no mesmo bloco,
	// a ordem relativa do loop serial e' preservada e bancos de nacoes
	// diferentes nao se tocam; o resultado continua bit-identico ao serial.
	template <typename Fn>
	void parallel_for_cities_by_nation(Fn&& process_city, int profile_phase) {
		if (ws_.cities.empty()) {
			return;
		}
		std::vector<const std::vector<int>*> groups;
		groups.reserve(ws_.fleet_order.size());
		std::size_t covered = 0;
		for (const std::string& nation : ws_.fleet_order) {
			const auto found = ws_.cities_by_nation.find(nation);
			if (found == ws_.cities_by_nation.end()
					|| found->second.empty()) {
				continue;
			}
			groups.push_back(&found->second);
			covered += found->second.size();
		}
		if (groups.empty() || covered != ws_.cities.size()) {
			pool().parallel_for(ws_.cities.size(),
				[&process_city](std::size_t begin, std::size_t end) {
					for (std::size_t city_index = begin;
							city_index < end; ++city_index) {
						process_city(city_index);
					}
				}, profile_phase);
			return;
		}
		pool().parallel_for(groups.size(),
			[&groups, &process_city](std::size_t begin, std::size_t end) {
				for (std::size_t group = begin; group < end; ++group) {
					for (const int city_index : *groups[group]) {
						process_city(
							static_cast<std::size_t>(city_index));
					}
				}
			}, profile_phase, 2);
	}
	// S16: simula o dia de serviços de uma cidade (passos 1-8, sem abrir/fechar
	// negócios); grava a saída de divisas da exportação em foreign_slots[sector]
	// (em `Money`, o MESMO valor creditado ao setor) e a poupança acima da
	// reserva de comida (calculada NO TOPO do dia) em
	// savings_surplus_out para a 2ª passada.
	void services_day(City& city, Money* foreign_slots,
		double& savings_surplus_out);
	// S16: abertura/fechamento de negócios em 2ª passada serial (ordem fixa
	// cidade -> setor), usando o savings_surplus do TOPO do dia (o serial lia a
	// reserva de comida antes de o passo 6 reduzir estoques — bit-idêntico).
	void services_open_close(City& city, double savings_surplus);
	// Preço de abertura por cidade/produto, capturado no prólogo e usado pela
	// fase de clamp (limite diário único). Reaproveitado entre dias.
	std::vector<std::vector<double>> open_prices_;

	// Retrato do estado para reverter o tick se um invariante rígido falhar.
	void snapshot_state(Snapshot& out) const;
	// Aplica obras de expansão de porto cujo prazo venceu neste dia.
	void tick_port_expansion();
	// Libera os veículos de um pedido que chegou.
	void fleet_release(const std::string& nation,
		const TransportDemand& demand);
	// Escolhe a receita de menor custo unitário corrente para um produto.
	int pick_recipe(const City& city, int output_product) const;
	// A7 — comércio de alimento paralelo determinístico. O laço de compradores
	// foi partido em duas metades: (a) CÁLCULO paralelo e só-leitura, que grava
	// um `FoodTradePlan` por comprador (anel de vizinhos + mercado externo +
	// ofertas já ordenadas por custo) e (b) LIQUIDAÇÃO serial na ordem de
	// sempre, que consome os planos e é a única que escreve em `ws_`. Os planos
	// são um superconjunto do que o dia consome (`sellable_ge` só diminui), então
	// o resultado é bit-idêntico ao serial com qualquer número de threads.
	struct FoodRingEntry {
		int seller = -1;
		int radius = 0;          // anel em que a entrada foi vista
		double distance_km = 0.0;  // calculada UMA vez, reusada no partial_sort
	};
	struct FoodOffer {
		int seller_index = -1;
		int product = 0;
		double factor = 0.0;
		double price = 0.0;          // preço na âncora XGS (mercado do vendedor)
		double origin_anchor = 0.0;  // preço × competitividade float do vendedor
		double unit_freight = 0.0;   // frete em âncora
		double unit_tariff = 0.0;    // tarifa em âncora
		double delivered = 0.0;      // entregue na moeda do comprador (exibição)
		double unit_cost_per_ge = 0.0;  // âncora por tonelada-equivalente de grão
	};
	struct FoodBuyer {
		int index = -1;
		City* city = nullptr;
		double gap = 0.0;  // toneladas-equivalentes de grão
	};
	struct FoodTradePlan {
		bool active = false;      // false: comprador sem vendedor alcançável
		bool exhaustive = false;  // mundo pequeno: todas as cidades vendedoras
		bool ring_complete = true;  // false só se o anel foi cortado pelo teto
		// Entradas do anel na ordem exata de varredura (topo do dia).
		std::vector<FoodRingEntry> ring;
		// Mercado externo na ordem de append (com repetidos) e ordenado/único.
		std::vector<int> ext;
		std::vector<int> ext_sorted;
		// Ofertas do universo `únicos(ring ∪ ext)` JÁ na ordem de custo do dia
		// (`stable_sort` por `unit_cost_per_ge` feito na fase paralela). Empate
		// preserva a ordem de entrada: índice de vendedor crescente e, dentro
		// dele, os slots da cesta — a ordem de candidato do `stable_sort` antigo.
		std::vector<FoodOffer> offers;
		// Scratch do plano: união ascendente do anel (índices quaisquer) com o
		// mercado externo, usada só na fase de cálculo.
		std::vector<int> universe;
	};
	// Planos por comprador do dia (índice = posição em `buyers`, que é
	// reordenado a cada dia), reaproveitados entre dias. NÃO entram no save.
	std::vector<FoodTradePlan> food_plans_;
	// Scratch serial da liquidação (reaproveitado entre compradores/dias).
	std::vector<FoodRingEntry> food_ring_live_;
	std::vector<int> food_candidates_;
	std::vector<int> food_candidates_union_;
	// A7c: ofertas do dia em ordem de percorrimento, por PONTEIRO — o caminho
	// normal aponta para `FoodTradePlan::offers` (já ordenado em paralelo, sem
	// copiar blocos); o caminho lento aponta para `food_offers_settle_`.
	std::vector<const FoodOffer*> food_offers_live_;
	std::vector<FoodOffer> food_offers_settle_;
	// A7c: marca O(1) de pertinência ao conjunto de candidatos do comprador do
	// dia: `food_candidate_stamp_[vendedor] == bi + 1`. Zerada uma vez por dia
	// (O(cidades)), nunca no laço de ofertas.
	std::vector<int> food_candidate_stamp_;
	// 6. Comércio de alimento (cesta de calorias) entre cidades.
	void trade_food();
	// 6b. Comércio dos demais bens (insumos industriais), pela mesma malha.
	void trade_goods();
	// 4c-bis (R3a): camada nacional. Oferta excedente de uma cidade atende
	// primeiro a demanda insatisfeita de outras cidades da MESMA nação, antes
	// da exportação ao fantasma. Liquidada pelos canais R1/R2; o frete interno
	// vai ao setor privado da região de origem (`firm_sub`). Sem a flag
	// `rework.external.national_layer` é no-op (mundo bit-idêntico).
	void trade_national();
	// 4c-ter (R3c): matching deterministico entre nacoes. Oferta exportavel de
	// uma cidade atende a demanda insatisfeita de uma cidade de OUTRA nacao,
	// com bonus de permanencia declarado. So roda com `world_trade`.
	void trade_world();
	// §17.12 leva A (candidatas 3/4): plano do dia do teto COMPARTILHADO de
	// embarques, derivado do estado (nunca de um 512/1024 novo):
	//   * comida: reserva = necessidade do dia (populacao x kNeedPerCapita,
	//     a conta do portao de comida) / lote medio do porto
	//     (`kPortBaseTons`) + folga pequena declarada (`kFoodPlanSlack`);
	//   * nacional x mundial: a sobra e' partida na proporcao da demanda que
	//     cada camada consegue atender (nacional = min(oferta, deficit) por
	//     nacao; mundial = deficit que a nacao nao cobre localmente).
	// Sem o combo (day0_goods + day0_realistic + basket_reanchor) o plano nao
	// e' usado e as camadas voltam ao teto unico de antes (OFF/OFF-combo
	// bit-identicos).
	void ensure_shipment_plan();
	std::size_t shipment_plan_food_reserve_ = 0;
	std::size_t shipment_plan_national_cap_ = 0;
	std::size_t shipment_plan_world_cap_ = 0;
	int shipment_plan_day_ = -1;
	// B2 (port_budget): estado do dia. `port_food_reserve_` e' indexado por
	// porto (t/dia reservados a comida); o bloqueio e' publicado por nacao.
	std::vector<double> port_food_reserve_;
	int port_food_reserve_day_ = -1;
	int port_budget_day_ = -1;
	std::map<std::string, double> port_blocked_by_nation_;
	// ESCALA §19.13 (b2b_v1): dia dos contadores do canal (runtime; os
	// contadores em si vivem no WorldState e entram no save/status com ON).
	int b2b_counter_day_ = -1;
	// Lev 1 (perf): mapa celula (cidade x produto) -> indices de grupo dono
	// dos consumidores do contrato. Cacheado por dia e invalidado por dia,
	// tamanho de `buildings` e numero de grupos (grupo so' nasce no seed/
	// lever, nunca dentro do contrato; o mapa nunca e' usado para iterar
	// grupos, entao save/determinismo seguem intactos).
	int b2b_actors_day_ = -1;
	std::size_t b2b_actors_buildings_ = 0;
	std::size_t b2b_actors_groups_ = 0;
	std::unordered_map<std::size_t, std::vector<int>> b2b_actors_;
	// O contrato roda UMA vez por camada por dia (a nacional pode ser chamada
	// mais de uma vez no mesmo dia por outros caminhos; o contrato nao pode
	// contar o mesmo fluxo duas vezes).
	bool b2b_national_done_ = false;
	bool b2b_world_done_ = false;
	// D-161 (rework.b2b_allocation): cache diario da regua operada usada pela
	// reserva realizada. Runtime puro; nao entra no save/status.
	mutable int b2b_alloc_operated_day_ = -1;
	mutable std::size_t b2b_alloc_operated_products_ = 0;
	mutable std::vector<double> b2b_alloc_operated_;
	// Contrato do dia por cidade x produto: o volume postado antes de qualquer
	// casamento e o que ja foi entregue. A camada mundial so' cobre o RESIDUO
	// do contrato (nunca um segundo fluxo inteiro). Runtime puro.
	std::vector<double> b2b_contract_room_day_;
	std::vector<double> b2b_contract_delivered_day_;
	// F1: valor pago por comprador (para o preco medio executado) e o preco
	// ofertado quando o caixa bloqueia antes de qualquer lote. `cash_blocked`
	// marca que o comprador viu um corte de caixa, para o shortfall unico do
	// dia so' contar quem realmente esbarrou no caixa (porto/frota seguem nos
	// contadores proprios).
	std::vector<double> b2b_contract_paid_day_;
	std::vector<double> b2b_contract_price_day_;
	std::vector<double> b2b_contract_cash_blocked_day_;
	// F1/a3: o cais e a frota tambem sao caps POR COMPRADOR. O contador
	// antigo somava a mesma tonelada recusada uma vez por vendedor (porto
	// 1,02 Mt > posted 0,60). O fecho por comprador roda no fim da camada.
	std::vector<double> b2b_contract_port_blocked_day_;
	std::vector<double> b2b_contract_fleet_blocked_day_;
	// F3 (t151): combustivel ja' adiantado pelo DONO da usina ao pool da
	// cidade no ato do B2B (tamanho = power_plants). No settle a usina deixa
	// de pagar essa parcela do custo local (reembolso) e o excedente volta
	// ao caixa da usina (varrido ao dono no mesmo fecho). Runtime puro;
	// zerado no inicio do dia em `post_power_fuel_demand`.
	std::vector<double> plant_fuel_prepaid_day_;
	// F2: casado/postado do dia anterior. O alvo do produtor B2B usa o casado
	// (`matched_national_world / posted`) com a histerese `inventory_recovery`
	// ja' existente, nunca o posted cru. Runtime puro: o save do dia ja' traz
	// os contadores correntes e o primeiro dia apos o load refaz o retrato.
	std::vector<double> b2b_prev_matched_t_;
	std::vector<double> b2b_prev_posted_t_;
	// R4b-0 (M1): necessidade diaria de insumo das construcoes locais — a
	// mesma conta que `trade_goods`/`trade_national`/`trade_world` faziam em
	// tres copias. Devolve cidade x produto (capacidade nominal x insumo).
	std::vector<double> city_input_demand() const;
	// §17.16: demanda diaria de `fertilizer` da agricultura (cidade x produto,
	// t/dia), derivada dos planos de safra. So' com `day0_goods` ON; OFF
	// devolve o vetor zerado.
	std::vector<double> agriculture_input_demand() const;
	// D16 (R4b-2 t3): demanda industrial OPERADA por cidade x produto — a
	// regua do R4a (D2): capacidade x output_scale x `operating_of` (piso de
	// 5% para industria). E' a necessidade de insumo que existe mesmo quando a
	// planta nao conseguiu comprar no dia (estoque 0) e, por isso, nao aparece
	// em `market.demand`/`effective`. Usada como reserva do vendedor.
	std::vector<double> city_operated_input_demand() const;
	// D-161 (rework.b2b_allocation): regua operada por cidade x produto
	// cacheada por dia (a mesma `city_operated_input_demand()`, sem as
	// parcelas de lavoura/usina). Runtime puro; o cache so' e' consultado com
	// a flag ON.
	const std::vector<double>& b2b_allocation_operated_input() const;
	// Reserva do vendedor com a flag ON: `min(city_demand, daily_ref)` com
	// `daily_ref = max(max(0, market.demand - city.exported) + operated_input,
	// market.sold_prev)` (D16, alfa = 1 dia, sem estado novo). Com a flag OFF
	// devolve a propria `city_demand` (cap nominal), sem tocar no cache.
	double b2b_allocation_sell_reserve(
		const std::vector<double>& city_demand, std::size_t city_index,
		int product) const;
	// R4b-1 (M1): escada de ofertas de `product` para o comprador, ordenada
	// pelo custo ENTREGUE de cada vendedor (ancora x competitividade + frete +
	// tarifa), com desempate completo (nacao vendedora, cidade vendedora).
	// Compartilhada por R3a (preco corrente, mesma nacao), R3c (preco
	// corrente, bonus de permanencia) e arbitragem (preco de ABERTURA, M9).
	void build_offer_ladder(int product, int buyer_index,
		const std::vector<double>& city_demand,
		const std::vector<int>& city_port,
		const std::vector<double>& city_to_port_dist,
		const std::vector<int>& seller_indices,
		const OfferLadderParams& params,
		std::vector<ArbOffer>& out) const;
	// R4b-1 (M1): liquidacao de um embarque, compartilhada pelas tres
	// camadas. `ShipmentParams` escolhe o caminho exato: R3a (firmas +
	// governo, frete historico), R3c (caixa privado + `settle_freight`) ou
	// arbitragem (idem R3c, quantidade reajustada ao pago). Retorna o valor
	// efetivamente debitado, para a soma dos dois lados fechar ao centavo.
	ArbShipmentResult settle_shipment(int product, int buyer_index,
		int seller_index, const ArbOffer& offer, double amount,
		int seller_port, int buyer_port,
		const ShipmentParams& params);
	// Contadores de leitura da arbitragem (runtime; nao entram no save).
	ArbStats arb_stats_;
	// 5c3 (R3d): liquidacao dos servicos exportados com comprador real.
	// Deterministico: ofertas por (cidade, setor) ordenadas por preco unitario
	// (empate por nacao e indice de cidade), compradores por indice de cidade;
	// comprador e vendedor nunca da mesma nacao (domestico = camada nacional).
	// O comprador paga pelo sub-saldo de servicos com saque de claim
	// (`service_external_pay`) e o vendedor recebe em `service_receive` - o
	// caminho R1a/R2b1, sem moeda criada. So roda com `services_grant`.
	void trade_services_external();
	// R3d: oferta externa de servicos do dia, por cidade x setor (scratch de
	// runtime, fora do save). `units`/`price` (XGS por unidade, ja com
	// competitividade e tarifa) sao gravados em `services_day` e consumidos por
	// `trade_services_external`.
	std::vector<double> service_offer_units_;
	std::vector<double> service_offer_price_;
	// R3d (§2.7): tetos da renda de subsistencia do dia, por cidade - o
	// orcamento (alocado em ordem de cidade), o realizado e o piso que ficou
	// pendente do Tesouro. Preenchidos no inicio/fim de `phase_income`.
	std::vector<double> grant_budget_city_;
	std::vector<double> grant_paid_city_;
	std::vector<double> grant_floor_pending_city_;
};

} // namespace ogs
