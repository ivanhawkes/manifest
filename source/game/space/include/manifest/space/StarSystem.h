#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include <entt/entity/fwd.hpp>

#include <manifest/space/Orbit.h>

namespace Manifest::Space
{
// One star system as data: the bodies in their orbital hierarchy, the stations, the jump points.
// The jump-lane graph between systems is the galaxy (Galaxy.h).
enum class BodyKind
{
	Star,
	Planet,
	Moon,
	Station,
	JumpPoint
};

// Each enumeration's count, raised with each enumerator added: its registration refuses fewer names
// (Reflect's ExpectCount).
inline constexpr std::size_t kBodyKindCount = 5;

struct Body
{
	std::string name;
	BodyKind kind{BodyKind::Planet};

	// The name of the body this one orbits, listed before it; empty for the primary, which sits
	// at the system frame's origin.
	std::string parent;
	OrbitalElements orbit;
	Rotation rotation;
	double radius{0.0};

	// GM, in m^3/s^2: what a child's period is derived from when its data leaves it out. Zero
	// for a body nothing orbits.
	double gravitationalParameter{0.0};

	// A station's layout, by definition name (Jettison::Dock::PlatformLayout): its decks, piers and
	// berths. Empty for a station built to none, and for every other kind of body.
	std::string layout;

	// Runtime: the parent's index in StarSystem::bodies, or -1 for the primary. Filled in by
	// Resolve, not written to the system file.
	int parentIndex{-1};

	bool operator==(const Body &) const = default;
};

struct StarSystem
{
	std::string name;
	std::vector<Body> bodies;

	// The index of the body of that name, or -1.
	int Find(std::string_view bodyName) const;

	bool operator==(const StarSystem &) const = default;
};

// The star systems a service is given, each by its frame (Jettison::Sim::FrameId of its name); ordered,
// so a walk of them is the same on every run.
class StarSystems
{
  public:
	// Throws std::invalid_argument for a system already defined.
	void Define(StarSystem system);

	// The system of that frame, or null.
	const StarSystem *Find(std::uint64_t frame) const;

	// The definition of the system of that frame: the one defined, or else the one generated in the
	// registry while the world runs (GeneratedSystem, L12); or null.
	const StarSystem *Defined(std::uint64_t frame, const entt::registry &registry) const;

	// The system of that frame as the world has it now: its definition (Defined) with the gate sites
	// added to it in the registry (GateSites), resolved, made again only as they change; or null.
	const StarSystem *Find(std::uint64_t frame, const entt::registry &registry) const;

  private:
	// A system with its sites, and the sites and definition it was made from.
	struct Grown
	{
		std::vector<Body> sites;
		StarSystem definition;
		StarSystem system;
	};

	std::map<std::uint64_t, StarSystem> m_systems;
	mutable std::map<std::uint64_t, Grown> m_grown;
};

// The jump points added to a star system while the world runs (L11), each the gate site an expedition's
// carrier made as it arrived, in the order they were added: on the entity holding the system's frame as
// a Jettison::Physics::RunTimeFrame, whose model is the system's definition with these after its bodies
// (AttachGateSites, StarSystemFrame.h). Registered with Reflect, every field Saved, by
// RegisterSystemTypes.
struct GateSites
{
	std::vector<Body> sites;

	bool operator==(const GateSites &) const = default;
};

// The gate sites added in the registry to the system of that frame, or null for none.
const GateSites *SitesOf(const entt::registry &registry, std::uint64_t frame);

// A star system the world generated while it ran (L12): its definition, as a system file gives one,
// and where it is in the galaxy, in light years, as a galaxy's systems are. On the entity holding its
// frame as a Jettison::Physics::RunTimeFrame, with its GateSites if any are added to it, whose model is
// the definition with them after its bodies (AttachGateSites, StarSystemFrame.h). Registered with
// Reflect, every field Saved, by RegisterSystemTypes.
struct GeneratedSystem
{
	StarSystem system;
	glm::dvec3 position{0.0};

	bool operator==(const GeneratedSystem &) const = default;
};

// The system generated in the registry of that frame, or null for none.
const GeneratedSystem *GeneratedOf(const entt::registry &registry, std::uint64_t frame);

// The definition with the sites after its bodies, resolved (Resolve). Throws std::invalid_argument for
// a site that is no jump point, or one the system's rules refuse: a name it has, a parent it has not.
StarSystem WithSites(const StarSystem &definition, const std::vector<Body> &sites);

// The body of that name in the system's definition, or else the gate site of that name added to it in
// the registry; null for neither.
const Body *FindBody(
    const StarSystem &definition, const entt::registry &registry, std::string_view name);

// Registers BodyKind, OrbitalElements, Rotation, Body, StarSystem, GateSites and GeneratedSystem with
// Reflect. Idempotent.
void RegisterSystemTypes();

inline constexpr std::uint32_t kStarSystemFormatVersion = 1;

// Checks the hierarchy and fills in what data may leave out, in one place that the reader and a
// system built in code both go through: each parent named and listed before its child, one
// primary and it first, names unique and not empty, eccentricities in [0, 1), radii and periods
// not negative, and each period left at zero derived from the parent's gravitational parameter. A jump
// point over a planet or moon is given an infinite one: it holds still over it.
// Throws Jettison::Serialise::FormatError naming the system and the body.
void Resolve(StarSystem &system);

// The body and each body it orbits, out to the primary. The system must have been resolved.
std::vector<std::size_t> Ancestors(const StarSystem &system, std::size_t body);

// Every body's system-frame position at a simulation time, in the order of StarSystem::bodies,
// which is parents before children. The system must have been resolved.
std::vector<glm::dvec3> EvaluateSystem(const StarSystem &system, double simSeconds);

// One body's system-frame position, walking up to the primary: for a presentation that shows a
// few bodies of a large system.
glm::dvec3 EvaluateBody(const StarSystem &system, std::size_t body, double simSeconds);

// The body, by index, whose local frame a jump point's ring is in and a ship come to a body by a cruise
// or a lane: for a jump point that keeps station by a station, the station, so a ship flies between the
// two, and any other body itself. The system has to be resolved.
std::size_t ArrivalFrame(const StarSystem &system, std::size_t body);

// Which way a jump point faces at a simulation time: the orientation whose -Z looks at what a ship
// coming out of it should see first, and whose +Y is as near the system's +Y as that allows (+X when
// the two are the same line). That is the planet or moon it orbits, however far up its parents; or
// else the planet nearest it; or else the station nearest it; or, in a system of none, its own
// spin. A gate is placed beyond its station from the planet, so the station is in front of the
// planet seen from it. A gate's ring, drawn by the game, and a ship leaving a lane (space/Lanes.h)
// both face this way. Throws
// std::invalid_argument for a body that is not a jump point; the system has to be resolved.
glm::dquat JumpPointFacing(const StarSystem &system, std::size_t body, double simSeconds);

// A body's system-frame position at the time asked about, by its index: EvaluateBody's, or a
// caller's own placing of the same positions to the bit, kept for the bodies it asks about again.
using PositionOf = std::function<glm::dvec3(std::size_t)>;

// JumpPointFacing, the bodies it looks at placed by positionOf.
glm::dquat JumpPointFacing(
    const StarSystem &system, std::size_t body, double simSeconds, const PositionOf &positionOf);

// Which way a body is turned at a simulation time: a jump point the way it faces (JumpPointFacing),
// and every other body as it spins (Orientation). What an entity on a body's rails turns with, so a
// gate's ring (space/Gates.h) faces as the gate does.
glm::dquat BodyOrientation(const StarSystem &system, std::size_t body, double simSeconds);

// BodyOrientation, a jump point's facing from the bodies positionOf places.
glm::dquat BodyOrientation(
    const StarSystem &system, std::size_t body, double simSeconds, const PositionOf &positionOf);

} // namespace Manifest::Space
