#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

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
};

struct StarSystem
{
	std::string name;
	std::vector<Body> bodies;

	// The index of the body of that name, or -1.
	int Find(std::string_view bodyName) const;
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

  private:
	std::map<std::uint64_t, StarSystem> m_systems;
};

// Registers BodyKind, OrbitalElements, Rotation, Body and StarSystem with Reflect. Idempotent.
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

// Which way a jump point faces at a simulation time: the orientation whose -Z looks at what a ship
// coming out of it should see first, and whose +Y is as near the system's +Y as that allows (+X when
// the two are the same line). That is the planet or moon it orbits, however far up its parents; or
// else the planet nearest it; or else the station nearest it; or, in a system of none, its own
// spin. A gate is placed beyond its station from the planet, so the station is in front of the
// planet seen from it. A gate's ring, drawn by the game, and a ship leaving a lane (space/Lanes.h)
// both face this way. Throws
// std::invalid_argument for a body that is not a jump point; the system has to be resolved.
glm::dquat JumpPointFacing(const StarSystem &system, std::size_t body, double simSeconds);

// Which way a body is turned at a simulation time: a jump point the way it faces (JumpPointFacing),
// and every other body as it spins (Orientation). What an entity on a body's rails turns with, so a
// gate's ring (space/Gates.h) faces as the gate does.
glm::dquat BodyOrientation(const StarSystem &system, std::size_t body, double simSeconds);

} // namespace Manifest::Space
