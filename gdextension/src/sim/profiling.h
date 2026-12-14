#pragma once

// Profiler por fase do nucleo economico (docs/economy/core_refactor_plan.md sec 7,
// passo S2; medicao por fase da leva MT em docs/economy/parallel_sim.md sec 6).
//
// Regras:
// - `sim/` e STL puro (mais GetProcessTimes/clock_gettime neste modulo): aqui
//   so <chrono>/<vector>/<string>. Nada de godot_cpp.
// - `OGS_PROFILING` entra em Debug E Release (gdextension/CMakeLists.txt). O
//   toggle de runtime (`OGS_PROFILE=1` / `set_profiling`) e que decide se as
//   marcas de relogio sao pagas: desligado, nenhum `now()`, so um load.
// - Em Debug o hospedeiro instala um `Sink` (array de slots em us) com
//   `SinkScope`; o toggle em runtime via `Sink::enabled`.
//
// Fase sequencial (padrao "marca", herdado do `lap()` original: o rotulo e a
// fase que ACABOU de rodar):
//
//     OGS_SIM_PHASE_LAP(kPhaseReset);
//
// Escopo (RAII: mede o proprio bloco e grava no slot ao sair):
//
//     {
//         OGS_SIM_ZONE(kPhaseStatus);
//         build_status();
//     }
//
// Contadores nao-temporais (plano sec 7.2):
//
//     OGS_SIM_COUNTER("offers_used", static_cast<double>(used));

#if defined(OGS_PROFILING)

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace ogs {
namespace profile {

// Estatisticas do pool no dia (acumuladas por parallel_for; so medicao).
// `idle_us` = tempo em que a thread chamadora fica bloqueada na barreira
// esperando os workers; `imbalance_us` = soma de (maior bloco - media dos
// blocos) por chamada paralela (sinal de fase desbalanceada).
struct PoolStats {
	std::size_t threads = 0;
	std::size_t chunks = 0;
	double idle_us = 0.0;
	double imbalance_us = 0.0;
};

// Destino das amostras: slots de microssegundos do hospedeiro.
struct Sink {
	// Array de slots (us) - ex.: EconomySim::profile_us_.
	double *slots = nullptr;
	int slot_count = 0;
	// Toggle em runtime; nullptr = sempre ligado.
	const bool *enabled = nullptr;
	// true = soma no slot (workers); false = sobrescreve (thr chamadora).
	bool accumulate = false;
	// Tempo ocupado dos workers por fase (opcional; soma no host no join).
	double *worker_slots = nullptr;
	// Estatisticas do pool do dia (opcional; acumuladas pelo ThreadPool).
	PoolStats *pool = nullptr;
};

// Sink instalado na thread atual (nullptr = sem coleta).
Sink *current_sink() noexcept;
void set_current_sink(Sink *sink) noexcept;

// Ha coleta? (sink instalado, slots validos e toggle ligado)
bool sink_active(const Sink *sink) noexcept;

// Instala um `Sink` na thread atual e o restaura ao sair. A construcao (re)arma
// a marca de fase - e o `lap_mark = now()` no topo do tick original.
class SinkScope {
public:
	explicit SinkScope(Sink *sink) noexcept;
	~SinkScope();
	SinkScope(const SinkScope &) = delete;
	SinkScope &operator=(const SinkScope &) = delete;

private:
	Sink *previous_ = nullptr;
};

// Fecha a fase corrente: grava no slot `phase` o tempo desde a marca anterior e
// rearma a marca. Equivale ao `lap(phase)` que este modulo substitui.
void lap(int phase) noexcept;

// Rearma a marca da fase corrente sem gravar nada. Chamado no inicio das
// fases cronometradas por `lap`: sem isso, zonas medidas entre dois `lap`
// entram no intervalo do proximo `lap` (dupla contagem / fase inflada).
void begin_phase() noexcept;

// Zona RAII: mede o proprio escopo e grava no slot `phase` na saida.
class Zone {
public:
	explicit Zone(int phase) noexcept;
	~Zone();
	Zone(const Zone &) = delete;
	Zone &operator=(const Zone &) = delete;

private:
	int phase_ = -1;
	Sink *sink_ = nullptr;
	std::chrono::steady_clock::time_point start_{};
};

// Igual a `Zone`, mas SOMA no slot em vez de sobrescrever. E a variante para
// zonas dentro de laco (uma por comprador/produto): cada iteracao acumula no
// mesmo slot, entao o valor do tick e o custo do laco inteiro. O chamador tem
// de zerar o slot no comeco do tick (`reset_phase`), senao a soma atravessa os
// dias.
class ZoneAdd {
public:
	explicit ZoneAdd(int phase) noexcept;
	~ZoneAdd();
	ZoneAdd(const ZoneAdd &) = delete;
	ZoneAdd &operator=(const ZoneAdd &) = delete;

private:
	int phase_ = -1;
	Sink *sink_ = nullptr;
	std::chrono::steady_clock::time_point start_{};
};

// Zera o slot `phase` do sink da thread atual (no-op sem coleta). Usado no topo
// do tick pelas zonas acumuladoras.
void reset_phase(int phase) noexcept;

// Contador nao-temporal: guarda o ultimo valor de cada nome na thread.
// `name` precisa ter vida longa (literal) - o texto e lido com strcmp.
struct CounterSample {
	const char *name = nullptr;
	double value = 0.0;
};
void counter(const char *name, double value) noexcept;
const std::vector<CounterSample> &counter_samples() noexcept;

// CPU de processo acumulado em microssegundos (Windows: GetProcessTimes;
// POSIX: clock_gettime(CLOCK_PROCESS_CPUTIME_ID)). Delta entre dois dias =
// cpu_us do dia (ver docs/economy/parallel_sim.md sec 6.2).
std::int64_t process_cpu_us() noexcept;

// Variaveis de ambiente OGS_* definidas na sessao (nome, valor), ordenadas.
std::vector<std::pair<std::string, std::string>> ogs_env();

}  // namespace profile
}  // namespace ogs

#define OGS_CAT_INNER(a, b) a##b
#define OGS_CAT(a, b) OGS_CAT_INNER(a, b)
#define OGS_SIM_ZONE(phase) ::ogs::profile::Zone OGS_CAT(_ogs_zone_, __LINE__)(phase)
#define OGS_SIM_ZONE_ADD(phase) ::ogs::profile::ZoneAdd OGS_CAT(_ogs_zone_add_, __LINE__)(phase)
#define OGS_SIM_PHASE_BEGIN() ::ogs::profile::begin_phase()
#define OGS_SIM_PHASE_LAP(phase) ::ogs::profile::lap(phase)
#define OGS_SIM_PHASE_RESET(phase) ::ogs::profile::reset_phase(phase)
#define OGS_SIM_COUNTER(name, value) ::ogs::profile::counter((name), (value))

#else  // sem OGS_PROFILING: custo zero, nenhum simbolo

#define OGS_SIM_ZONE(phase) ((void)0)
#define OGS_SIM_ZONE_ADD(phase) ((void)0)
#define OGS_SIM_PHASE_BEGIN() ((void)0)
#define OGS_SIM_PHASE_LAP(phase) ((void)0)
#define OGS_SIM_PHASE_RESET(phase) ((void)0)
#define OGS_SIM_COUNTER(name, value) ((void)0)

#endif
