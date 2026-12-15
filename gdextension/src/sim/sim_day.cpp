#include "sim_day.h"

#include "bank_crisis.h"
#include "bop.h"
#include "profiling.h"
#include "stock.h"
#include "treasury.h"
#include "urban_land.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace ogs {

void tick_day(WorldState& ws, SimCore& core) {
	// S5b: retrato, dinheiro antes, avanço do dia, obras de porto, remoção de
	// falidos/esgotados, índices e preços de abertura.
	core.prologue();
	// R2c: sonda do dinheiro do mundo por fronteira de fase (env
	// `OGS_BANK_TRACE`). So leitura: nao muda estado nem regra.
	// Caca de conservacao: a base do residuo e' o audit no prologo
	// (`audit_open`), nao o `money_before` somado em double — assim a serie
	// nao carrega o ruido de re-soma da abertura.
	double audit_open = 0.0;
	bool audit_open_set = false;
	// D-139: abertura da atribuicao exata em ticks (`OGS_AUDIT_INFLIGHT`).
	double audit2_open = 0.0;
	bool audit2_open_set = false;
	const auto trace_money = [&](const char* name) {
		if (std::getenv("OGS_BANK_TRACE") == nullptr) {
			return;
		}
		// QA t155: alem do caixa, publica os contadores que explicam o
		// residual do dia (orcamento regional e credito pendente das
		// familias). `resid` = dinheiro - (abertura + emissao + bancario).
		double pending = 0.0;
		double budget = 0.0;
		// R6 t5: devido nao-reconciliado da fronteira (o que o Tesouro
		// pagaria/coletaria agora). `adjusted = money - due` e conservado
		// em gasto/receita/reconciliacao de contador.
		double debug_due = 0.0;
		for (std::size_t ci = 0; ci < ws.cities.size(); ++ci) {
			const City& city = ws.cities[ci];
			pending += port_to_double(city.capital_income_next)
				+ port_to_double(city.rent_income_next);
			budget += std::max(0.0, port_to_double(city.government_budget));
			const double works_now = ci < ws.city_gov.size()
				? std::max(0.0, port_to_double(ws.city_gov[ci].cash)) : 0.0;
			debug_due +=
				(city.regional_budget_open_services
					- std::max(0.0, port_to_double(city.government_budget)))
				+ (city.regional_budget_open_works - works_now);
		}
		// D-139 (leva 4): contadores do orcamento regional em TICKS inteiros.
		// Caca de conservacao: uma despesa do contador (contador nao e' dinheiro)
		// credita a contraparte no ato, entao o dinheiro criado e' exatamente a
		// QUEDA do contador; a receita publica e' a ALTA. O pagamento direto do
		// Tesouro pelo contador (retail) reduz o contador E a abertura.
		// Logo `audit + (servicos + obras) - abertura` e' INVARIANTE em toda
		// fase conservada (inclusive na reconciliacao, que move a abertura para
		// o contador): o intervalo com derivada != 0 nomeia o sitio que nao
		// fecha a troca.
		std::int64_t counter_services = 0;
		std::int64_t counter_works = 0;
		double open_units = 0.0;
		for (std::size_t ci = 0; ci < ws.cities.size(); ++ci) {
			counter_services += ws.cities[ci].government_budget.ticks;
			open_units += ws.cities[ci].regional_budget_open_services;
			if (ci < ws.city_gov.size()) {
				counter_works += ws.city_gov[ci].cash.ticks;
			}
		}
		const std::int64_t open_ticks = static_cast<std::int64_t>(
			std::llround(open_units * static_cast<double>(kMoneyScale)));
		const double treasury = ws.national_treasury
			? treasury::total_balance(ws) : 0.0;
		const double resid = core.money_total() - pending
			- (core.money_before() + ws.emission_today
				+ ws.bank_money_today);
		std::fprintf(stdout,
			"[bank-trace] day=%d tick=%s money=%.6f emission=%.6f"
			" bank_money=%.6f pending=%.6f budget=%.6f treasury=%.6f"
			" resid=%.6f due=%.6f adjusted=%.6f\n",
			ws.day, name, core.money_total(), ws.emission_today,
			ws.bank_money_today, pending, budget, treasury, resid,
			debug_due, core.money_total() - debug_due);
		// B4 (diagnostico, so leitura): residuo com a poupanca por estrato.
		// `audit` acompanha o dinheiro de verdade em qualquer fronteira de fase
		// (o escalar `pop.savings` fica defasado ate' o fecho da renda), entao
		// uma mudanca de `audit_resid` nomeia a fase que cria/destroi dinheiro.
		const double audit = core.audit_money_total();
		if (!audit_open_set) {
			audit_open = audit;
			audit_open_set = true;
		}
		const double audit_resid = audit - (audit_open
			+ ws.emission_today + ws.bank_money_today);
		std::fprintf(stdout,
			"[audit-trace] day=%d tick=%s audit=%.6f audit_resid=%.6f"
			" tick_resid=%.6f\n",
			ws.day, name, audit, audit_resid,
			audit_resid * 10000.0);
		// D-139 (leva 4): serie EXATA (int64) dos contadores publicos e do
		// audit. So' leitura; nenhum numero do dia muda.
		const SimCore::AuditTicks exact = core.audit_money_ticks(false);
		std::fprintf(stdout,
			"[counter-trace] day=%d tick=%s services=%lld works=%lld"
			" open=%lld audit_ticks=%lld\n",
			ws.day, name, static_cast<long long>(counter_services),
			static_cast<long long>(counter_works),
			static_cast<long long>(open_ticks),
			static_cast<long long>(exact.ticks));
		core.debug_money_buckets(name);
		// D-139: atribuicao EXATA por fase (ticks inteiros + fracao sub-tick
		// das contas `double`) com o dinheiro "em voo" somado.
		// `OGS_AUDIT_INFLIGHT` so' liga a leitura: nenhum estado, regra ou
		// numero do dia muda.
		if (std::getenv("OGS_AUDIT_INFLIGHT") != nullptr) {
			const SimCore::AuditTicks inflight = core.audit_money_ticks(true);
			const double open = static_cast<double>(inflight.ticks)
				+ inflight.extras * static_cast<double>(kMoneyScale);
			if (!audit2_open_set) {
				audit2_open = open;
				audit2_open_set = true;
			}
			const double resid = open - (audit2_open
				+ (ws.emission_today + ws.bank_money_today)
					* static_cast<double>(kMoneyScale));
			std::fprintf(stdout,
				"[audit2-trace] day=%d tick=%s ticks=%lld extras=%.9f"
				" resid=%.6f\n",
				ws.day, name,
				static_cast<long long>(inflight.ticks), inflight.extras,
				resid);
		}
	};
	trace_money("prologue");

	// 2a0. B2: mobilidade mensal entre quintis + patrimônio por estrato (A6).
	// Roda ANTES do `phase_reset`: a renda que orienta o fluxo é a do dia
	// anterior (o reset zera `stratum_net_income`; rodar depois deixava a
	// mobilidade morta — achado do verificador).
	{
		OGS_SIM_ZONE(kPhaseDemography);
		core.phase_strata();
	}
	trace_money("strata");

	// §19 (W1): preço da terra por ocupação/renda e decadência do sinal de
	// demanda de zona (fechamento mensal; não move dinheiro).
	{
		OGS_SIM_ZONE(kPhaseLandMonth);
		urban_land::phase_month(ws);
	}

	// 1. Chegada das cargas pedidas no dia anterior.
	core.phase_arrival();

	// 2. Zera os fluxos do dia.
	core.phase_reset();

	// 2a-R3b. Frete ao dono da frota: devolve a parcela do dia do estoque
	// legado de `transport_cash` ao setor privado das regioes de origem, pro
	// rata a atividade de frete acumulada (rateio do dia anterior). No-op sem
	// a flag `rework.external.freight_owner`/`freight`.
	core.phase_freight_return();

	// 2a-§2.1 (R6): manutencao da planta — accrual diario do custo (custo do
	// dia na contabilidade) e curva diaria da eficiencia da manutencao impaga.
	// OFF (ambas as flags) e' no-op: nenhum campo e' escrito.
	core.phase_plant_maintenance();

	// D-125: eficiência de produção do dia (transição sem produção,
	// combustível do trator/máquina e maturação). Antes da agricultura: a
	// safra e a produção do dia já saem com a eficiência atualizada.
	core.phase_efficiency();

	// 2b-§13. Crédito de safra (custeio): desembolso quando
	// `plant_delta == seasonal_credit_lead_days`, ANTES da agricultura para o
	// lote diário do plantio já ver o room carimbado (o estorno do não usado
	// roda no fim de `phase_trade`). Flag desligada = no-op bit a bit.
	core.phase_seasonal_credit();

	// 2b-G. Agricultura sazonal: plantio/fertilizante, colheita DENTRO da
	// janela (zero fora), perda de armazenagem e perecibilidade. Antes da
	// produção: a safra do dia já está no estoque quando a cidade compra.
	core.phase_agriculture();

	// 2b-G2. Armazenagem: a colheita com silo regional é desviada para o
	// pulmão e liberada aos poucos ao mercado da cidade-polo; perdas,
	// manutenção e custo de acesso. Antes da produção/comércio do dia.
	core.phase_storage();

	// 2b-E. PARTE E (D-116): energia — demanda, despacho por mérito, preço da
	// rede e racionamento. Antes do trabalho/produção: o fator de energia
	// limita o emprego industrial e a produção do dia.
	{
		OGS_SIM_ZONE(kPhasePower);
		core.phase_power();
	}
	trace_money("power_market");

	// 2a. B1: demografia (fluxo mensal por cidade, cadência A6). Roda antes do
	// trabalho: a fase de labor já lê as coortes atualizadas do mês.
	{
		OGS_SIM_ZONE(kPhaseDemography);
		core.phase_demography();
	}
	trace_money("demography");

	// 2b. F4: manutenção/compra mensal da frota e zera a fila do dia. Roda
	// antes do comércio para combustível/veículos comprados já valerem hoje.
	{
		OGS_SIM_ZONE(kPhaseFleetDay);
		core.phase_fleet();
	}
	trace_money("fleet");

	// 3. Mercado de trabalho e salários.
	core.phase_labor();
	trace_money("labor");

	// 4. Produção: cada construção declara insumo e produto.
	core.phase_production();
	trace_money("production");

	// 4c-bis. R3a: camada nacional — o excedente de uma cidade atende primeiro
	// a demanda insatisfeita de outra cidade da mesma nação, ANTES da
	// exportação ao fantasma (que segue para o resíduo externo). Sem a flag
	// `rework.external.national_layer`, é no-op (mundo bit-idêntico).
	core.phase_national();
	trace_money("national");

	// 4c-ter. R3c: camada mundial de matching entre paises, depois da camada
	// nacional e antes da exportacao ao fantasma. Sem `world_trade` e no-op.
	core.phase_world();
	trace_money("world");

	// 4c. Recursos brutos (minerais, soja, algodão e madeira).
	core.phase_raw();
	trace_money("raw");

	// 5. Renda das famílias, impostos, transferências e consumo alimentar.
	core.phase_income();
	trace_money("income");

	// 5b0. B3: economia da região (estados inteiros) — consumo diário,
	// emprego/salário semanais e estratos mensais (cadência A6). Roda depois
	// da comida urbana (a região compra o que sobra da prateleira da cidade) e
	// antes da moradia/serviços/comércio.
	{
		OGS_SIM_ZONE(kPhaseRegion);
		core.phase_region();
	}
	trace_money("region");

	// 5b. §19 W3: mercado de moradia (aluguel, construção, aperto).
	core.phase_housing();
	trace_money("housing");

	// 5c. B4: migração (êxodo rural + cidade → cidade na mesma nação). Roda
	// DEPOIS da moradia: lê a vaga (vacância) e o sinal de aperto do fechamento
	// do dia, antes de serviços/comércio.
	{
		OGS_SIM_ZONE(kPhaseMigration);
		core.phase_migration();
	}
	trace_money("migration");

	// 5c1. B6: patrimônio da região (cadência MENSAL) — valoriza a terra pela
	// renda primária × infra B5 × commodities, fecha moradia/anel, cobra o
	// aluguel do anel (conservado) e publica a distribuição por quintil. Roda
	// DEPOIS da migração (o anel do mês já recebeu o excedente) e antes dos
	// serviços/comércio.
	core.phase_property();
	trace_money("property");

	// F8: serviços.
	core.phase_services();
	trace_money("services");

	// R3d: serviços exportados com comprador REAL (caixa do setor de serviços de
	// outra nação). Antes da insatisfação e do comércio: a receita realizada
	// entra no caixa do vendedor no mesmo dia. Sem `services_grant` é no-op.
	core.phase_services_external();
	trace_money("services_ext");

	// 5c2. B7: insatisfação (medição 0..1 por quintil/cidade/região). Roda
	// depois dos serviços e da moradia (aluguel pago e comida já fechados); não
	// move dinheiro nem pessoas.
	{
		OGS_SIM_ZONE(kPhaseSocial);
		core.phase_social();
	}
	trace_money("social");

	// 6. Comércio de alimento e dos demais bens.
	core.phase_trade();
	trace_money("trade");

	// 7. Receita por construção, lucro, distribuição de capital e PIB.
	core.phase_accounting();
	trace_money("accounting");

	// 7b. PARTE E (D-116): liquidação da energia — consumidor paga ao
	// gerador, combustível sai do mercado, O&M/salários e lucro do dono.
	// Depois da contabilidade: as firmas já receberam a receita do dia.
	{
		OGS_SIM_ZONE(kPhasePowerSettle);
		core.phase_power_settle();
	}
	// QA t156: a liquidacao da energia roda entre `accounting` e `prices`; a
	// marca isola o intervalo quando o drift aparece la'.
	trace_money("power_settle");

	// 8. Preços reagem a estoque, oferta, demanda e custo de produção.
	core.phase_prices();
	trace_money("prices");

	// 9. Limite diário único por mercado, aplicado depois de todas as regras
	// de preço.
	core.phase_clamp();
	trace_money("clamp");

	// 9b-9b2. Redistribuição fiscal nacional + dividendos/repatriação dos
	// grupos.
	core.phase_fiscal();
	trace_money("fiscal");

	// 9c. Câmbio dinâmico: a balança comercial do dia move as moedas float.
	core.phase_fx();
	trace_money("fx");

	// 9d. C2b1: juro básico por moeda e emissão (só o BC controlado monetiza
	// o déficit medido do dia). Roda depois de todo o gasto/receita do dia, de
	// modo que o déficit e o caixa do governo do fecho sejam os medidos.
	// R1b: antes, o gasto público já debitado do Tesouro no dia.
	core.reconcile_regional_budget();
	trace_money("budget_reconcile");
	core.phase_monetary();
	trace_money("monetary");

	// 9e. C3 (D-107): crédito de empresa. Juro do dia, juros vencidos,
	// amortização pelo excedente ao capital de giro e — se o grupo ficar
	// insolvente além do prazo — o calote, com a perda no banco. Sem crédito
	// (default) a fase não toca no estado.
	core.phase_credit();
	trace_money("credit");

	// 9e-bis. R2a (rework.banks.deposits): sweep diario do excesso sobre o
	// colchao protegido (regioes + empresas). Sem a sub-flag nao escreve nada.
	core.phase_bank_deposits();
	trace_money("bank_deposits");

	// 9f. C5 (D-112): bolsa de valores. Lucro esperado e confiança (diários),
	// preço convergente no fechamento SEMANAL e dividendo no fechamento
	// MENSAL, pagos do caixa do emissor aos detentores (soma zero). A
	// valorização não move caixa. Roda antes dos invariantes para que a
	// reversão de um tick corrompido desfaça preço/confiança/dividendo.
	{
		OGS_SIM_ZONE(kPhaseStock);
		stock::phase(ws);
	}
	trace_money("stock");

	// 9g. C6 (D-114): crise bancária. Prêmio do seguro, indicadores e
	// confiança do depositante (com a confiança da bolsa acima), corrida com
	// redesconto do BC/papel-moeda/fuga para o banco público, aperto de
	// crédito e resolução do insolvente (bail-in → seguro → Tesouro →
	// incorporação). Roda depois da bolsa e antes dos invariantes: a
	// variação de depósitos da crise entra no dinheiro bancário do dia.
	{
		OGS_SIM_ZONE(kPhaseBankCrisis);
		bank_crisis::phase(ws, core.m0_total());
	}
	trace_money("bank_crisis");

	// 9h. D-126: sobrevivência em crise. Reação determinística (corte já no
	// accounting, demissão, crédito de giro, liquidação, hibernação e leilão)
	// depois do crédito bancário e antes dos invariantes. O dinheiro bancário
	// criado pelos empréstimos do dia entra em `bank_money_today`.
	{
		OGS_SIM_ZONE(kPhaseCrisis);
		core.phase_crisis();
	}
	trace_money("crisis");

	// 10. Invariantes: se o tick corrompeu o estado (dinheiro não conservado,
	// caixa/estoque negativo ou preço inválido — NaN/inf/≤0; sem banda), registra
	// e reverte. O log fica na fachada.
	// R1b: fecha o gasto/receita públicos do intervalo (crédito/crise) antes do
	// invariante de conservação.
	core.reconcile_regional_budget();
	trace_money("reconcile");
	core.phase_invariants();
	// R3e: fecha o BoP do dia depois dos invariantes (um dia revertido nao
	// entrou: `reset_day` nao rodou para ele e `close_day` pula). Com a flag
	// desligada e' no-op.
	bop::close_day(ws);
}

} // namespace ogs
