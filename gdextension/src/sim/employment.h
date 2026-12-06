#pragma once
// R5d - emprego PERSISTENTE por celula (pendulo com memoria).
//
// Contrato (R5_plano.md §2.4, A4/P11):
//   * a forca de trabalho e o emprego da celula sao escalares; o NIVEL vem de
//     `stratum_education_mix` (P11), a mesma matriz que o R5e vai re-semear;
//   * o emprego NAO e' recalculado do zero todo dia: entra por contratacao
//     (taxa mensal de match) e sai por demissao (taxa mensal de separacao),
//     limitado a forca da celula;
//   * hibernacao/fechamento de planta injeta demissoes EXTRA por nivel
//     (`pending_layoffs`), rateadas nas celulas por `employed x mix`;
//   * `hires_ema`/`layoffs_ema`/`u_rate_ema` guardam a historia (EMA de 30 d).
//
// A forca por nivel chega PRONTA do modelo educacional (`labor_force_by_level`,
// estudantes ja' descontados) e e' rateada entre as celulas por
// `people x mix x participation` - a mesma alocacao declarada do plano. Isso
// evita inventar uma segunda forca de trabalho: `Sigma celulas == pool`.
//
// Tudo aqui e' C++ puro e deterministico (ordem fixa faixa -> estrato), sem
// godot_cpp. Testado em `tests/test_employment.cpp`.

#include "sim_constants.h"
#include "sim_types.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace ogs::employment {

// Taxas DECLARADAS do modelo (R5_plano.md §4.1; o `rework.json` pode
// sobrescrever). A calibração do R5d (R5.md §R5d) escolheu match = 0,75 e
// sep = 0,02: o equilibrio FORMAL s* = sep / (match + sep) = 0,02 / 0,77 =
// 2,597% e' mais baixo que a banda ILOSTAT de proposito - a METRICA publicada
// desconta a informalidade vigente (`unemployment_ilo_rate` abaixo) e a
// simulacao de 90 d com o desconto fecha o global em 7,07% (banda ILOSTAT
// p25-p75 = 3,27%-8,22%, alvo pop-weighted 5,20%). 0,90 chegaria a 6,42%,
// mas e' quase o teto 1,0; 0,75 e' o valor SANO escolhido. Sao taxa MENSAL
// aplicada linearmente em 30 dias (declarado).
constexpr double kMatchRateMonth = 0.75;
constexpr double kSeparationRateMonth = 0.02;
constexpr double kDaysPerMonth = 30.0;
// EMA de 30 dias (1/30 por dia) - a memoria do desemprego.
constexpr double kEmaAlpha = 1.0 / kDaysPerMonth;
constexpr double kEmploymentEps = 1e-12;

struct Rates {
	double match_day = kMatchRateMonth / kDaysPerMonth;
	double separation_day = kSeparationRateMonth / kDaysPerMonth;
};

inline Rates rates_from_month(double match_month, double separation_month) {
	Rates rates;
	rates.match_day = std::clamp(match_month, 0.0, 1.0) / kDaysPerMonth;
	rates.separation_day = std::clamp(separation_month, 0.0, 1.0)
		/ kDaysPerMonth;
	return rates;
}

// ESCALA §15.4 C2 - friccao de matching POR NACAO derivada do alvo ILO.
//
// O mundo day0_realistic nao usa mais o match global unico (0,75). Com o
// desenho C1-A (§15.4: a metrica ILO e' a taxa de desemprego, sem o fator
// `1 - informal`), o alvo ILOSTAT E' o proprio equilibrio formal:
//     s*_n = u_alvo_n        (o "ou u_alvo_n se C1-A entrar" do §15.4-C2)
// Mantendo a separacao global (sep = 0,02), a friccao que entrega esse
// equilibrio e'
//     match_n = sep x (1 - s*_n) / s*_n.
// Alvo no teto (>= 0,999) satura: o match cai ao piso positivo e o formal
// converge para o maximo, sem match negativo nem divisao por zero. Nacao sem
// alvo continua no default global; o `day0_config_note` ja' declara `no_data`.
constexpr double kC2EquilibriumCap = 0.999;
constexpr double kC2MatchFloor = 1e-9;

inline double c2_equilibrium_formal(double target) {
	if (!std::isfinite(target)) {
		return kC2EquilibriumCap;
	}
	return std::clamp(target, 0.0, kC2EquilibriumCap);
}

inline double c2_match_rate_month(double equilibrium, double separation_month) {
	if (!(equilibrium > kEmploymentEps)) {
		return 1.0;
	}
	return std::clamp(separation_month * (1.0 - equilibrium) / equilibrium,
		kC2MatchFloor, 1.0);
}

inline double equilibrium_formal_rate(double match_month,
		double separation_month) {
	const double match = std::max(0.0, match_month);
	const double separation = std::max(0.0, separation_month);
	return (match + separation) > kEmploymentEps
		? separation / (match + separation) : 0.0;
}

// ESCALA §15.7.4 - C-MATCH-TIME: contrato de FLUXO de vagas.
//
// O `step` abaixo le a vaga como ESTOQUE TOTAL de posicoes (subtrai o
// emprego para achar a vaga aberta) e contrata
//     hires = match_day x min(U, estoque).
// No caminho `services_demand` o `V_posted` e' um FLUXO (vagas NOVAS/dia).
// A vaga em estoque-equivalente e' `v / match_day`, porque
//     match_day x min(U, v / match_day) = min(match_day x U, v).
// Nenhuma constante nova: a propria taxa de matching converte a base de tempo.
// `match_day <= 0` nao contrata (fluxo equivalente 0).
inline double flow_vacancy_equivalent(double flow, double match_day) {
	if (!(match_day > kEmploymentEps)) {
		return 0.0;
	}
	return std::max(0.0, flow) / match_day;
}

// ESCALA §15.7.4 - C-KNIFE: PISO do fluxo que sustenta `u* = s*`.
// v0 = separacao_dia x (1 - s*) x L: a reposicao diaria do emprego de
// equilibrio, o mesmo `v0` semeado pelo C3 (`E0 x separacao_dia`). Abaixo
// dele o fluxo de vagas morde e o desemprego implicito e'
//     u* = 1 - v / (separacao_dia x L),
// publicado como `constrained` pelo `labor.cpp` em vez de derivar calado.
inline double flow_floor(double equilibrium, double separation_day,
		double labor_force) {
	return std::max(0.0, separation_day)
		* std::clamp(1.0 - equilibrium, 0.0, 1.0)
		* std::max(0.0, labor_force);
}

inline double flow_equilibrium(double flow, double separation_day,
		double labor_force) {
	const double denominator = std::max(0.0, separation_day)
		* std::max(0.0, labor_force);
	if (denominator <= kEmploymentEps) {
		return 0.0;
	}
	return std::clamp(1.0 - std::max(0.0, flow) / denominator, 0.0, 1.0);
}

// R5d (decisao do dono, "descontar informalidade"): taxa de desemprego NA
// METRICA ILO. O tick NAO le este valor: e' medicao derivada do estado que o
// dia ja' publica (nada de feedback para precos/renda/producao).
//
// Dos trabalhadores SEM vaga FORMAL (`unemployed`), a fracao absorvida pelo
// setor informal e' o `informal_share` VIGENTE da cidade - estado B7 ja'
// saveado, semeado do dado ILOSTAT EMP_NIFL_RT (ou da ancora de renda ILO) e
// reduzido pela formalizacao mensal de `informality.cpp`. Nao ha' constante
// nova: o nivel de informalidade vigente E' o desconto. A identidade ILO:
//     u_ilo = u_formal * (1 - informal_share) / forca_de_trabalho
// Informalidade 0 (sem dado de nacao ou setor ja' formalizado) devolve a taxa
// formal EXATA; informalidade 1 absorve todos os sem vaga formal (u_ilo = 0).
inline double unemployment_ilo_rate(double unemployed, double labor_force,
		double informal_share) {
	if (labor_force <= kEmploymentEps) {
		return 0.0;
	}
	const double u = std::clamp(unemployed, 0.0, labor_force);
	const double absorbed = std::clamp(informal_share, 0.0, 1.0);
	return u * (1.0 - absorbed) / labor_force;
}

// ESCALA §15.4 C1-A - TAXA ILO PUBLICADA.
//
// No mundo day0_realistic a informalidade e' um estoque de EMPREGO separado
// (EMP_NIFL e' share do emprego, nao absorcao dos desempregados). A metrica
// ILO e' a taxa de desemprego da forca, SEM o fator (1 - informal): o alvo
// ILOSTAT ja' e' a taxa do desemprego e o seed publica `u_formal = u_alvo`.
// OFF mantem a formula R5d (`u_formal x (1 - informal)`) bit a bit.
inline double published_ilo_rate(double unemployed, double labor_force,
		double informal_share, bool day0_realistic) {
	if (day0_realistic) {
		if (labor_force <= kEmploymentEps) {
			return 0.0;
		}
		return std::clamp(unemployed, 0.0, labor_force) / labor_force;
	}
	return unemployment_ilo_rate(unemployed, labor_force, informal_share);
}

// Resultado do passo: agregados do pool (mesmo contrato de Pop) + o fluxo do
// dia publicado para auditoria.
struct StepResult {
	double labor_force = 0.0;
	double employed = 0.0;
	double unemployed = 0.0;
	double hires = 0.0;
	double layoffs = 0.0;
	double labor_force_by_level[kEducationLevels] = {};
	double employed_by_level[kEducationLevels] = {};
	double unemployed_by_level[kEducationLevels] = {};
};

// Mix de educacao da celula = a linha do estrato na matriz existente
// (`Pop::stratum_education_mix[5][3]`, normalizada em strata.cpp).
inline void cell_mix(const double matrix[kIncomeStrata][kEducationLevels],
		int stratum, double out[kEducationLevels]) {
	for (int level = 0; level < kEducationLevels; ++level) {
		out[level] = std::max(0.0, matrix[stratum][level]);
	}
	double total = 0.0;
	for (int level = 0; level < kEducationLevels; ++level) {
		total += out[level];
	}
	if (total <= kEmploymentEps) {
		for (int level = 0; level < kEducationLevels; ++level) {
			out[level] = 1.0 / double(kEducationLevels);
		}
		return;
	}
	for (int level = 0; level < kEducationLevels; ++level) {
		out[level] /= total;
	}
}

// Reparte um emprego escalar nos niveis pela matriz do estrato, sem estourar a
// forca de cada nivel. O residuo (participacao diferente por nivel) vai aos
// niveis com folga, proporcional a folga - alocacao declarada, nao inventada.
inline void split_employment(double employed,
		const double force[kEducationLevels],
		const double mix[kEducationLevels],
		double out[kEducationLevels]) {
	double assigned = 0.0;
	double slack[kEducationLevels] = {};
	double slack_total = 0.0;
	for (int level = 0; level < kEducationLevels; ++level) {
		out[level] = std::min(std::max(0.0, employed) * mix[level],
			std::max(0.0, force[level]));
		assigned += out[level];
		slack[level] = std::max(0.0, force[level] - out[level]);
		slack_total += slack[level];
	}
	double residual = std::max(0.0, employed) - assigned;
	if (residual > kEmploymentEps && slack_total > kEmploymentEps) {
		for (int level = 0; level < kEducationLevels; ++level) {
			out[level] += residual * slack[level] / slack_total;
		}
	}
}

// Forca de cada celula por nivel: `people x mix x participation`, escalada
// para a forca AGREGADA do nivel (estudantes ja' descontados).
//
// A escala NAO tem teto 1,0 (correcao R5d): a matriz FIXA de estrato
// (`kStrataEducation`) e a distribuicao PARAMETRICA de `pop.education` nao
// sao a mesma coisa. Quando a forca bruta fica ABAIXO do alvo, o teto antigo
// deixava a diferenca de fora das celulas e ela reaparecia como "desemprego"
// na agregacao por nivel (`labor_force_by_level - employed_by_level`) - a taxa
// publicada ficava inflada e a EMA das celulas (a memoria real) nao batia com
// ela. A alocacao e' proporcional a forca bruta, com teto na POPULACAO da
// celula (por nivel e no total) e redistribuicao determinista do deficit, de
// modo que `Sigma celulas == pool` sempre. O teto so' morde em combinacao
// patologica de mix/participacao; no mundo medido (R5.md §R5d) nao morde.
inline void cell_forces(const std::vector<CohortCell>& cells,
		const double matrix[kIncomeStrata][kEducationLevels],
		const double participation[kEducationLevels],
		const double target_force[kEducationLevels],
		double force_level[kCohortCells][kEducationLevels],
		double force_cell[kCohortCells]) {
	for (int index = 0; index < kCohortCells; ++index) {
		force_cell[index] = 0.0;
		for (int level = 0; level < kEducationLevels; ++level) {
			force_level[index][level] = 0.0;
		}
	}
	if (static_cast<int>(cells.size()) != kCohortCells) {
		return;
	}
	double raw_total[kEducationLevels] = {};
	for (int band = 0; band < kCohortBands; ++band) {
		for (int stratum = 0; stratum < kCohortStrata; ++stratum) {
			const int index = band * kCohortStrata + stratum;
			double mix[kEducationLevels];
			cell_mix(matrix, stratum, mix);
			for (int level = 0; level < kEducationLevels; ++level) {
				const double raw = std::max(0.0,
					cells[static_cast<std::size_t>(index)].people)
					* mix[level]
					* std::clamp(participation[level], 0.0, 1.0);
				force_level[index][level] = raw;
				raw_total[level] += raw;
			}
		}
	}
	double scale[kEducationLevels] = {};
	for (int level = 0; level < kEducationLevels; ++level) {
		scale[level] = raw_total[level] > kEmploymentEps
			? std::max(0.0, target_force[level]) / raw_total[level] : 0.0;
	}
	// Por nivel: escala, teto na populacao da celula e redistribuicao do
	// deficit (determinista, ordem fixa). O loop interno so' percorre os
	// passes quando o teto morde; no caso normal (deficit 0) e' O(celulas).
	for (int level = 0; level < kEducationLevels; ++level) {
		if (scale[level] <= 0.0) {
			for (int index = 0; index < kCohortCells; ++index) {
				force_level[index][level] = 0.0;
			}
			continue;
		}
		double allocated = 0.0;
		for (int index = 0; index < kCohortCells; ++index) {
			const double cap = std::max(0.0,
				cells[static_cast<std::size_t>(index)].people);
			force_level[index][level] = std::min(
				force_level[index][level] * scale[level], cap);
			allocated += force_level[index][level];
		}
		double deficit = std::max(0.0, target_force[level]) - allocated;
		for (int pass = 0;
				pass < kCohortCells && deficit > kEmploymentEps; ++pass) {
			double slack_total = 0.0;
			for (int index = 0; index < kCohortCells; ++index) {
				const double cap = std::max(0.0,
					cells[static_cast<std::size_t>(index)].people);
				slack_total += std::max(0.0,
					cap - force_level[index][level]);
			}
			if (slack_total <= kEmploymentEps) {
				break;
			}
			double moved = 0.0;
			for (int index = 0; index < kCohortCells; ++index) {
				const double cap = std::max(0.0,
					cells[static_cast<std::size_t>(index)].people);
				const double slack = std::max(0.0,
					cap - force_level[index][level]);
				if (slack <= 0.0) {
					continue;
				}
				const double add = std::min(slack,
					deficit * slack / slack_total);
				force_level[index][level] += add;
				moved += add;
			}
			if (moved <= kEmploymentEps) {
				break;
			}
			deficit = std::max(0.0, deficit - moved);
		}
	}
	// Teto total da celula: a soma dos niveis nunca passa das pessoas.
	for (int index = 0; index < kCohortCells; ++index) {
		double total = 0.0;
		for (int level = 0; level < kEducationLevels; ++level) {
			total += force_level[index][level];
		}
		const double cap = std::max(0.0,
			cells[static_cast<std::size_t>(index)].people);
		if (total > cap && total > kEmploymentEps) {
			const double factor = cap / total;
			total = 0.0;
			for (int level = 0; level < kEducationLevels; ++level) {
				force_level[index][level] *= factor;
				total += force_level[index][level];
			}
		}
		force_cell[index] = total;
	}
}

// Semeia o emprego das celulas a partir da alocacao LEGADA do dia (primeiro
// dia com a flag ON, ou mundo carregado sem celulas de emprego). Nada de
// recalculo diario: depois daqui o pendulo carrega a memoria do save.
inline StepResult seed(std::vector<CohortCell>& cells,
		const double matrix[kIncomeStrata][kEducationLevels],
		const double participation[kEducationLevels],
		const double target_force[kEducationLevels],
		const double legacy_employed[kEducationLevels]) {
	StepResult result;
	if (static_cast<int>(cells.size()) != kCohortCells) {
		return result;
	}
	double force_level[kCohortCells][kEducationLevels];
	double force_cell[kCohortCells];
	cell_forces(cells, matrix, participation, target_force, force_level,
		force_cell);
	for (int index = 0; index < kCohortCells; ++index) {
		CohortCell& cell = cells[static_cast<std::size_t>(index)];
		cell.employed = 0.0;
		cell.hires_ema = 0.0f;
		cell.layoffs_ema = 0.0f;
		cell.unemployed = force_cell[index];
	}
	// Por nivel: rateia o emprego legado pela forca da celula no nivel. Se a
	// celula nao tem forca (mix degenerado), cai no peso de pessoas x mix.
	for (int level = 0; level < kEducationLevels; ++level) {
		double denom = 0.0;
		for (int index = 0; index < kCohortCells; ++index) {
			denom += force_level[index][level];
		}
		if (denom <= kEmploymentEps) {
			for (int index = 0; index < kCohortCells; ++index) {
				double mix[kEducationLevels];
				cell_mix(matrix, index % kCohortStrata, mix);
				denom += std::max(0.0,
					cells[static_cast<std::size_t>(index)].people) * mix[level];
			}
			if (denom <= kEmploymentEps) {
				continue;
			}
			const double level_employed = std::min(std::max(0.0,
				legacy_employed[level]),
				std::max(0.0, target_force[level]));
			for (int index = 0; index < kCohortCells; ++index) {
				double mix[kEducationLevels];
				cell_mix(matrix, index % kCohortStrata, mix);
				cells[static_cast<std::size_t>(index)].employed +=
					level_employed * std::max(0.0,
						cells[static_cast<std::size_t>(index)].people)
					* mix[level] / denom;
			}
			continue;
		}
		const double level_employed = std::min(std::max(0.0,
			legacy_employed[level]), std::max(0.0, target_force[level]));
		for (int index = 0; index < kCohortCells; ++index) {
			cells[static_cast<std::size_t>(index)].employed +=
				level_employed * force_level[index][level] / denom;
		}
	}
	double final_level[kEducationLevels] = {};
	for (int level = 0; level < kEducationLevels; ++level) {
		result.labor_force_by_level[level] = std::max(0.0, target_force[level]);
	}
	for (int index = 0; index < kCohortCells; ++index) {
		CohortCell& cell = cells[static_cast<std::size_t>(index)];
		cell.employed = std::clamp(cell.employed, 0.0, force_cell[index]);
		cell.unemployed = std::max(0.0, force_cell[index] - cell.employed);
		const double u_rate = force_cell[index] > kEmploymentEps
			? cell.unemployed / force_cell[index] : 0.0;
		cell.u_rate_ema = float(u_rate);
		result.labor_force += force_cell[index];
		result.employed += cell.employed;
		result.unemployed += cell.unemployed;
		double mix[kEducationLevels];
		cell_mix(matrix, index % kCohortStrata, mix);
		double levels[kEducationLevels];
		split_employment(cell.employed, force_level[index], mix, levels);
		for (int level = 0; level < kEducationLevels; ++level) {
			final_level[level] += levels[level];
		}
	}
	for (int level = 0; level < kEducationLevels; ++level) {
		result.employed_by_level[level] = final_level[level];
		result.unemployed_by_level[level] = std::max(0.0,
			result.labor_force_by_level[level] - final_level[level]);
	}
	return result;
}

// Passo diario do pendulo. `pending_layoffs` e' consumido (zerado) pelo passo:
// as demissoes extra da planta entram uma vez, no primeiro `labor_day` depois
// do evento (phase_crisis roda depois de labor no dia do evento).
//
// `vacancy_in_flow_equivalent` diz a BASE da vaga recebida. No caminho de
// FLUXO (services_demand) o `labor.cpp` soma o emprego a `v / match_day`, de
// modo que a vaga aberta do slot tambem esta' em fluxo-equivalente (pessoas);
// no caminho de ESTOQUE (OFF) ela e' posicao em pessoas. O decremento do
// `open_slot` depende da base (ver o loop de contratacao).
inline StepResult step(std::vector<CohortCell>& cells,
		const double matrix[kIncomeStrata][kEducationLevels],
		const double participation[kEducationLevels],
		const double target_force[kEducationLevels],
		const double vacancies[kEducationLevels], const Rates& rates,
		double pending_layoffs[kEducationLevels],
		bool vacancy_in_flow_equivalent = false) {
	StepResult result;
	if (static_cast<int>(cells.size()) != kCohortCells) {
		return result;
	}
	double force_level[kCohortCells][kEducationLevels];
	double force_cell[kCohortCells];
	cell_forces(cells, matrix, participation, target_force, force_level,
		force_cell);
	for (int level = 0; level < kEducationLevels; ++level) {
		result.labor_force_by_level[level] = std::max(0.0, target_force[level]);
	}
	double employed_level[kEducationLevels] = {};
	double unemployment_level[kCohortCells][kEducationLevels] = {};
	double mix_level_employed[kEducationLevels] = {};
	for (int index = 0; index < kCohortCells; ++index) {
		CohortCell& cell = cells[static_cast<std::size_t>(index)];
		cell.employed = std::clamp(cell.employed, 0.0, force_cell[index]);
		double mix[kEducationLevels];
		cell_mix(matrix, index % kCohortStrata, mix);
		double levels[kEducationLevels];
		split_employment(cell.employed, force_level[index], mix, levels);
		for (int level = 0; level < kEducationLevels; ++level) {
			employed_level[level] += levels[level];
			unemployment_level[index][level] = std::max(0.0,
				force_level[index][level] - levels[level]);
			mix_level_employed[level] += cell.employed * mix[level];
		}
	}
	// Vagas ABERTAS por SLOT: a cascata do legado permite sobrequalificacao
	// (trabalhador de nivel alto ocupa vaga de baixo), entao a vaga aberta e'
	// `vagas - emprego_no_slot`, nao `vagas - emprego_do_nivel_do_trabalhador`
	// (essa leitura bloquearia a contratacao e faria o emprego decair). E' a
	// mesma cascata do `labor_day`; o gate continua `filled_by_slot <= vagas`.
	// A BASE de `open_slot` e' a da vaga recebida: estoque em OFF e
	// fluxo-equivalente (`v / match_day`) no `services_demand` - ver o
	// decremento no loop de contratacao e `vacancy_in_flow_equivalent`.
	double open_slot[kEducationLevels] = {};
	for (int level = 0; level < kEducationLevels; ++level) {
		open_slot[level] = std::max(0.0, vacancies[level]);
	}
	for (int edu = kEducationLevels - 1; edu >= 0; --edu) {
		double supply = employed_level[edu];
		for (int slot = edu; slot >= 0 && supply > kEmploymentEps; --slot) {
			const double take = std::min(supply, open_slot[slot]);
			open_slot[slot] -= take;
			supply -= take;
		}
	}
	// Desempregados por nivel de ESCOLARIDADE (o pool que procura vaga).
	double unemployed_by_edu[kEducationLevels] = {};
	for (int index = 0; index < kCohortCells; ++index) {
		for (int level = 0; level < kEducationLevels; ++level) {
			unemployed_by_edu[level] += unemployment_level[index][level];
		}
	}
	// Contratacao: a taxa mensal do dia e' aplicada aos candidatos que cabem
	// nas vagas abertas do proprio nivel ou ABAIXO (mesma cascata). A vaga
	// fecha pelo que foi CONSUMIDO na base em que `open_slot` esta':
	//
	//   * ESTOQUE (OFF): a vaga e' posicao em pessoas e cada contratado ocupa
	//     uma posicao -> `hired` (= match_dia x take), bit a bit como antes;
	//   * FLUXO (services_demand): a vaga e' o fluxo-equivalente `v/match_dia`
	//     (pessoas). Contratar `hired` pessoas gasta `take` unidades dessa
	//     vaga, porque `hires = match_dia x take`; decrementar por `hired`
	//     (= match_dia x take) deixaria ~97% da vaga aberta e o MESMO slot
	//     serviria 2-3 escolaridades no dia (ate' ~3 x v, capado por m x U),
	//     quebrando o `min(m x U, v)` do §15.7.4 por (escolaridade, slot).
	//     O QA de 06/12 mediu o caso e pediu o teste de 2 escolaridades.
	double hires_by_edu[kEducationLevels] = {};
	for (int edu = kEducationLevels - 1; edu >= 0; --edu) {
		double supply = unemployed_by_edu[edu];
		for (int slot = edu; slot >= 0 && supply > kEmploymentEps; --slot) {
			const double take = std::min(supply, open_slot[slot]);
			if (take <= kEmploymentEps) {
				continue;
			}
			const double hired = rates.match_day * take;
			hires_by_edu[edu] += hired;
			open_slot[slot] = std::max(0.0, open_slot[slot]
				- (vacancy_in_flow_equivalent ? take : hired));
			supply -= take;
		}
	}
	// Demissoes extra: pendente por nivel, limitado ao emprego do nivel e
	// rateado por `employed x mix` (A4, dois passos).
	double extra_cap[kEducationLevels] = {};
	for (int level = 0; level < kEducationLevels; ++level) {
		extra_cap[level] = std::min(std::max(0.0, pending_layoffs[level]),
			std::max(0.0, mix_level_employed[level]));
		pending_layoffs[level] = 0.0;
	}
	double final_level[kEducationLevels] = {};
	for (int index = 0; index < kCohortCells; ++index) {
		CohortCell& cell = cells[static_cast<std::size_t>(index)];
		double mix[kEducationLevels];
		cell_mix(matrix, index % kCohortStrata, mix);
		double hires = 0.0;
		for (int level = 0; level < kEducationLevels; ++level) {
			if (unemployed_by_edu[level] <= kEmploymentEps) {
				continue;
			}
			hires += hires_by_edu[level]
				* unemployment_level[index][level] / unemployed_by_edu[level];
		}
		double extra = 0.0;
		for (int level = 0; level < kEducationLevels; ++level) {
			if (mix_level_employed[level] <= kEmploymentEps) {
				continue;
			}
			extra += extra_cap[level] * cell.employed * mix[level]
				/ mix_level_employed[level];
		}
		const double separations = rates.separation_day * cell.employed;
		const double layoffs = std::min(cell.employed, separations + extra);
		const double next = std::clamp(
			cell.employed + hires - layoffs, 0.0, force_cell[index]);
		cell.employed = next;
		cell.unemployed = std::max(0.0, force_cell[index] - next);
		const double u_rate = force_cell[index] > kEmploymentEps
			? cell.unemployed / force_cell[index] : 0.0;
		cell.hires_ema = float(double(cell.hires_ema)
			+ (hires - double(cell.hires_ema)) * kEmaAlpha);
		cell.layoffs_ema = float(double(cell.layoffs_ema)
			+ (layoffs - double(cell.layoffs_ema)) * kEmaAlpha);
		cell.u_rate_ema = float(double(cell.u_rate_ema)
			+ (u_rate - double(cell.u_rate_ema)) * kEmaAlpha);
		result.hires += hires;
		result.layoffs += layoffs;
		result.labor_force += force_cell[index];
		result.employed += cell.employed;
		result.unemployed += cell.unemployed;
		double levels[kEducationLevels];
		split_employment(cell.employed, force_level[index], mix, levels);
		for (int level = 0; level < kEducationLevels; ++level) {
			final_level[level] += levels[level];
		}
	}
	for (int level = 0; level < kEducationLevels; ++level) {
		result.employed_by_level[level] = final_level[level];
		result.unemployed_by_level[level] = std::max(0.0,
			result.labor_force_by_level[level] - final_level[level]);
	}
	return result;
}

} // namespace ogs::employment
