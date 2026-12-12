#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <entt/entity/fwd.hpp>
#include <glm/vec3.hpp>

namespace Manifest::Space
{
struct StarSystem;

// The galaxy (docs/space.md, "Star systems and the galaxy"): a graph whose nodes are the star systems,
// each at a position in light years, and whose edges are the jump lanes, each lane joining a jump point
// in one system to a jump point in another, or two of one system (a moongates' lane), travelled either
// way. A ship travels between systems only
// along a lane, through a gate at each end, and the distance between the systems it joins is what its
// toll is reckoned by. Route planning over it is the AI's; this is the graph.

// A star system as the galaxy knows it: by its name, which is the name its system gives it.
struct GalaxySystem
{
	std::string name;

	// Where it is in the galaxy, in light years from wherever the galaxy puts its origin.
	glm::dvec3 position{0.0};
};

// One end of a lane: a jump point, by its body's name, in a system, by the system's name.
struct LaneEnd
{
	std::string system;
	std::string jumpPoint;

	// Runtime: the system's index in Galaxy::systems. Filled in by Resolve, not written to the file.
	std::size_t systemIndex{0};
};

// A jump lane. It is travelled both ways, so its ends are a and b, in the order the file lists
// them, and nothing about a jump depends on which is which.
struct JumpLane
{
	LaneEnd a;
	LaneEnd b;

	// Simulation seconds between entering one end and leaving the other.
	double transitSeconds{0.0};

	// Runtime: what a ship's owner is charged to enter it, in whole credits, the game's currency
	// (space/Gates.h): the light years between its systems at the galaxy's toll per light year, rounded
	// to the nearest credit. Filled in by Resolve, not written to the file.
	std::int64_t toll{0};
};

struct Galaxy
{
	std::string name;
	std::vector<GalaxySystem> systems;
	std::vector<JumpLane> lanes;

	// Whole credits a light year of a lane's length costs to enter it; none for free lanes.
	std::int64_t tollPerLightYear{0};

	// Moongates: what a lane between two planets of one system takes and costs for each astronomical
	// unit between its ends as a ship enters (PassageOf). No seconds, no such lanes. The game's, not
	// the file's.
	double secondsPerAu{0.0};
	std::int64_t tollPerAu{0};

	// The index of the system of that name, or -1.
	int Find(std::string_view systemName) const;
};

inline constexpr double kMetresPerAu = 1.495978707e11;

// What a ship entering a lane now takes and pays, its ends so many metres apart where they are in one
// system, since planets move; between systems, the lane's own.
struct Passage
{
	double seconds{0.0};
	std::int64_t toll{0};
};

Passage PassageOf(const Galaxy &galaxy, const JumpLane &lane, double metres);

// What a ship entering a lane within a system takes and pays, its ends so many metres apart: the
// galaxy's seconds and toll for each astronomical unit.
Passage PassageWithin(const Galaxy &galaxy, double metres);

// An Exit's lane for a link joined while the world runs (Jettison::Transit::Link), not one of the
// galaxy's: a stargate pair an expedition opened (L09), or a moongate pair hauled out (L35).
inline constexpr std::size_t kJoinedLink = std::numeric_limits<std::size_t>::max();

// A way out of a system: a lane, or a joined link, seen from the end in that system.
struct Exit
{
	// The galaxy's lane, or kJoinedLink.
	std::size_t lane{0};

	// The jump point the lane leaves from, in the system it is an exit of.
	std::string_view jumpPoint;

	// The system it arrives in, an index in Galaxy::systems, and the jump point it arrives at there.
	std::size_t destination{0};
	std::string_view arrival;
	double transitSeconds{0.0};
	std::int64_t toll{0};
};

// What a ship entering the exit from the system takes and pays, its ends so many metres apart: within
// the system (a moongates' lane, or link) PassageWithin; otherwise the exit's own.
Passage PassageOf(const Galaxy &galaxy, const Exit &exit, std::size_t system, double metres);

// Checks the graph and fills in the ends' system indices: at least one system; system names unique and
// not empty; each lane's ends in systems the galaxy lists, two different systems unless the galaxy
// has seconds per astronomical unit (a moongates' lane), each naming a jump point; no jump point the
// end of two lanes, so a jump point says where it leads; positions finite; transit times, the toll per
// light year and the seconds and toll per astronomical unit not negative. Fills in each
// lane's toll from its length. Throws Jettison::Serialise::FormatError naming the galaxy and the system
// or the lane. Whether each jump point is one in its system's file is CheckJumpPoints', since this
// reads no system file.
void Resolve(Galaxy &galaxy);

// Checks a system against the galaxy: it is the system of that name, and each lane end in
// it names a body of the system's that is a jump point. A jump point no lane ends at is allowed: a
// gate that leads nowhere yet. Throws Jettison::Serialise::FormatError naming the galaxy, the system
// and the lane.
void CheckJumpPoints(const Galaxy &galaxy, std::size_t system, const StarSystem &starSystem);

// Every lane with an end in the system, in the order the galaxy lists them, seen from that end. The
// views are into the galaxy, which outlives them.
std::vector<Exit> Exits(const Galaxy &galaxy, std::size_t system);

// The lane leaving the system through that jump point, if one does.
std::optional<Exit> ExitThrough(const Galaxy &galaxy, std::size_t system, std::string_view jumpPoint);

// The lane leaving the system through that jump point, or else the link joined there in the registry
// (Jettison::Transit::Through; a link's ends are a system's Jettison::Sim::FrameId and a jump point),
// of lane kJoinedLink, its seconds the link's and its toll the galaxy's for the light years between
// its systems; for a link within the system (a moongates'), the link's seconds are its usual passage,
// and its toll the galaxy's for the astronomical units they stand for. None for neither, or a link to a
// system the galaxy does not have. Its views are into the galaxy and the registry's link, which outlive
// it.
std::optional<Exit> ExitThrough(
    const Galaxy &galaxy, const entt::registry &links, std::size_t system, std::string_view jumpPoint);

// The light years between two of the galaxy's systems, by index.
double LightYears(const Galaxy &galaxy, std::size_t a, std::size_t b);
} // namespace Manifest::Space
