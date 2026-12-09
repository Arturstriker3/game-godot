#pragma once
// D-126 — SOBREVIVÊNCIA EM CRISE.
//
// Regras puras sobre WorldState/SimCore, sem godot-cpp. O contrato e os
// defaults declarados estão em docs/economy/D126_crisis.md e
// data/definitions/economy/crisis.json.
//
// A ordem da reação é FIXA (não é parâmetro):
//   1. cortar produção (regra existente de `loss_days`);
//   2. demitir com rescisão;
//   3. crédito de capital de giro (1 renegociação com multa);
//   4. liquidar estoque com desconto;
//   5. hibernar (mothball) e reabrir com custo;
//   6. falência -> leilão do prédio (sem comprador, remove).
//
// Toda ação é determinística: a ordem de visita é a ordem do save (buildings,
// groups e power_plants), sem `unordered_map`. Nenhum fluxo cria/destrói
// dinheiro fora das regras bancárias já existentes.
#include <cstddef>
#include <map>
#include <string>

#include "world_state.h"

namespace ogs {

class SimCore;

namespace crisis {

// Aplica um mapa chave->valor (do JSON ou do save) sobre os parâmetros, sem
// tocar em chaves ausentes. Valores inválidos são ignorados (nunca lança).
void apply_params(WorldState& ws, const std::map<std::string, double>& values);

// Mapa completo dos parâmetros (ordem estável) para o save/status.
std::map<std::string, double> params_map(const WorldState& ws);

// Fase do dia: reação determinística das construções, usinas e serviços.
// `bank_money_delta` recebe o dinheiro bancário criado/destruído pelos
// empréstimos/juros do dia (o invariante soma ao `emission_today`).
void phase(WorldState& ws, SimCore& core, double* bank_money_delta);

// ---------------------------------------------------------------------------
// Ações explícitas (API do jogador/teste). Todas devolvem false com `error`
// quando recusadas; nenhuma inventa números.
// ---------------------------------------------------------------------------
// D-131/R5: limite do crédito de INVESTIMENTO da cidade (0,5 × ativos −
// dívida). É o mesmo teto que a D-126 já usa na escada; o giro de crise
// (`credit_working_days`) é outra coisa e não passa por aqui.
double city_credit_limit(const WorldState& ws, std::size_t city_index);
bool borrow_city(WorldState& ws, const std::string& city_id, double amount,
	double* out_granted, std::string* error);
bool layoff(WorldState& ws, SimCore& core, const std::string& city_id,
	const std::string& building_id, double share, std::string* error);
bool borrow_working_capital(WorldState& ws, SimCore& core,
	const std::string& city_id, double amount, std::string* error);
// Dono nominal da usina: caixa disponivel para pagar o combustivel (F3) e o
// debito correspondente. Mesmo ponto unico da escada D-126 — empresa privada
// = caixa da empresa, campea estatal = Tesouro/cidade, grupo F9 = grupo,
// sem dono = orcamento da cidade. Nenhuma dessas funcoes cria dinheiro.
double plant_owner_cash(WorldState& ws, const City& city,
	const PowerPlant& plant);
double debit_plant_owner(WorldState& ws, City& city, PowerPlant& plant,
	double amount);
// B1/b2 (power_fuel ON): capital de giro D-126 do PROPRIO caixa da usina.
// Usa os mesmos helpers/teto da escada da crise (grupo dono ou cidade);
// o valor concedido e' transferido para `plant.cash` e o M1 criado volta em
// `bank_money_delta` para o invariante do dia. Nenhum numero novo.
bool borrow_plant_working_capital(WorldState& ws, SimCore& core,
	PowerPlant& plant, double amount, double* out_granted,
	double* bank_money_delta);
bool liquidate_stock(WorldState& ws, SimCore& core, const std::string& city_id,
	const std::string& building_id, double share, std::string* error);
bool mothball(WorldState& ws, SimCore& core, const std::string& city_id,
	const std::string& building_id, std::string* error);
// §17.14/§17.16 (C-REOPEN): custo de reabrir o predio. Com `day0_goods` OFF
// mantem o legado `capacidade x reopen_cost_per_capacity` (byte-identico).
// ON usa o porte REALIZADO/NECESSARIO em t/dia — o MAIOR entre a producao
// recente (capacidade operada x ultima utilizacao x eficiencia) e a demanda a
// servir (`demand`, capada pela capacidade operada) — nunca a capacidade
// nominal. Sem demanda e sem operacao recente o custo e' zero: nao ha porte a
// reabrir (o chamador so' reabre com shortage/sinal downstream).
double reopen_cost(const WorldState& ws, const Building& building,
	double demand);
bool reopen(WorldState& ws, SimCore& core, const std::string& city_id,
	const std::string& building_id, std::string* error);
// Leilão imediato (teste/validação). Se não houver comprador, o prédio é
// marcado `bankrupt` e a remoção segue a regra existente do início do tick.
// `bank_money_delta` (opcional) recebe a destruição/criação de dinheiro
// bancário do leilão (os credores do vendedor são pagos com os depósitos do
// banco): o chamador que roda fora do `crisis::phase` precisa somá-lo em
// `bank_money_today`. Mesmo contrato dos outros callers de `auction_building`.
bool auction(WorldState& ws, SimCore& core, const std::string& city_id,
	const std::string& building_id, std::string* error,
	double* bank_money_delta = nullptr);

// §2.2 (R6): credita o DONO nominal da planta (Estado -> orcamento, privado ->
// caixa das firmas, grupo -> caixa do grupo; dono desconhecido -> firmas da
// cidade, conservacao antes de semantica). E' o primitivo da D-126 exposto
// sem mudar a regra; usado pela sucata da demolicao.
void credit_building_owner(WorldState& ws, City& city, Building& building,
	double amount);

} // namespace crisis
} // namespace ogs
