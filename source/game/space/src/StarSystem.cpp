#include <manifest/space/StarSystem.h>

#include <cmath>
#include <format>
#include <limits>
#include <map>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <string>

#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>

#include <jettison/reflect/Reflect.h>
#include <jettison/serialise/Archive.h>

namespace Manifest::Space
{
namespace
{
[[noreturn]] void Refuse(const StarSystem &system, const Body &body, const std::string &what)
{
	throw Jettison::Serialise::FormatError(
	    "Star system '" + system.name + "': body '" + body.name + "' " + what);
}


bool NonNegative(double value)
{
	return std::isfinite(value) && value >= 0.0;
}
} // namespace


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
		    .Value<BodyKind::JumpPoint>("JumpPoint");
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
		RegisterType<StarSystem>("Space.StarSystem", Attribute::Moddable)
		    .Field<&StarSystem::name>("name", Attribute::Saved)
		    .Field<&StarSystem::bodies>("bodies", Attribute::Saved);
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
		if (!NonNegative(body.radius))
			Refuse(system, body, "has a negative radius");
		if (!NonNegative(body.gravitationalParameter))
			Refuse(system, body, "has a negative gravitational parameter");
		if (!NonNegative(orbit.semiMajorAxis))
			Refuse(system, body, "has a negative semi-major axis");
		if (!NonNegative(orbit.eccentricity) || orbit.eccentricity >= 1.0)
			Refuse(system, body, "has an eccentricity outside [0, 1): orbits on rails are ellipses");
		if (!still && !NonNegative(orbit.period))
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


StarSystem ReadStarSystem(std::string_view text)
{
	RegisterSystemTypes();
	auto system = Jettison::Serialise::YamlArchive::Read<StarSystem>(
	    text, Jettison::Serialise::FormatVersion{kStarSystemFormatVersion});
	Resolve(system);
	return system;
}


std::string WriteStarSystem(const StarSystem &system)
{
	RegisterSystemTypes();
	return Jettison::Serialise::YamlArchive::Write(
	    system, Jettison::Serialise::FormatVersion{kStarSystemFormatVersion});
}


std::vector<SystemPosition> EvaluateSystem(const StarSystem &system, double simSeconds)
{
	std::vector<SystemPosition> positions;
	positions.reserve(system.bodies.size());
	for (const Body &body : system.bodies)
	{
		const glm::dvec3 parent = body.parentIndex < 0
		                              ? glm::dvec3{0.0}
		                              : positions[static_cast<std::size_t>(body.parentIndex)].metres;
		positions.push_back({parent + Evaluate(body.orbit, simSeconds)});
	}
	return positions;
}


SystemPosition EvaluateBody(const StarSystem &system, std::size_t body, double simSeconds)
{
	// Summed from the primary down, as EvaluateSystem sums: the same additions in the same order,
	// so a body is at the same position to the bit whichever of the two placed it.
	std::vector<std::size_t> chain;
	for (int index = static_cast<int>(body); index >= 0;
	     index = system.bodies[static_cast<std::size_t>(index)].parentIndex)
		chain.push_back(static_cast<std::size_t>(index));
	glm::dvec3 position{0.0};
	for (const std::size_t link : std::views::reverse(chain))
		position = position + Evaluate(system.bodies[link].orbit, simSeconds);
	return {position};
}


glm::dquat JumpPointFacing(const StarSystem &system, std::size_t body, double simSeconds)
{
	if (body >= system.bodies.size() || system.bodies[body].kind != BodyKind::JumpPoint)
		throw std::invalid_argument{std::format(
		    "Celestial: body {} of '{}' is not a jump point, and has no facing", body, system.name)};

	// Only the bodies it looks at.
	const auto at = [&](std::size_t of) { return EvaluateBody(system, of, simSeconds).metres; };
	const glm::dvec3 from = at(body);

	std::optional<std::size_t> target;
	for (int parent = system.bodies[body].parentIndex; parent >= 0 && !target;
	     parent = system.bodies[static_cast<std::size_t>(parent)].parentIndex)
	{
		const BodyKind kind = system.bodies[static_cast<std::size_t>(parent)].kind;
		if (kind == BodyKind::Planet || kind == BodyKind::Moon)
			target = static_cast<std::size_t>(parent);
	}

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

	const glm::dvec3 ahead = glm::normalize(towards);
	const glm::dvec3 up =
	    std::abs(ahead.y) > 0.999999 ? glm::dvec3{1.0, 0.0, 0.0} : glm::dvec3{0.0, 1.0, 0.0};
	return glm::quatLookAtRH(ahead, up);
}


glm::dquat BodyOrientation(const StarSystem &system, std::size_t body, double simSeconds)
{
	return system.bodies.at(body).kind == BodyKind::JumpPoint
	           ? JumpPointFacing(system, body, simSeconds)
	           : Orientation(system.bodies[body].rotation, simSeconds);
}


double PresentationTime(double previousSimSeconds, double currentSimSeconds, double alpha)
{
	return previousSimSeconds + (currentSimSeconds - previousSimSeconds) * alpha;
}
} // namespace Manifest::Space
