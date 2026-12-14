// Determinismo MT do pool (docs/economy/parallel_sim.md sec 3.3 e 5.2):
//  1) reducao ORDENADA de doubles (slots fixos + soma serial) == soma serial,
//     com valores que expoem a ordem (um grande e muitos pequenos);
//  2) as workers do ThreadPool herdam o estado de controle x87/MXCSR da
//     thread criadora: sem isso, no MinGW/Windows a worker roda `long double`
//     com 53 bits e `split_largest_remainder` diverge do serial (N=1).
#include "doctest/doctest.h"

#include "sim/money.h"
#include "sim/thread_pool.h"

#include <atomic>
#include <cstddef>
#include <thread>
#include <vector>

TEST_CASE("MT determinismo: reducao ordenada de doubles == serial") {
	constexpr std::size_t kUnits = 1024;
	std::vector<double> partial(kUnits, 0.0);
	auto values = [](std::size_t index) -> double {
		// Um valor grande no primeiro slot e muitos 1.0: somar os pequenos antes
		// do grande (ordem de conclusao/indice invertido) perde precisao; a
		// reducao ordenada por indice reproduz o serial bit a bit.
		return index == 0 ? 1.0e16 : 1.0;
	};
	double serial = 0.0;
	for (std::size_t i = 0; i < kUnits; ++i) {
		serial += values(i);
	}
	ogs::ThreadPool pool(4);
	pool.parallel_for(kUnits, [&](std::size_t begin, std::size_t end) {
		for (std::size_t i = begin; i < end; ++i) {
			partial[i] = values(i);
		}
	}, -1);
	double ordered = 0.0;
	for (std::size_t i = 0; i < kUnits; ++i) {
		ordered += partial[i];
	}
	CHECK(ordered == serial);
	double reverse = 0.0;
	for (std::size_t i = kUnits; i-- > 0;) {
		reverse += partial[i];
	}
	CHECK(reverse != serial);
}

TEST_CASE("MT determinismo: worker herda precisao x87 da thread criadora") {
	const long double reference = 1.0L + 1.0e-18L;
	std::vector<long double> worker_values(2, 0.0L);
	std::atomic<int> arrived{0};
	ogs::ThreadPool pool(2);
	// n=2, min_parallel=2: com 2 threads e 2 blocos, a thread chamadora e a
	// worker precisam participar; a espera garante que os dois blocos rodem em
	// threads diferentes (sem isso, a chamadora poderia executar tudo sozinha).
	pool.parallel_for(2, [&](std::size_t begin, std::size_t end) {
		for (std::size_t i = begin; i < end; ++i) {
			arrived.fetch_add(1);
			while (arrived.load() < 2) {
				std::this_thread::yield();
			}
			worker_values[i] = 1.0L + 1.0e-18L;
		}
	}, -1, 2);
	CHECK(worker_values[0] == reference);
	CHECK(worker_values[1] == reference);
}
