#pragma once

#include <entt/entity/fwd.hpp>

#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <manifest/content/Content.h>

namespace Manifest::World
{
class Identities;

// A good a polity bans (L120, D-214), and the step from which a ship setting out is held to it: one
// already on its way was not told of it as it left.
struct Ban
{
	std::string itemId;
	std::uint64_t from{0};

	bool operator==(const Ban &) const = default;
};

// The goods a polity bans, by item ID, each once; on its Organisation. None for one that bans nothing.
struct Bans
{
	std::vector<Ban> goods;

	bool operator==(const Bans &) const = default;
};

// The polities whose law holds at the venue, by ID: its operator, where that is a polity, and the
// governors of the regions it serves. None at a venue with neither, where nothing is contraband.
std::vector<std::string> LawsAt(
    const entt::registry &registry, const Identities &identities,
    const Content::VenueDefinition &venue);

// Whether a polity whose law holds at the venue bans the item, from the step or before it: from any
// step, as its trade there is held to, by default.
bool Banned(
    const entt::registry &registry, const Identities &identities, const Content::VenueDefinition &venue,
    std::string_view itemId, std::uint64_t step = std::numeric_limits<std::uint64_t>::max());

// The goods banned at the venue so, by item ID.
std::vector<std::string> BannedAt(
    const entt::registry &registry, const Identities &identities, const Content::VenueDefinition &venue,
    std::uint64_t step = std::numeric_limits<std::uint64_t>::max());

// Why a save's bans cannot be some, none when they can.
std::optional<std::string> Broken(const Bans &bans);

// The bans' types, with Reflect: RegisterTypes calls it.
void RegisterCustomsTypes();
} // namespace Manifest::World
