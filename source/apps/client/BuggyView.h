#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include <entt/entt.hpp>
#include <glm/vec3.hpp>

#include <jettison/dock/Definitions.h>

namespace Manifest::Client
{
// What the service buggies have to do at a pad: nothing, since no ship is held on it or one is coming
// or going; call on the ship held there; or bring its cargo, or take it away.
enum class PadWork : std::uint8_t
{
	None,
	Call,
	Load,
	Unload
};

// Where a buggy leaves its road for a pad: how far round the road, the place on the road, and the place
// it stands at while it calls, beside the pad and never on it, abreast of the middle of a ship there.
struct BuggyStop
{
	std::size_t pad{0};
	double at{0.0};
	glm::dvec3 from{0.0};
	glm::dvec3 to{0.0};
};

// A road round all the pads of a pier, one way, in the station's axes: its corners in the order they
// are come to, from the pier's inner end out along one side and back along the other; how far it is
// round, and how far round the bay is that cargo comes from, in metres; and its stops in order.
struct BuggyRoad
{
	std::array<glm::dvec3, 4> corners{};
	double length{0.0};
	double bay{0.0};
	std::vector<BuggyStop> stops;
};

// The roads of a layout, one for each pier with pads that has room for a buggy outside their poles all
// the way round.
std::vector<BuggyRoad> BuggyRoads(
    const Jettison::Dock::PlatformLayout &layout, const Jettison::Dock::BerthClasses &classes);

// A buggy: its road, how far round it is, the stop it is calling at and for how many seconds it has
// been, whether it carries crates, and where that puts it; and its node and its crates in the scene.
struct Buggy
{
	std::size_t road{0};
	double at{0.0};
	std::optional<std::size_t> stop;
	double calling{0.0};
	bool laden{false};
	glm::dvec3 place{0.0};
	double heading{0.0};
	entt::entity node{entt::null};
	std::vector<entt::entity> crates;
};

// A station's buggies and what they drive on, with the entities made for them.
struct ShownBuggies
{
	std::vector<BuggyRoad> roads;
	std::vector<Buggy> buggies;
	std::vector<entt::entity> parts;
};

// The buggies of the layout on the station's proxy, spaced round their roads by the world's clock, in
// seconds, so that two players who come to a station find them in the same places.
ShownBuggies MakeBuggies(
    entt::registry &scene, entt::entity proxy, const Jettison::Dock::PlatformLayout &layout,
    const Jettison::Dock::BerthClasses &classes, double now);

// Moves them on by the seconds, by what there is to do at each pad. They are for show: nothing of the
// world is changed by them, and none collides.
void DriveBuggies(
    entt::registry &scene, ShownBuggies &shown, std::span<const PadWork> work, double seconds);
} // namespace Manifest::Client
