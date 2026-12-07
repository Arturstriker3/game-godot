// H5 (D-ESC-24/25/27) — re-ancora da comida pelo PRECO RELATIVO.
//
// Matematica pura (sem godot-cpp) da resolucao do fator global `k` e da
// identidade `comida/HCE`. A necessidade fisica (`kNeedPerCapita`) NAO entra
// aqui: ela e' piso de subsistencia e fica intocada (D-ESC-23).
#pragma once

#include <string>
#include <vector>

namespace ogs::food_anchor {

// Fazenda primaria de comida: receita ao preco-base e custo variavel diario.
// `revenue` = producao efetiva x preco-base do produto; `cost` = folha + opex.
struct FarmRow {
	std::string nation;
	double revenue = 0.0;
	double cost = 0.0;
};

struct Resolution {
	// Fator efetivo aplicado ao preco da cesta (0 < k <= 1).
	double factor = 1.0;
	// Maior `custo/receita` observado nas fazendas (o piso de solvencia).
	double solvency = 0.0;
	// Nacao da fazenda que fixa o piso (declarada; vazia se nenhuma).
	std::string binding_nation;
	bool solvency_bound = false;
	// `true` quando a fazenda ja' quebra no preco-base (custo >= receita): o
	// fator fica em 1,0 (a ancora nao encarece comida) e o residuo e' declarado.
	bool solvency_above_one = false;
};

// `k = clamp(max(clamp(configured, k_min, 1), k_solvency), k_min, 1)`.
Resolution resolve(double configured, double k_min,
		const std::vector<FarmRow>& farms);

// Identidade do share com a quantidade fixa (necessidade):
// share = k*F / (O + k*F), com F+O = 1.
double share_after_anchor(double food_share, double other_share, double factor);

// Fator exato que leva F/O ao alvo `target` (diagnostico `k_n`, D-ESC-25).
double factor_for_share(double target, double food_share, double other_share);

}  // namespace ogs::food_anchor
