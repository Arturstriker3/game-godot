#include "profiling.h"

#if defined(OGS_PROFILING)

#include <algorithm>
#include <chrono>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <ctime>
#endif

namespace ogs {
namespace profile {

namespace {

// Marca de fase da thread. Guarda o sink dono da marca: se o sink mudar (por
// exemplo, o sink das sub-fases de status entrando e saindo), a proxima marca
// so se arma, sem gravar um intervalo que atravessaria dois sinks.
struct MarkState {
	const Sink *sink = nullptr;
	std::chrono::steady_clock::time_point mark{};
};

thread_local Sink *t_sink = nullptr;
thread_local MarkState t_mark;
thread_local std::vector<CounterSample> t_counters;

// Grava no slot respeitando o modo do sink (sobrescreve ou soma).
inline void write_slot(Sink *sink, int phase, double value) noexcept {
	if (sink == nullptr || phase < 0 || phase >= sink->slot_count ||
			sink->slots == nullptr) {
		return;
	}
	if (sink->accumulate) {
		sink->slots[phase] += value;
	} else {
		sink->slots[phase] = value;
	}
}

}  // namespace

Sink *current_sink() noexcept { return t_sink; }

void set_current_sink(Sink *sink) noexcept { t_sink = sink; }

bool sink_active(const Sink *sink) noexcept {
	return sink != nullptr && sink->slots != nullptr && sink->slot_count > 0 &&
			(sink->enabled == nullptr || *sink->enabled);
}

SinkScope::SinkScope(Sink *sink) noexcept : previous_(t_sink) {
	t_sink = sink;
	t_mark.sink = nullptr;
	if (sink_active(sink)) {
		t_mark.sink = sink;
		t_mark.mark = std::chrono::steady_clock::now();
	}
}

SinkScope::~SinkScope() { t_sink = previous_; }

void begin_phase() noexcept {
	if (!sink_active(t_sink)) {
		t_mark.sink = nullptr;
		return;
	}
	t_mark.sink = t_sink;
	t_mark.mark = std::chrono::steady_clock::now();
}

void lap(int phase) noexcept {
	if (!sink_active(t_sink)) {
		// Desligado no runtime: nenhum relogio e lido (custo de um load).
		t_mark.sink = nullptr;
		return;
	}
	const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
	if (t_mark.sink == t_sink) {
		write_slot(t_sink, phase,
				std::chrono::duration<double, std::micro>(now - t_mark.mark).count());
	}
	t_mark.sink = t_sink;
	t_mark.mark = now;
}

Zone::Zone(int phase) noexcept
		: phase_(phase), sink_(sink_active(t_sink) ? t_sink : nullptr) {
	if (sink_ != nullptr) {
		start_ = std::chrono::steady_clock::now();
	}
}

Zone::~Zone() {
	if (sink_ == nullptr) {
		return;
	}
	const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
	write_slot(sink_, phase_,
			std::chrono::duration<double, std::micro>(now - start_).count());
}

ZoneAdd::ZoneAdd(int phase) noexcept
		: phase_(phase), sink_(sink_active(t_sink) ? t_sink : nullptr) {
	if (sink_ != nullptr) {
		start_ = std::chrono::steady_clock::now();
	}
}

ZoneAdd::~ZoneAdd() {
	if (sink_ == nullptr) {
		return;
	}
	const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
	if (phase_ >= 0 && phase_ < sink_->slot_count && sink_->slots != nullptr) {
		// Diferenca da `Zone`: SOMA no slot (zonas dentro de laco).
		sink_->slots[phase_] +=
				std::chrono::duration<double, std::micro>(now - start_).count();
	}
}

void reset_phase(int phase) noexcept {
	if (!sink_active(t_sink)) {
		return;
	}
	if (phase >= 0 && phase < t_sink->slot_count && t_sink->slots != nullptr) {
		t_sink->slots[phase] = 0.0;
	}
}

void counter(const char *name, double value) noexcept {
	if (name == nullptr) {
		return;
	}
	// Com sink instalado e desligado (perfil OFF), nao guarda contador: o tick
	// nao paga nem o scan do vetor thread-local.
	if (t_sink != nullptr && !sink_active(t_sink)) {
		return;
	}
	for (CounterSample &sample : t_counters) {
		if (std::strcmp(sample.name, name) == 0) {
			sample.value = value;
			return;
		}
	}
	try {
		t_counters.push_back(CounterSample{name, value});
	} catch (...) {
		// Sem memoria: um contador perdido nao pode derrubar o tick.
	}
}

const std::vector<CounterSample> &counter_samples() noexcept { return t_counters; }

std::int64_t process_cpu_us() noexcept {
#if defined(_WIN32)
	FILETIME creation{};
	FILETIME exit_time{};
	FILETIME kernel{};
	FILETIME user{};
	if (!GetProcessTimes(GetCurrentProcess(), &creation, &exit_time, &kernel,
			&user)) {
		return 0;
	}
	ULARGE_INTEGER k{};
	ULARGE_INTEGER u{};
	k.LowPart = kernel.dwLowDateTime;
	k.HighPart = kernel.dwHighDateTime;
	u.LowPart = user.dwLowDateTime;
	u.HighPart = user.dwHighDateTime;
	// 100 ns por unidade -> microssegundos.
	return static_cast<std::int64_t>((k.QuadPart + u.QuadPart) / 10ULL);
#else
	struct timespec ts{};
	if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts) != 0) {
		return 0;
	}
	return static_cast<std::int64_t>(ts.tv_sec) * 1000000LL + ts.tv_nsec / 1000LL;
#endif
}

std::vector<std::pair<std::string, std::string>> ogs_env() {
	std::vector<std::pair<std::string, std::string>> out;
#if defined(_WIN32)
	LPCH block = GetEnvironmentStringsA();
	if (block == nullptr) {
		return out;
	}
	for (const char *entry = block; *entry != '\0'; entry += std::strlen(entry) + 1) {
		const char *eq = std::strchr(entry, '=');
		if (eq == nullptr || eq == entry) {
			continue;
		}
		const std::string name(entry, static_cast<std::size_t>(eq - entry));
		if (name.rfind("OGS_", 0) != 0) {
			continue;
		}
		out.emplace_back(name, std::string(eq + 1));
	}
	FreeEnvironmentStringsA(block);
#else
	extern char **environ;
	for (char **entry = environ; entry != nullptr && *entry != nullptr; ++entry) {
		const char *eq = std::strchr(*entry, '=');
		if (eq == nullptr || eq == *entry) {
			continue;
		}
		const std::string name(*entry, static_cast<std::size_t>(eq - *entry));
		if (name.rfind("OGS_", 0) != 0) {
			continue;
		}
		out.emplace_back(name, std::string(eq + 1));
	}
#endif
	std::sort(out.begin(), out.end(),
			[](const auto &a, const auto &b) { return a.first < b.first; });
	return out;
}

namespace {
// Guarda de regressao (Q-006): duas `OGS_SIM_ZONE` no mesmo escopo precisam de
// identificadores distintos. A macro usa a indirecao `OGS_CAT` para expandir
// `__LINE__` antes da colagem; sem ela (`##__LINE__` cola o literal), as duas
// declaracoes abaixo colidem e o build debug falha aqui.
[[maybe_unused]] void zone_same_scope_compile_guard(
		int phase_a, int phase_b, int phase_c) noexcept {
	OGS_SIM_ZONE(phase_a);
	OGS_SIM_ZONE(phase_b);
	OGS_SIM_ZONE_ADD(phase_c);
}
}  // namespace

}  // namespace profile
}  // namespace ogs

#endif  // OGS_PROFILING
