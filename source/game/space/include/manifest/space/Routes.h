#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <manifest/space/Galaxy.h>

namespace Manifest::Space
{
// Routes across the galaxy, from a place in one star system to a place in another, over the jump
// lanes, with what crossing a system costs given by the caller. The search is Jettison's A*
// (ai/Pathfinding.h), and deterministic: the same galaxy and costs give the same route every run.

// Where a route starts or ends: a body of a star system, by the system's index in the galaxy and the
// body's name (a station, a jump point), or, with no body, the system as a whole.
struct Place
{
	std::size_t system{0};
	std::string body;
};

// What it costs to cross a system from one of its bodies to another: from where a route starts, or
// the jump point it arrived at, to the jump point it leaves by, or to where it ends. In simulation
// seconds, as a lane's transit time is, and never negative. It is not asked about a place that is a
// system as a whole, which costs nothing to cross from or to.
using CrossingCost =
    std::function<double(std::size_t system, std::string_view from, std::string_view to)>;

// Whether a route may take a way, a lane or a link, seen from one of its ends: the system's index and
// the way (its jump point there, and the system and jump point it arrives at). An empty one takes every
// way.
using Takes = std::function<bool(std::size_t system, const Space::Exit &way)>;

struct Route
{
	// The lanes taken, in order, each seen from the end it is entered at; none for a route within
	// one system.
	std::vector<Space::Exit> jumps;

	// The lanes' transit times and the crossings between them.
	double seconds{0.0};
};

// The quickest route between two places, or nothing if no lanes join their systems. Its graph is
// the galaxy's jump points: a lane joins its two ends at its transit time, and within a system every
// jump point leads to every other at the crossing's cost, so a route that saves a jump by a long
// crossing is weighed against one that jumps twice. Without a crossing cost a route is the least
// transit time. A system's position in the galaxy says nothing of a lane's time or a crossing's, so
// the search has no estimate and is Dijkstra's. Throws std::invalid_argument for a system the galaxy
// does not have, and as FindPath does for a crossing that costs what is not a cost. The galaxy has to
// be resolved (Space::Resolve).
std::optional<Route> PlotRoute(
    const Space::Galaxy &galaxy, const Place &from, const Place &to, const CrossingCost &crossing = {});

// PlotRoute over the galaxy's lanes and the links joined in the registry between its systems' jump
// points (Jettison::Transit::Link), each as ExitThrough sees it, so a jump by one is of lane
// kJoinedLink; the links after the lanes, in entity order, so of two routes as quick the one by
// lanes. Its views are into the galaxy and the registry's links. Given what it takes, it goes over
// those ways alone: round a stargate pair that refuses a ship (L11), or along a journey's own route.
std::optional<Route> PlotRoute(
    const Space::Galaxy &galaxy, const entt::registry &links, const Place &from, const Place &to,
    const CrossingCost &crossing = {}, const Takes &takes = {});
} // namespace Manifest::Space
