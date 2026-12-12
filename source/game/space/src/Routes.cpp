#include <manifest/space/Routes.h>

#include <jettison/ai/Pathfinding.h>
#include <jettison/sim/Order.h>
#include <jettison/sim/Snapshot.h>
#include <jettison/transit/Link.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <memory>
#include <stdexcept>
#include <utility>

namespace Manifest::Space
{
using Jettison::Ai::FindPath;
using Jettison::Ai::Graph;
using Jettison::Ai::Join;
using Jettison::Ai::NodeId;
using Jettison::Ai::Path;


namespace
{
// A way between two jump points a route may take, seen from its first end, in the system given: a lane
// of the galaxy's, or a link joined in the registry.
struct Way
{
	std::size_t system{0};
	Space::Exit exit;
};


// The galaxy's lanes in its order, then the links between its systems' jump points in entity order.
std::vector<Way> WaysOf(const Space::Galaxy &galaxy, const entt::registry *pLinks, const Takes &takes)
{
	std::vector<Way> ways;
	const auto take = [&](Way way)
	{
		if (!takes || takes(way.system, way.exit))
			ways.push_back(std::move(way));
	};
	for (std::size_t lane = 0; lane < galaxy.lanes.size(); ++lane)
	{
		const Space::JumpLane &edge = galaxy.lanes[lane];
		take(
		    {edge.a.systemIndex,
		     {lane, edge.a.jumpPoint, edge.b.systemIndex, edge.b.jumpPoint, edge.transitSeconds,
		      edge.toll}});
	}
	if (!pLinks)
		return ways;
	for (const entt::entity entity : Jettison::Sim::InEntityOrder<Jettison::Transit::Link>(*pLinks))
	{
		const Jettison::Transit::Place &a = pLinks->get<const Jettison::Transit::Link>(entity).a;
		const auto system = std::ranges::find(
		    galaxy.systems, a.frame,
		    [](const Space::GalaxySystem &each) { return Jettison::Sim::FrameId(each.name); });
		if (system == galaxy.systems.end())
			continue;
		const auto index = static_cast<std::size_t>(system - galaxy.systems.begin());
		const std::optional<Space::Exit> exit = Space::ExitThrough(galaxy, *pLinks, index, a.name);
		if (exit && exit->lane == Space::kJoinedLink)
			take({index, *exit});
	}
	return ways;
}


std::optional<Route> Plot(
    const Space::Galaxy &galaxy, const entt::registry *pLinks, const Place &from, const Place &to,
    const CrossingCost &crossing, const Takes &takes)
{
	const std::size_t systems = galaxy.systems.size();
	if (from.system >= systems || to.system >= systems)
		throw std::invalid_argument{std::format(
		    "Ai: a route from system {} to system {} in a galaxy of {} systems", from.system, to.system,
		    systems)};

	// Node 0 is where the route starts and node 1 where it ends; each way's two ends follow.
	constexpr NodeId kFrom = 0;
	constexpr NodeId kTo = 1;
	const std::vector<Way> ways = WaysOf(galaxy, pLinks, takes);
	const auto end = [](std::size_t way, bool b) { return static_cast<NodeId>(2 + (2 * way) + b); };
	const auto endOf = [&](NodeId node) -> std::pair<std::size_t, std::string_view>
	{
		const Way &way = ways[(node - 2) / 2];
		return (node - 2) % 2 == 0 ? std::pair{way.system, way.exit.jumpPoint}
		                           : std::pair{way.exit.destination, way.exit.arrival};
	};
	const auto cost = [&](std::size_t system, std::string_view a, std::string_view b)
	{ return !crossing || a.empty() || b.empty() || a == b ? 0.0 : crossing(system, a, b); };

	Graph graph;
	graph.adjacency.resize(2 + (2 * ways.size()));
	std::vector<std::vector<NodeId>> ends(systems);
	for (std::size_t way = 0; way < ways.size(); ++way)
	{
		Join(graph, end(way, false), end(way, true), ways[way].exit.transitSeconds);
		ends[ways[way].system].push_back(end(way, false));
		ends[ways[way].exit.destination].push_back(end(way, true));
	}
	for (std::size_t system = 0; system < systems; ++system)
		for (const NodeId a : ends[system])
			for (const NodeId b : ends[system])
				if (a != b)
					graph.adjacency[a].push_back({b, cost(system, endOf(a).second, endOf(b).second)});
	for (const NodeId a : ends[from.system])
		graph.adjacency[kFrom].push_back({a, cost(from.system, from.body, endOf(a).second)});
	for (const NodeId b : ends[to.system])
		graph.adjacency[b].push_back({kTo, cost(to.system, endOf(b).second, to.body)});
	if (from.system == to.system)
		graph.adjacency[kFrom].push_back({kTo, cost(from.system, from.body, to.body)});

	const std::optional<Path> path = FindPath(graph, kFrom, kTo);
	if (!path)
		return std::nullopt;
	Route route{{}, path->cost};
	for (std::size_t step = 1; step < path->nodes.size(); ++step)
	{
		const NodeId a = path->nodes[step - 1];
		const NodeId b = path->nodes[step];
		if (a < 2 || b < 2 || (a - 2) / 2 != (b - 2) / 2)
			continue;
		const Space::Exit &exit = ways[(a - 2) / 2].exit;
		route.jumps.push_back(
		    {exit.lane, endOf(a).second, endOf(b).first, endOf(b).second, exit.transitSeconds,
		     exit.toll});
	}
	return route;
}
} // namespace


std::optional<Route> PlotRoute(
    const Space::Galaxy &galaxy, const Place &from, const Place &to, const CrossingCost &crossing)
{
	return Plot(galaxy, nullptr, from, to, crossing, {});
}


std::optional<Route> PlotRoute(
    const Space::Galaxy &galaxy, const entt::registry &links, const Place &from, const Place &to,
    const CrossingCost &crossing, const Takes &takes)
{
	return Plot(galaxy, &links, from, to, crossing, takes);
}
} // namespace Manifest::Space
