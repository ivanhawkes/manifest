#include <manifest/space/Galaxy.h>

#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>
#include <map>
#include <string>
#include <utility>

#include <jettison/math/Vector.h>
#include <jettison/serialise/Archive.h>
#include <jettison/sim/Snapshot.h>
#include <jettison/transit/Link.h>
#include <manifest/space/StarSystem.h>

namespace Manifest::Space
{
namespace
{
[[noreturn]] void Refuse(const Galaxy &galaxy, const std::string &what)
{
	throw Jettison::Serialise::FormatError("Galaxy '" + galaxy.name + "': " + what);
}


std::string Describe(const JumpLane &lane, std::size_t index)
{
	return "lane " + std::to_string(index) + " ('" + lane.a.system + "' to '" + lane.b.system + "')";
}


Exit ExitOf(const Galaxy &galaxy, std::size_t lane, bool fromA)
{
	const JumpLane &edge = galaxy.lanes[lane];
	const LaneEnd &here = fromA ? edge.a : edge.b;
	const LaneEnd &there = fromA ? edge.b : edge.a;
	return {lane, here.jumpPoint, there.systemIndex, there.jumpPoint, edge.transitSeconds, edge.toll};
}
} // namespace


int Galaxy::Find(std::string_view systemName) const
{
	for (std::size_t index = 0; index < systems.size(); ++index)
		if (systems[index].name == systemName)
			return static_cast<int>(index);
	return -1;
}


void Resolve(Galaxy &galaxy)
{
	if (galaxy.systems.empty())
		Refuse(galaxy, "lists no systems");

	// Ordered, so the first duplicate reported is the same one on every run.
	std::map<std::string, std::size_t, std::less<>> indices;
	for (std::size_t index = 0; index < galaxy.systems.size(); ++index)
	{
		const GalaxySystem &system = galaxy.systems[index];
		if (system.name.empty())
			Refuse(galaxy, "system " + std::to_string(index) + " has no name");
		if (!indices.emplace(system.name, index).second)
			Refuse(galaxy, "system '" + system.name + "' is listed twice");
		if (!Jettison::Math::IsFinite(system.position))
			Refuse(galaxy, "system '" + system.name + "' is nowhere");
	}
	if (galaxy.tollPerLightYear < 0)
		Refuse(galaxy, "has a negative toll per light year");
	if (galaxy.tollPerAu < 0)
		Refuse(galaxy, "has a negative toll per astronomical unit");
	if (!std::isfinite(galaxy.secondsPerAu) || galaxy.secondsPerAu < 0.0)
		Refuse(galaxy, "has a negative transit time per astronomical unit");

	std::map<std::pair<std::string, std::string>, std::size_t> ends;
	for (std::size_t index = 0; index < galaxy.lanes.size(); ++index)
	{
		JumpLane &lane = galaxy.lanes[index];
		for (LaneEnd *end : {&lane.a, &lane.b})
		{
			const auto system = indices.find(end->system);
			if (system == indices.end())
				Refuse(
				    galaxy, Describe(lane, index) + " ends in '" + end->system +
				                "', which the galaxy does not list");
			end->systemIndex = system->second;
			if (end->jumpPoint.empty())
				Refuse(galaxy, Describe(lane, index) + " names no jump point in '" + end->system + "'");
			if (const auto [at, added] = ends.emplace(std::pair{end->system, end->jumpPoint}, index);
			    !added)
				Refuse(
				    galaxy, "jump point '" + end->jumpPoint + "' in '" + end->system +
				                "' is an end of lane " + std::to_string(at->second) + " and of " +
				                Describe(lane, index) + "; a jump point leads one way");
		}
		if (lane.a.systemIndex == lane.b.systemIndex && !(galaxy.secondsPerAu > 0.0))
			Refuse(galaxy, Describe(lane, index) + " joins a system to itself");
		if (!std::isfinite(lane.transitSeconds) || lane.transitSeconds < 0.0)
			Refuse(galaxy, Describe(lane, index) + " has a negative transit time");
		lane.toll = std::llround(
		    LightYears(galaxy, lane.a.systemIndex, lane.b.systemIndex) *
		    static_cast<double>(galaxy.tollPerLightYear));
	}
}


Passage PassageWithin(const Galaxy &galaxy, double metres)
{
	const double au = metres / kMetresPerAu;
	return {au * galaxy.secondsPerAu, std::llround(au * static_cast<double>(galaxy.tollPerAu))};
}


Passage PassageOf(const Galaxy &galaxy, const JumpLane &lane, double metres)
{
	if (lane.a.systemIndex != lane.b.systemIndex)
		return {lane.transitSeconds, lane.toll};
	return PassageWithin(galaxy, metres);
}


Passage PassageOf(const Galaxy &galaxy, const Exit &exit, std::size_t system, double metres)
{
	return exit.destination == system ? PassageWithin(galaxy, metres)
	                                  : Passage{exit.transitSeconds, exit.toll};
}


void CheckJumpPoints(const Galaxy &galaxy, std::size_t system, const StarSystem &starSystem)
{
	const GalaxySystem &entry = galaxy.systems.at(system);
	if (starSystem.name != entry.name)
		Refuse(
		    galaxy, "system '" + entry.name + "' is given the system named '" + starSystem.name + "'");
	for (const Exit &exit : Exits(galaxy, system))
	{
		const int body = starSystem.Find(exit.jumpPoint);
		if (body < 0)
			Refuse(
			    galaxy, Describe(galaxy.lanes[exit.lane], exit.lane) + " leaves '" + entry.name +
			                "' through '" + std::string{exit.jumpPoint} +
			                "', which the system does not have");
		if (starSystem.bodies[static_cast<std::size_t>(body)].kind != BodyKind::JumpPoint)
			Refuse(
			    galaxy, Describe(galaxy.lanes[exit.lane], exit.lane) + " leaves '" + entry.name +
			                "' through '" + std::string{exit.jumpPoint} +
			                "', which is not a jump point");
	}
}


std::vector<Exit> Exits(const Galaxy &galaxy, std::size_t system)
{
	std::vector<Exit> exits;
	for (std::size_t lane = 0; lane < galaxy.lanes.size(); ++lane)
	{
		// Both ends of a moongates' lane are here.
		if (galaxy.lanes[lane].a.systemIndex == system)
			exits.push_back(ExitOf(galaxy, lane, true));
		if (galaxy.lanes[lane].b.systemIndex == system)
			exits.push_back(ExitOf(galaxy, lane, false));
	}
	return exits;
}


std::optional<Exit> ExitThrough(const Galaxy &galaxy, std::size_t system, std::string_view jumpPoint)
{
	for (std::size_t lane = 0; lane < galaxy.lanes.size(); ++lane)
		for (const bool fromA : {true, false})
			if (const LaneEnd &end = fromA ? galaxy.lanes[lane].a : galaxy.lanes[lane].b;
			    end.systemIndex == system && end.jumpPoint == jumpPoint)
				return ExitOf(galaxy, lane, fromA);
	return std::nullopt;
}


std::optional<Exit> ExitThrough(
    const Galaxy &galaxy, const entt::registry &links, std::size_t system, std::string_view jumpPoint)
{
	if (std::optional<Exit> lane = ExitThrough(galaxy, system, jumpPoint))
		return lane;
	const std::uint64_t frame = Jettison::Sim::FrameId(galaxy.systems[system].name);
	const std::optional<Jettison::Transit::Hop> hop =
	    Jettison::Transit::Through(links, {frame, std::string{jumpPoint}});
	if (!hop)
		return std::nullopt;
	const auto there = std::ranges::find(
	    galaxy.systems, hop->to.frame,
	    [](const GalaxySystem &each) { return Jettison::Sim::FrameId(each.name); });
	if (there == galaxy.systems.end())
		return std::nullopt;

	// The far end as the registry holds it, for the view.
	const auto &link = links.get<const Jettison::Transit::Link>(hop->link);
	const Jettison::Transit::Place &far = link.a == hop->from ? link.b : link.a;
	const auto destination = static_cast<std::size_t>(there - galaxy.systems.begin());

	// A link within the system, a moongates', is priced by the AU its seconds stand for, at the usual
	// distance it was joined at.
	const double usualAu = galaxy.secondsPerAu > 0.0 ? link.seconds / galaxy.secondsPerAu : 0.0;
	return Exit{
	    kJoinedLink,
	    jumpPoint,
	    destination,
	    far.name,
	    link.seconds,
	    destination == system ? std::llround(usualAu * static_cast<double>(galaxy.tollPerAu))
	                          : std::llround(
	                                LightYears(galaxy, system, destination) *
	                                static_cast<double>(galaxy.tollPerLightYear))};
}


double LightYears(const Galaxy &galaxy, std::size_t a, std::size_t b)
{
	return glm::distance(galaxy.systems[a].position, galaxy.systems[b].position);
}
} // namespace Manifest::Space
