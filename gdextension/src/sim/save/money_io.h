#pragma once
// B5c — manifesto `money_paths.json` + o UNICO ponto de leitura/escrita de
// dinheiro no save (doc `docs/economy/money_int64.md` §5.2/§5.3).
//
// Por que existe: um FLOAT lido como inteiro TRUNCA e um INT lido como
// `double` divide por 1e4 (erro de 10.000x, nao de 1 tick). Espalhar
// `double(data.get(...))` e `long long(data.get(...))` pelos 3 blocos do save
// e' exatamente o buraco que C3 descreve. Aqui:
//
//   money_from_save(v, version, path, out)  -> UNICA leitura de folha monetaria
//   money_to_save(out, amount)               -> UNICA escrita de folha monetaria
//
// Regras (doc §5.2):
//   * version >= 48: a folha e' INT (ticks). FLOAT numa folha do manifesto e'
//     ERRO (`money_type_mismatch`) - nunca conversao silenciosa.
//   * version < 48 (v47 e anteriores): a folha e' FLOAT em UNIDADES e vira
//     `Money::from_units_double` (llround UMA vez, por conta). Depois do load
//     os ticks sao a verdade: nao existe caminho de roundtrip.
//   * version == 1047 (save de dev da leva): REMOVIDO na Etapa E com o bump
//     para 48; 1047 e' hoje uma versao futura e o release a recusa em
//     `from_value` (`version > kSaveVersion`).
//   * folha cujo caminho nao esta' no manifesto e' ERRO de programacao
//     (`money_path_unlisted`): o manifesto e' a fonte unica.
//   * check_nonneg por conta (C1): `cash`, `limit` e `obligation` nao podem
//     ficar negativas no load (`money_negative_account`, nomeando a conta).
//     `signed` (foreign_cash, nation_treasury) e `accumulator` (service_profit,
//     pop.transfers) PODEM — acumulador nunca passa por check_nonneg.
//
// Diagnostico: as recusas vao para `money_load_diagnostics()` (nao vao ao
// save). `from_value` zera no inicio e, se houver erro, marca `ws.active =
// false` — o mesmo sinal de recusa da versao futura (`save_state.cpp`).
//
// Sem godot-cpp: STL + `save_value.h`, como o resto de `opengs_sim`.

#include "../money.h"
#include "../save_value.h"

#include <string>
#include <vector>

namespace ogs::save {

// Papel da folha (doc §4.2.1/§5.3). `CashLimit` e' o `"cash|limit"` da tabela
// C4: caixa no OFF (entra em `money_total`), contador de dotacao no ON.
enum class MoneyRole {
	Cash,
	Signed,
	Limit,
	CashLimit,
	Obligation,
	Accumulator,
	Carry,
	Memo,
	Bool,
};

const char* money_role_name(MoneyRole role);
// Texto do manifesto (`"cash"`, `"cash|limit"`, `"bool"`) -> papel.
bool money_role_from_name(const std::string& name, MoneyRole& out);

// Uma folha monetaria do save. `path` usa o vocabulario do save:
// `groups[*].cash`, `banks.banks.*.cash`, `cities[*].bank_accounts[*].firm`.
struct MoneyPath {
	std::string path;
	MoneyRole role = MoneyRole::Memo;
	// C1: conta que pode negativar por desenho. Lista fechada do manifesto:
	// `world.foreign_cash`, `treasury.nations.*` (nation_treasury) e
	// `cities[*].service_profit` (acumulador da familia `service_*`).
	bool signed_account = false;
};

struct MoneyPaths {
	int scale = static_cast<int>(kMoneyScale);  // 10000 (doc §5.1)
	int version = 1;                            // money_paths_version
	std::vector<MoneyPath> paths;

	// Casamento exato (sem curinga).
	const MoneyPath* find(const std::string& pattern) const;
	// Casamento de um caminho CONCRETO do save contra os padroes do manifesto.
	const MoneyPath* match(const std::string& concrete) const;
};

// Padrao -> caminho concreto. `*` casa um SEGMENTO inteiro (`banks.banks.*.cash`
// casa `banks.banks.AAA/private.cash`) e `nome[*]` casa `nome[<indice>]`.
// Diferente do `path_matches` do contrato de blocos (que deixa `*` engolir
// `.` e `]`), aqui `cities[*].cash` NAO casa `cities[0].service_cash`.
bool money_path_matches(const std::string& pattern, const std::string& path);

// Tabela compilada — espelho de `data/definitions/economy/money_paths.json`
// v1. O JSON e' o artefato auditado; o teste `money_paths_complete` compara os
// dois e reprova qualquer divergencia (path, role ou `signed`).
const MoneyPaths& money_paths();

// Le um manifesto de um `Value` ja' parseado (`parse_json_file`). Serve ao
// teste de paridade do JSON e a qualquer consumidor externo.
bool money_paths_from_value(const Value& root, MoneyPaths& out, std::string& error);

// Diagnostico do load em curso (nao vai ao save).
struct MoneyLoadDiagnostics {
	int errors = 0;
	std::string code;   // `money_type_mismatch` | `money_negative_account` | ...
	std::string path;   // a folha recusada
	std::string detail; // valor/tipo, para o log
	// BORDA (v47 -> v48): quantas folhas FLOAT em unidades foram convertidas
	// para ticks neste load. A conversao e' unica (por conta); este contador
	// so' alimenta o log de diagnostico, nunca o save.
	int migrated = 0;
};
MoneyLoadDiagnostics& money_load_diagnostics();
void reset_money_load_diagnostics();

// Codigos de recusa (tambem impressos no `detail`).
extern const char* const kMoneyTypeMismatch;      // "money_type_mismatch"
extern const char* const kMoneyNegativeAccount;   // "money_negative_account"
extern const char* const kMoneyPathUnlisted;      // "money_path_unlisted"
extern const char* const kMoneyValueOutOfRange;   // "money_value_out_of_range"
// BORDA (v48): o save declara `money_scale`/`money_paths_version`; escala
// diferente de `kMoneyScale` (ou manifesto futuro) e' recusa nominal.
extern const char* const kMoneyScaleMismatch;     // "money_scale_mismatch"

// UNICA leitura de folha monetaria do save.
// `path` pode ser um caminho concreto (`groups[0].cash`) ou o padrao que o
// chamador ja' conhece (`groups[*].cash`); os dois casam o manifesto.
// Devolve `false` (e registra em `money_load_diagnostics()`) quando:
//   * a folha nao esta' no manifesto;
//   * v48+ traz FLOAT (ou tipo nao numerico) numa folha do manifesto;
//   * o valor nao e' finito / sai da faixa int64;
//   * a conta `cash`/`limit`/`obligation` fica negativa (< 0 tick).
// Em recusa, `out` e' deixado em zero — o chamador nunca segue com valor
// inventado.
bool money_from_save(const Value& v, int version, const std::string& path,
		Money& out);

// UNICA escrita de folha monetaria do save.
// v48+ (Etapa E/BORDA): INT cru em ticks, sem separador decimal (doc §5.2).
void money_to_save(Value& out, Money amount);

// Zera ticks negativos (a escrita nunca grava caixa negativo; o load recusa).
inline Money money_clamp_nonneg(Money amount) {
	return amount.ticks < 0 ? Money{} : amount;
}

} // namespace ogs::save
