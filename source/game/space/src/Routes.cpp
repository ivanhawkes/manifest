#include <manifest/space/Routes.h>

#include <jettison/ai/Pathfinding.h>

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
using Jettison::Ai::NodeId;
using Jettison::Ai::Path;

namespace
{
void Join(Graph &graph, NodeId a, NodeId b, double cost)
{
	graph.adjacency[a].push_back({b, cost});
	graph.adjacency[b].push_back({a, cost});
}
} // namespace


std::optional<Route> PlotRoute(
    const Space::Galaxy &galaxy, const Place &from, const Place &to, const CrossingCost &crossing)
{
	const std::size_t systems = galaxy.systems.size();
	if (from.system >= systems || to.system >= systems)
		throw std::invalid_argument{std::format(
		    "Ai: a route from system {} to system {} in a galaxy of {} systems", from.system, to.system,
		    systems)};

	// Node 0 is where the route starts and node 1 where it ends; each lane's two ends follow.
	constexpr NodeId kFrom = 0;
	constexpr NodeId kTo = 1;
	const auto end = [](std::size_t lane, bool b) { return static_cast<NodeId>(2 + (2 * lane) + b); };
	const auto endOf = [&](NodeId node) -> const Space::LaneEnd &
	{
		const Space::JumpLane &lane = galaxy.lanes[(node - 2) / 2];
		return (node - 2) % 2 == 0 ? lane.a : lane.b;
	};
	const auto cost = [&](std::size_t system, std::string_view a, std::string_view b)
	{ return !crossing || a.empty() || b.empty() || a == b ? 0.0 : crossing(system, a, b); };

	Graph graph;
	graph.adjacency.resize(2 + (2 * galaxy.lanes.size()));
	std::vector<std::vector<NodeId>> ends(systems);
	for (std::size_t lane = 0; lane < galaxy.lanes.size(); ++lane)
	{
		Join(graph, end(lane, false), end(lane, true), galaxy.lanes[lane].transitSeconds);
		ends[galaxy.lanes[lane].a.systemIndex].push_back(end(lane, false));
		ends[galaxy.lanes[lane].b.systemIndex].push_back(end(lane, true));
	}
	for (std::size_t system = 0; system < systems; ++system)
		for (const NodeId a : ends[system])
			for (const NodeId b : ends[system])
				if (a != b)
					graph.adjacency[a].push_back(
					    {b, cost(system, endOf(a).jumpPoint, endOf(b).jumpPoint)});
	for (const NodeId a : ends[from.system])
		graph.adjacency[kFrom].push_back({a, cost(from.system, from.body, endOf(a).jumpPoint)});
	for (const NodeId b : ends[to.system])
		graph.adjacency[b].push_back({kTo, cost(to.system, endOf(b).jumpPoint, to.body)});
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
		const std::size_t lane = (a - 2) / 2;
		route.jumps.push_back(
		    {lane, endOf(a).jumpPoint, endOf(b).systemIndex, endOf(b).jumpPoint,
		     galaxy.lanes[lane].transitSeconds, galaxy.lanes[lane].toll});
	}
	return route;
}
} // namespace Manifest::Space
