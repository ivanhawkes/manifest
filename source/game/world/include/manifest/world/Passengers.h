#pragma once

#include <entt/entity/fwd.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Manifest::World
{
// The totes a passenger takes of a hold, as the good ItemPassengers does: half a cubic metre.
inline constexpr std::uint64_t kPassengerTotes = 4;

// The most people a party may be, a bound on what a save holds.
inline constexpr std::uint32_t kMostParty = 64;

// People who want a ride and pay for it (L121, D-218), "Party<n>" by ID, issued with no entity of its
// own. They live in the region, whose HouseholdAccount paid the fare as they were listed: it is held
// here, in whole credits, until they leave the ship that took them or give up waiting. Neither goods
// nor anyone's population: no region's changes.
struct Party
{
	std::string partyId;
	std::string regionId;
	std::string originId;
	std::string destinationId;
	std::uint32_t people{0};
	std::int64_t fare{0};

	// The step they wait for a ship until, and the one they want to have arrived by.
	std::uint64_t until{0};
	std::uint64_t due{0};

	bool operator==(const Party &) const = default;
};

// On a venue's Market, the parties waiting there, and on a Ship those aboard, each in the order they
// came; none for one with none.
struct Parties
{
	std::vector<Party> parties;

	bool operator==(const Parties &) const = default;
};

// The people of the parties, and those the ship has aboard.
std::uint32_t PeopleOf(const std::vector<Party> &parties);
std::uint32_t PassengersAboard(const entt::registry &registry, entt::entity ship);

// What is left of the fare for arriving at the step: all of it by the step due, then less by the
// lateness, rounded down, to nothing lateSteps after.
std::int64_t FareAt(const Party &party, std::uint64_t step, std::uint64_t lateSteps);

// Why a save's parties cannot be, none when they can.
std::optional<std::string> Broken(const Parties &parties);

// The types, with Reflect: RegisterTypes calls it.
void RegisterPassengerTypes();
} // namespace Manifest::World
