#include <manifest/space/StarSystem.h>

#include <cmath>
#include <format>
#include <limits>
#include <map>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <string>
#include <utility>

#include <entt/entt.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>

#include <jettison/math/Vector.h>
#include <jettison/physics/Components.h>
#include <jettison/reflect/Reflect.h>
#include <jettison/serialise/Archive.h>
#include <jettison/sim/Snapshot.h>
#include <jettison/transit/Path.h>

namespace Manifest::Space
{
namespace
{
[[noreturn]] void Refuse(const StarSystem &system, const Body &body, const std::string &what)
{
	throw Jettison::Serialise::FormatError(
	    "Star system '" + system.name + "': body '" + body.name + "' " + what);
}

} // namespace


void StarSystems::Define(StarSystem system)
{
	const std::uint64_t id = Jettison::Sim::FrameId(system.name);
	if (m_systems.contains(id))
		throw std::invalid_argument{
		    std::format("Ai: star system '{}' is already defined", system.name)};
	m_systems.emplace(id, std::move(system));
}


const StarSystem *StarSystems::Find(std::uint64_t frame) const
{
	const auto found = m_systems.find(frame);
	return found == m_systems.end() ? nullptr : &found->second;
}


const StarSystem *StarSystems::Defined(std::uint64_t frame, const entt::registry &registry) const
{
	if (const StarSystem *pDefinition = Find(frame))
		return pDefinition;
	const GeneratedSystem *pGenerated = GeneratedOf(registry, frame);
	return pGenerated ? &pGenerated->system : nullptr;
}


const StarSystem *StarSystems::Find(std::uint64_t frame, const entt::registry &registry) const
{
	const StarSystem *pDefinition = Defined(frame, registry);
	if (!pDefinition)
		return nullptr;
	const GateSites *pSites = SitesOf(registry, frame);
	const std::vector<Body> sites = pSites ? pSites->sites : std::vector<Body>{};

	// A generated system is resolved here, as content resolves a defined one as it loads it.
	const bool generated = pDefinition != Find(frame);
	if (sites.empty() && !generated)
		return pDefinition;
	Grown &grown = m_grown[frame];
	if (grown.system.bodies.empty() || grown.sites != sites || grown.definition != *pDefinition)
		grown = {sites, *pDefinition, WithSites(*pDefinition, sites)};
	return &grown.system;
}


const GateSites *SitesOf(const entt::registry &registry, std::uint64_t frame)
{
	if (!registry.storage<GateSites>())
		return nullptr;
	for (const auto [holder, held, sites] :
	     registry.view<const Jettison::Physics::RunTimeFrame, const GateSites>().each())
		if (held.frame == frame)
			return &sites;
	return nullptr;
}


const GeneratedSystem *GeneratedOf(const entt::registry &registry, std::uint64_t frame)
{
	if (!registry.storage<GeneratedSystem>())
		return nullptr;
	for (const auto [holder, held, generated] :
	     registry.view<const Jettison::Physics::RunTimeFrame, const GeneratedSystem>().each())
		if (held.frame == frame)
			return &generated;
	return nullptr;
}


StarSystem WithSites(const StarSystem &definition, const std::vector<Body> &sites)
{
	StarSystem system = definition;
	for (const Body &site : sites)
	{
		if (site.kind != BodyKind::JumpPoint)
			throw std::invalid_argument{std::format(
			    "Space: gate site '{}' of '{}' is no jump point", site.name, definition.name)};
		system.bodies.push_back(site);
	}
	try
	{
		Resolve(system);
	}
	catch (const Jettison::Serialise::FormatError &error)
	{
		throw std::invalid_argument{error.what()};
	}
	return system;
}


const Body *FindBody(
    const StarSystem &definition, const entt::registry &registry, std::string_view name)
{
	if (const int found = definition.Find(name); found >= 0)
		return &definition.bodies[static_cast<std::size_t>(found)];
	const GateSites *pSites = SitesOf(registry, Jettison::Sim::FrameId(definition.name));
	if (!pSites)
		return nullptr;
	const auto site = std::ranges::find(pSites->sites, name, &Body::name);
	return site == pSites->sites.end() ? nullptr : &*site;
}


void RegisterSystemTypes()
{
	static const bool registered = []
	{
		using namespace Jettison::Reflect;
		RegisterEnum<BodyKind>("Space.BodyKind")
		    .Value<BodyKind::Star>("Star")
		    .Value<BodyKind::Planet>("Planet")
		    .Value<BodyKind::Moon>("Moon")
		    .Value<BodyKind::Station>("Station")
		    .Value<BodyKind::JumpPoint>("JumpPoint")
		    .ExpectCount(kBodyKindCount);
		RegisterType<OrbitalElements>("Space.OrbitalElements")
		    .Field<&OrbitalElements::semiMajorAxis>("semiMajorAxis", Attribute::Saved)
		    .Field<&OrbitalElements::eccentricity>("eccentricity", Attribute::Saved)
		    .Field<&OrbitalElements::inclination>("inclination", Attribute::Saved)
		    .Field<&OrbitalElements::longitudeOfAscendingNode>(
		        "longitudeOfAscendingNode", Attribute::Saved)
		    .Field<&OrbitalElements::argumentOfPeriapsis>("argumentOfPeriapsis", Attribute::Saved)
		    .Field<&OrbitalElements::meanAnomalyAtEpoch>("meanAnomalyAtEpoch", Attribute::Saved)
		    .Field<&OrbitalElements::period>("period", Attribute::Saved);
		RegisterType<Rotation>("Space.Rotation")
		    .Field<&Rotation::period>("period", Attribute::Saved)
		    .Field<&Rotation::axialTilt>("axialTilt", Attribute::Saved)
		    .Field<&Rotation::angleAtEpoch>("angleAtEpoch", Attribute::Saved);
		RegisterType<Body>("Space.Body")
		    .Field<&Body::name>("name", Attribute::Saved)
		    .Field<&Body::kind>("kind", Attribute::Saved)
		    .Field<&Body::parent>("parent", Attribute::Saved)
		    .Field<&Body::orbit>("orbit", Attribute::Saved)
		    .Field<&Body::rotation>("rotation", Attribute::Saved)
		    .Field<&Body::radius>("radius", Attribute::Saved)
		    .Field<&Body::gravitationalParameter>("gravitationalParameter", Attribute::Saved)
		    .Field<&Body::layout>("layout", Attribute::Saved);
		RegisterType<StarSystem>("Space.StarSystem")
		    .Field<&StarSystem::name>("name", Attribute::Saved)
		    .Field<&StarSystem::bodies>("bodies", Attribute::Saved);
		RegisterType<GateSites>("Space.GateSites").Field<&GateSites::sites>("sites", Attribute::Saved);
		RegisterType<GeneratedSystem>("Space.GeneratedSystem")
		    .Field<&GeneratedSystem::system>("system", Attribute::Saved)
		    .Field<&GeneratedSystem::position>("position", Attribute::Saved);
		return true;
	}();
	(void)registered;
}


int StarSystem::Find(std::string_view bodyName) const
{
	for (std::size_t index = 0; index < bodies.size(); ++index)
		if (bodies[index].name == bodyName)
			return static_cast<int>(index);
	return -1;
}


void Resolve(StarSystem &system)
{
	if (system.bodies.empty())
		throw Jettison::Serialise::FormatError("Star system '" + system.name + "' has no bodies");

	// Ordered, so the first duplicate reported is the same one on every run.
	std::map<std::string, int, std::less<>> indices;
	for (std::size_t index = 0; index < system.bodies.size(); ++index)
	{
		Body &body = system.bodies[index];
		if (body.name.empty())
			throw Jettison::Serialise::FormatError(
			    "Star system '" + system.name + "': body " + std::to_string(index) + " has no name");
		if (!indices.emplace(body.name, static_cast<int>(index)).second)
			Refuse(system, body, "is listed twice");

		if (index == 0)
		{
			if (!body.parent.empty())
				Refuse(
				    system, body,
				    "is the primary, listed first, and cannot orbit '" + body.parent + "'");
			if (body.orbit.semiMajorAxis != 0.0)
				Refuse(system, body, "is the primary, at the origin, and cannot have an orbit");
			body.parentIndex = -1;
		}
		else
		{
			if (body.parent.empty())
				Refuse(system, body, "names no parent; only the first body is the primary");
			const auto parent = indices.find(body.parent);
			if (parent == indices.end() || parent->second == static_cast<int>(index))
				Refuse(system, body, "orbits '" + body.parent + "', which is not listed before it");
			body.parentIndex = parent->second;
		}

		if (!body.layout.empty() && body.kind != BodyKind::Station)
			Refuse(system, body, "names a layout, which only a station is built to");
		OrbitalElements &orbit = body.orbit;

		// A gate holds still over its planet where its orbit's epoch puts it, an orbit that never
		// turns, so how far it is from the planet's stations changes through their day.
		const bool still =
		    body.kind == BodyKind::JumpPoint && body.parentIndex >= 0 &&
		    (system.bodies[static_cast<std::size_t>(body.parentIndex)].kind == BodyKind::Planet ||
		     system.bodies[static_cast<std::size_t>(body.parentIndex)].kind == BodyKind::Moon);
		if (still)
			orbit.period = std::numeric_limits<double>::infinity();
		if (!Jettison::Math::FiniteNonNegative(body.radius))
			Refuse(system, body, "has a negative radius");
		if (!Jettison::Math::FiniteNonNegative(body.gravitationalParameter))
			Refuse(system, body, "has a negative gravitational parameter");
		if (!Jettison::Math::FiniteNonNegative(orbit.semiMajorAxis))
			Refuse(system, body, "has a negative semi-major axis");
		if (!Jettison::Math::FiniteNonNegative(orbit.eccentricity) || orbit.eccentricity >= 1.0)
			Refuse(system, body, "has an eccentricity outside [0, 1): orbits on rails are ellipses");
		if (!still && !Jettison::Math::FiniteNonNegative(orbit.period))
			Refuse(system, body, "has a negative period");
		if (!std::isfinite(body.rotation.period))
			Refuse(system, body, "has a rotation period that is not a number");

		if (orbit.semiMajorAxis > 0.0 && orbit.period == 0.0)
		{
			const Body &parent = system.bodies[static_cast<std::size_t>(body.parentIndex)];
			if (parent.gravitationalParameter <= 0.0)
				Refuse(
				    system, body,
				    "gives no period, and its parent '" + parent.name +
				        "' no gravitational parameter to derive one from");
			orbit.period = PeriodFor(orbit.semiMajorAxis, parent.gravitationalParameter);
		}
	}
}


std::vector<glm::dvec3> EvaluateSystem(const StarSystem &system, double simSeconds)
{
	std::vector<glm::dvec3> positions;
	positions.reserve(system.bodies.size());
	for (const Body &body : system.bodies)
	{
		const glm::dvec3 parent = body.parentIndex < 0
		                              ? glm::dvec3{0.0}
		                              : positions[static_cast<std::size_t>(body.parentIndex)];
		positions.push_back({parent + Evaluate(body.orbit, simSeconds)});
	}
	return positions;
}


std::vector<std::size_t> Ancestors(const StarSystem &system, std::size_t body)
{
	std::vector<std::size_t> chain;
	for (int at = static_cast<int>(body); at >= 0;
	     at = system.bodies[static_cast<std::size_t>(at)].parentIndex)
		chain.push_back(static_cast<std::size_t>(at));
	return chain;
}


glm::dvec3 EvaluateBody(const StarSystem &system, std::size_t body, double simSeconds)
{
	// Summed from the primary down, as EvaluateSystem sums: the same additions in the same order,
	// so a body is at the same position to the bit whichever of the two placed it.
	glm::dvec3 position{0.0};
	for (const std::size_t link : std::views::reverse(Ancestors(system, body)))
		position = position + Evaluate(system.bodies[link].orbit, simSeconds);
	return position;
}


std::size_t ArrivalFrame(const StarSystem &system, std::size_t body)
{
	const Body &target = system.bodies[body];
	if (target.kind != BodyKind::JumpPoint || target.parentIndex < 0)
		return body;
	const auto parent = static_cast<std::size_t>(target.parentIndex);
	return system.bodies[parent].kind == BodyKind::Station ? parent : body;
}


glm::dquat JumpPointFacing(const StarSystem &system, std::size_t body, double simSeconds)
{
	// Only the bodies it looks at.
	return JumpPointFacing(
	    system, body, simSeconds, [&](std::size_t of) { return EvaluateBody(system, of, simSeconds); });
}


glm::dquat JumpPointFacing(
    const StarSystem &system, std::size_t body, double simSeconds, const PositionOf &positionOf)
{
	if (body >= system.bodies.size() || system.bodies[body].kind != BodyKind::JumpPoint)
		throw std::invalid_argument{std::format(
		    "Celestial: body {} of '{}' is not a jump point, and has no facing", body, system.name)};
	const PositionOf &at = positionOf;
	const glm::dvec3 from = at(body);

	std::optional<std::size_t> target;
	for (const std::size_t parent : Ancestors(system, body) | std::views::drop(1))
		if (const BodyKind kind = system.bodies[parent].kind;
		    !target && (kind == BodyKind::Planet || kind == BodyKind::Moon))
			target = parent;

	// The nearest of a kind, the first listed of two as near.
	for (const BodyKind kind : {BodyKind::Planet, BodyKind::Station})
	{
		if (target)
			break;
		double nearest = std::numeric_limits<double>::infinity();
		for (std::size_t other = 0; other < system.bodies.size(); ++other)
		{
			if (system.bodies[other].kind != kind)
				continue;
			if (const double distance = glm::length(at(other) - from); distance < nearest)
			{
				nearest = distance;
				target = other;
			}
		}
	}

	// Towards its own planet by its place over it, which is still, so the gate never turns.
	const bool overhead = target && static_cast<int>(*target) == system.bodies[body].parentIndex;
	const glm::dvec3 towards = overhead ? -Evaluate(system.bodies[body].orbit, simSeconds)
	                           : target ? at(*target) - from
	                                    : glm::dvec3{0.0};
	if (towards == glm::dvec3{0.0})
		return Orientation(system.bodies[body].rotation, simSeconds);

	return Jettison::Transit::Facing(glm::normalize(towards));
}


glm::dquat BodyOrientation(const StarSystem &system, std::size_t body, double simSeconds)
{
	return system.bodies.at(body).kind == BodyKind::JumpPoint
	           ? JumpPointFacing(system, body, simSeconds)
	           : Orientation(system.bodies[body].rotation, simSeconds);
}


glm::dquat BodyOrientation(
    const StarSystem &system, std::size_t body, double simSeconds, const PositionOf &positionOf)
{
	return system.bodies.at(body).kind == BodyKind::JumpPoint
	           ? JumpPointFacing(system, body, simSeconds, positionOf)
	           : Orientation(system.bodies[body].rotation, simSeconds);
}
} // namespace Manifest::Space
