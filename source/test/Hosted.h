#pragma once

#include <doctest/doctest.h>

#include <cstdint>
#include <string_view>

#include <jettison/sim/SimWorld.h>

#include <manifest/command/Requests.h>

namespace Manifest::Test
{
// The request admitted as the actor's next and run by the next step: its result.
template <typename T>
Command::Result RunNext(
    Jettison::Sim::SimWorld &world, Command::Requests &requests, const Command::Actor &actor,
    std::string_view command, std::uint32_t version, const T &payload)
{
	const Command::Submitted submitted = requests.Submit(world, actor, command, version, payload);
	REQUIRE(submitted.receipt.status == Command::Receipt::Status::Queued);
	world.Step();
	const auto completed = requests.Outcome(actor, submitted.sequence);
	REQUIRE(completed);
	return completed->result;
}
} // namespace Manifest::Test
