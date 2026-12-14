#pragma once
// Pool de threads proprio do nucleo (S16 do docs/economy/core_refactor_plan.md).
// C++ puro (so STL) - nada de godot_cpp. Usado SOMENTE dentro do tick (que ja
// roda sob o mutex do writer); nunca a partir de get_status.
//
// Particao ESTATICA e contigua por cidade: [0, n) e dividido em ate
// `thread_count()` blocos e cada worker (mais a thread chamadora) processa o
// seu. As fases paralelas escrevem apenas na cidade "dona" do bloco, entao o
// resultado independe de N e e bit-identico ao serial - nada de work-stealing,
// nada de std::execution, nada de atomic<double> (dinheiro nunca e somado em
// acumulador compartilhado; a reducao, quando existe, roda em ordem fixa numa
// passada serial separada).
//
// Medicao (docs/economy/parallel_sim.md sec 6): com o profiler LIGADO
// (`OGS_PROFILING` + toggle de runtime), `parallel_for` atribui a fase
// `profile_phase` o tempo ocupado dos workers (cada worker acumula no proprio
// vetor; o join soma no host) e registra chunks, espera na barreira e
// desbalanceamento no `PoolStats` do sink hospedeiro. Desligado, o custo e a
// verificacao de um toggle: nenhum relogio e lido.

#include "profiling.h"

#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace ogs {

// Mundo pequeno demais para valer a pena acordar as threads do pool. O cenario
// de validacao AGRIA/PORTUS (2 cidades) e mundos de teste continuam seriais,
// o que mantem o golden estavel e evita o custo de sincronizacao em vazio.
inline constexpr std::size_t kThreadPoolMinCities = 256;

class ThreadPool {
public:
	explicit ThreadPool(int threads) : threads_(std::max(1, threads)) {
		// threads_ - 1 workers; a thread chamadora tambem trabalha.
		workers_.reserve(static_cast<std::size_t>(std::max(0, threads_ - 1)));
		for (int i = 1; i < threads_; ++i) {
			const int worker_index = i - 1;
			workers_.emplace_back();
			workers_.back().thread =
					std::thread([this, worker_index] { worker_loop(worker_index); });
		}
	}
	~ThreadPool() {
		{
			std::lock_guard<std::mutex> lock(mutex_);
			shutdown_ = true;
		}
		cv_.notify_all();
		for (Worker &worker : workers_) {
			if (worker.thread.joinable()) {
				worker.thread.join();
			}
		}
	}
	ThreadPool(const ThreadPool&) = delete;
	ThreadPool& operator=(const ThreadPool&) = delete;

	int thread_count() const { return threads_; }

	// Executa fn(begin, end) sobre blocos estaticos e contiguos de [0, n).
	// Bloqueia ate o fim. Com threads_ == 1 (ou n < min_parallel, default
	// kThreadPoolMinCities), roda serial na propria chamadora. `profile_phase`
	// (so medicao) e o slot kPhase* que recebe o tempo ocupado dos workers;
	// -1 = nao atribui. `min_parallel` existe para fases cuja unidade nao e
	// cidade e cujo custo por unidade justifica paralelizar com n menor (IA de
	// grupos em THINK/ACT, docs/economy/parallel_sim.md sec 10.3).
	void parallel_for(std::size_t n,
			const std::function<void(std::size_t, std::size_t)>& fn,
			int profile_phase = -1,
			std::size_t min_parallel = kThreadPoolMinCities) {
		if (n == 0) {
			return;
		}
#if defined(OGS_PROFILING)
		ogs::profile::Sink *host = ogs::profile::current_sink();
		const bool capture = ogs::profile::sink_active(host);
		if (capture && host->pool != nullptr) {
			host->pool->threads = static_cast<std::size_t>(threads_);
		}
#endif
		if (threads_ <= 1 || n < min_parallel) {
#if defined(OGS_PROFILING)
			if (capture && host->pool != nullptr) {
				host->pool->chunks += 1;
			}
#endif
			fn(0, n);
			return;
		}
		const std::size_t chunk_count =
			std::min(static_cast<std::size_t>(threads_), n);
#if defined(OGS_PROFILING)
		using Clock = std::chrono::steady_clock;
		Clock::time_point wait_start{};
		if (capture) {
			chunk_us_.assign(chunk_count, 0.0);
		}
#endif
		{
			std::lock_guard<std::mutex> lock(mutex_);
			fn_ = &fn;
			n_ = n;
			chunk_count_ = chunk_count;
			next_chunk_ = 0;
			remaining_ = chunk_count;
			++generation_;
#if defined(OGS_PROFILING)
			host_sink_ = capture ? host : nullptr;
			active_phase_ = capture ? profile_phase : -1;
			if (capture) {
				const std::size_t slot_count =
						static_cast<std::size_t>(host->slot_count);
				for (Worker &worker : workers_) {
					worker.slots.assign(slot_count, 0.0);
				}
			}
#endif
		}
		cv_.notify_all();
		run_chunks(-1);  // a chamadora tambem processa blocos
		{
			std::unique_lock<std::mutex> lock(mutex_);
#if defined(OGS_PROFILING)
			if (capture) {
				wait_start = Clock::now();
			}
#endif
			cv_.wait(lock, [this] { return remaining_ == 0; });
#if defined(OGS_PROFILING)
			if (capture) {
				const Clock::time_point wait_end = Clock::now();
				const double idle_us =
						std::chrono::duration<double, std::micro>(wait_end - wait_start)
								.count();
				const int slot_count = host->slot_count;
				if (host->worker_slots != nullptr) {
					for (const Worker &worker : workers_) {
						if (static_cast<int>(worker.slots.size()) != slot_count) {
							continue;
						}
						for (int p = 0; p < slot_count; ++p) {
							host->worker_slots[p] +=
									worker.slots[static_cast<std::size_t>(p)];
						}
					}
				}
				if (host->pool != nullptr) {
					host->pool->threads = static_cast<std::size_t>(threads_);
					host->pool->chunks += chunk_count;
					host->pool->idle_us += idle_us;
					if (!chunk_us_.empty()) {
						double max_us = 0.0;
						double sum_us = 0.0;
						for (double value : chunk_us_) {
							max_us = std::max(max_us, value);
							sum_us += value;
						}
						const double avg_us =
								sum_us / static_cast<double>(chunk_us_.size());
						host->pool->imbalance_us += max_us - avg_us;
					}
				}
				host_sink_ = nullptr;
				active_phase_ = -1;
			}
#endif
			fn_ = nullptr;
		}
	}

private:
	struct Worker {
		std::thread thread;
		// Scratch por thread do tempo ocupado por fase (so com perfil ligado).
		std::vector<double> slots;
	};

	// Pega blocos contiguos ate esgotar e executa cada um. Retorna quando nao
	// ha mais blocos (a thread chamadora e os workers chamam isto).
	void run_chunks(int phase) {
		for (;;) {
			std::size_t chunk = 0;
			{
				std::lock_guard<std::mutex> lock(mutex_);
				if (next_chunk_ >= chunk_count_) {
					return;
				}
				chunk = next_chunk_++;
			}
			run_chunk(chunk, phase);
			{
				std::lock_guard<std::mutex> lock(mutex_);
				--remaining_;
			}
			cv_.notify_all();
		}
	}
	void run_chunk(std::size_t chunk, int phase) {
		const std::size_t base = n_ / chunk_count_;
		const std::size_t rem = n_ % chunk_count_;
		const std::size_t begin = chunk * base + (chunk < rem ? chunk : rem);
		const std::size_t end = begin + base + (chunk < rem ? 1 : 0);
		if (end <= begin) {
			return;
		}
#if defined(OGS_PROFILING)
		const bool time_chunk =
				!chunk_us_.empty() && chunk < chunk_us_.size();
		std::chrono::steady_clock::time_point start{};
		if (time_chunk) {
			start = std::chrono::steady_clock::now();
		}
#endif
		if (phase >= 0) {
#if defined(OGS_PROFILING)
			ogs::profile::Zone zone(phase);
			(*fn_)(begin, end);
#else
			(*fn_)(begin, end);
#endif
		} else {
			(*fn_)(begin, end);
		}
#if defined(OGS_PROFILING)
		if (time_chunk) {
			const auto done = std::chrono::steady_clock::now();
			chunk_us_[chunk] =
					std::chrono::duration<double, std::micro>(done - start).count();
		}
#endif
	}
	void worker_loop(int worker_index) {
		std::size_t seen_generation = 0;
		for (;;) {
#if defined(OGS_PROFILING)
			ogs::profile::Sink worker_sink{};
			bool capture = false;
			int phase = -1;
			{
				std::unique_lock<std::mutex> lock(mutex_);
				cv_.wait(lock, [this, &seen_generation] {
					return shutdown_ || generation_ > seen_generation;
				});
				if (shutdown_) {
					return;
				}
				seen_generation = generation_;
				if (host_sink_ != nullptr && worker_index >= 0 &&
						worker_index < static_cast<int>(workers_.size())) {
					std::vector<double> &local =
							workers_[static_cast<std::size_t>(worker_index)].slots;
					if (static_cast<int>(local.size()) == host_sink_->slot_count) {
						worker_sink.slots = local.data();
						worker_sink.slot_count = host_sink_->slot_count;
						worker_sink.enabled = host_sink_->enabled;
						worker_sink.accumulate = true;
						capture = true;
						phase = active_phase_;
					}
				}
			}
			if (capture) {
				ogs::profile::SinkScope scope(&worker_sink);
				run_chunks(phase);
			} else {
				run_chunks(-1);
			}
#else
			{
				std::unique_lock<std::mutex> lock(mutex_);
				cv_.wait(lock, [this, &seen_generation] {
					return shutdown_ || generation_ > seen_generation;
				});
				if (shutdown_) {
					return;
				}
				seen_generation = generation_;
			}
			run_chunks(-1);
#endif
		}
	}

	int threads_;
	std::vector<Worker> workers_;
	std::mutex mutex_;
	std::condition_variable cv_;
	bool shutdown_ = false;
	std::size_t n_ = 0;
	std::size_t chunk_count_ = 0;
	std::size_t next_chunk_ = 0;
	std::size_t remaining_ = 0;
	std::size_t generation_ = 0;
	const std::function<void(std::size_t, std::size_t)>* fn_ = nullptr;
#if defined(OGS_PROFILING)
	ogs::profile::Sink *host_sink_ = nullptr;
	int active_phase_ = -1;
	std::vector<double> chunk_us_;
#endif
};

}  // namespace ogs
