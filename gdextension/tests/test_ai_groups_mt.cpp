// FASE 1 MT (docs/economy/parallel_sim.md sec 10.3): determinismo do THINK/ACT
// de ai_groups em 1 e 4 threads.
//
// O mesmo mundo de bolso (varias copias do grupo AAA_WOOD, mesmo setor e
// escassez semeada) roda alguns dias com o cerebro ligado em 1 e em 4 threads.
// O THINK paralelo tem de produzir as mesmas intencoes (comandos registrados e
// contadores/diagnosticos do estado da IA) e o ACT tem de fechar o MESMO save
// (digest FNV do mundo serializado).
#include "doctest/doctest.h"
#include "pocket_world.h"

#include "sim/ai/ai_phase.h"
#include "sim/ai_brain.h"
#include "sim/commands.h"
#include "sim/money.h"
#include "sim/sim_day.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace {

struct GroupRunResult {
	std::uint64_t digest = 0;
	std::vector<std::string> commands;
	int attempts = 0;
	int rejected = 0;
	int zero_revenue = 0;
	int loss_blocked = 0;
	int risk_rejected = 0;
	int exposure_rejected = 0;
	int herd_rejected = 0;
	int executed = 0;
	int created = 0;
	std::vector<int> gate_rejected;
	std::vector<std::string> samples;
};

std::vector<std::string> command_lines(
		const ogs::CommandQueue& queue) {
	std::vector<std::string> lines;
	for (const ogs::Command& cmd : queue.log_entries()) {
		std::string line = ogs::command_type_name(cmd.type);
		for (const std::string& text : cmd.s) {
			line += "|" + text;
		}
		for (int value : cmd.i) {
			line += "|" + std::to_string(value);
		}
		for (double value : cmd.v) {
			line += "|" + std::to_string(value);
		}
		line += cmd.b ? "|1" : "|0";
		lines.push_back(line);
	}
	return lines;
}

std::string sample_line(const ogs::AiForecastSample& sample) {
	return std::to_string(sample.day) + "|"
		+ std::to_string(sample.city) + "|"
		+ std::to_string(sample.product) + "|"
		+ std::to_string(sample.gate);
}

void setup_groups_world(ogs::test::PocketWorld& world) {
	std::map<std::string, double> values;
	values["enabled"] = 1.0;
	values["price.elasticity"] = 0.0;
	values["scan_interval_days"] = 1.0;
	ogs::ai_brain::apply_params(world.ws, values);
	world.ws.ai_brain.scan_interval_days = 1;
	world.ws.cadence.monthly_period = 1;
	world.ws.crisis.enabled = false;

	const int ammo = world.product("ammo");
	const int wheat = world.product("wheat");
	const int timber = world.product("timber");
	REQUIRE(ammo >= 0);
	REQUIRE(wheat >= 0);
	REQUIRE(timber >= 0);
	for (ogs::City& city : world.ws.cities) {
		city.pop.satisfaction = 1.0;
		city.markets[static_cast<std::size_t>(wheat)].shortage = 0.0;
		city.markets[static_cast<std::size_t>(ammo)].price = 300.0;
		city.markets[static_cast<std::size_t>(ammo)].desired = 20.0;
		city.markets[static_cast<std::size_t>(ammo)].shortage = 0.0;
		city.markets[static_cast<std::size_t>(timber)].stock = 1000.0;
	}
	world.ws.cities[1].markets[static_cast<std::size_t>(ammo)].shortage = 6.0;

	// Oito grupos no mesmo setor/dia (o pool recebe n=8 com 4 threads; ha
	// conflito real de anti-manada/exposicao e corrida pelas mesmas vagas).
	for (ogs::Group& group : world.ws.groups) {
		group.sector = "military";
		group.cash = ogs::port_to_money(1000000.0);
	}
	const std::size_t initial_groups = world.ws.groups.size();
	for (std::size_t index = initial_groups; index < 8; ++index) {
		ogs::Group group;
		group.id = "AAA_TEAM_" + std::to_string(index);
		group.name = group.id;
		group.origin_nation = "AAA";
		group.sector = "military";
		group.cash = ogs::port_to_money(1000000.0);
		world.ws.groups.push_back(std::move(group));
	}
	world.core.rebuild_indexes();
}

GroupRunResult run_groups(int threads) {
	ogs::test::PocketWorld world;
	setup_groups_world(world);
	world.core.set_sim_threads(threads);
	ogs::CommandQueue queue;
	ogs::AiPhase phase;
	for (int day = 0; day < 3; ++day) {
		world.ws.day = day;
		phase.run(world.ws, world.core, queue, false, false);
	}
	GroupRunResult out;
	out.digest = ogs::test::digest(world.ws, world.core);
	out.commands = command_lines(queue);
	const ogs::AiState& state = phase.state();
	out.attempts = state.brain_group_attempts;
	out.rejected = state.brain_group_rejected;
	out.zero_revenue = state.brain_group_zero_revenue;
	out.loss_blocked = state.brain_loss_blocked;
	out.risk_rejected = state.brain_risk_rejected;
	out.exposure_rejected = state.brain_exposure_rejected;
	out.herd_rejected = state.brain_herd_rejected;
	out.executed = state.brain_group_executed;
	out.created = state.brain_group_created;
	out.gate_rejected.assign(state.brain_group_gate_rejected.begin(),
		state.brain_group_gate_rejected.end());
	for (const ogs::AiForecastSample& sample : state.brain_group_samples) {
		out.samples.push_back(sample_line(sample));
	}
	return out;
}

} // namespace

TEST_CASE("FASE 1 MT: ai_groups THINK/ACT deterministico em 1 e 4 threads") {
	const GroupRunResult one = run_groups(1);
	const GroupRunResult four = run_groups(4);
	// O cenario semeia decisao de verdade (o THINK rodou em varios grupos e o
	// ACT aplicou ao menos uma obra).
	CHECK(one.attempts > 0);
	CHECK(one.commands.size() > 0);
	CHECK(one.executed > 0);
	// THINK: mesmas intencoes/contadores de decisao.
	CHECK(one.attempts == four.attempts);
	CHECK(one.rejected == four.rejected);
	CHECK(one.zero_revenue == four.zero_revenue);
	CHECK(one.loss_blocked == four.loss_blocked);
	CHECK(one.risk_rejected == four.risk_rejected);
	CHECK(one.exposure_rejected == four.exposure_rejected);
	CHECK(one.herd_rejected == four.herd_rejected);
	CHECK(one.gate_rejected == four.gate_rejected);
	CHECK(one.samples == four.samples);
	// ACT: mesmas aplicacoes e mesmo estado final.
	CHECK(one.executed == four.executed);
	CHECK(one.created == four.created);
	CHECK(one.commands == four.commands);
	CHECK(one.digest == four.digest);
}
