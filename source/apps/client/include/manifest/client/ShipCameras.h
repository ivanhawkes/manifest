#pragma once

#include <string>
#include <string_view>
#include <vector>

#include <glm/glm.hpp>

namespace Jettison::Vfs
{
class FileSystem;
}

namespace Manifest::Client
{
// The views every ship has: the follow camera behind it and the seat in its cockpit.
inline constexpr std::string_view kFollowView = "follow";
inline constexpr std::string_view kCockpitView = "cockpit";

// A view of a ship from a fixed place outside it (Jettison's Scene::MountedCamera), by its name: where
// the camera is and what it looks at. It pans about that at panDegrees a second, panArc degrees to each
// side, or all the way round where that is 0. One with cycle set is in the view button's turn, any by
// the console's camera command.
struct FixedView
{
	std::string name;
	glm::dvec3 eye{0.0};
	glm::dvec3 focus{0.0};
	double panDegrees{0.0};
	double panArc{0.0};
	bool cycle{false};

	bool operator==(const FixedView &) const = default;
};

// Where a ship is seen from while it is flown (docs/client.md, "The helm"), in shares of its length in
// its own axes, its nose along -Z and up +Y, so one set serves ships alike in shape and not in size:
// the follow camera's place, lagging the ship's turns, and how far ahead of the ship it looks; the
// seat, the pitch in degrees it looks at when centred (negative looks down), and the pitch from it of
// the windscreen's sill, under which the HUD puts no mark, straight down for none; and the fixed views.
struct ShipCameras
{
	glm::dvec3 follow{0.0, 0.4, 1.8};
	double lookAhead{3.0};
	glm::dvec3 seat{0.0, 0.085, -0.4};
	double seatPitch{0.0};
	double sillPitch{-90.0};
	std::vector<FixedView> views;

	bool operator==(const ShipCameras &) const = default;
};

// The cameras authored for the dock hull, cameras/<hull>.yaml, or cameras/default.yaml where it has
// none of its own. Throws std::runtime_error naming the file when it is missing, does not read, or
// has a view with no name, another's name, or its eye on its focus.
ShipCameras ReadShipCameras(const Jettison::Vfs::FileSystem &files, std::string_view hull);

// The fixed view of the name; none for no such view.
const FixedView *FindView(const ShipCameras &cameras, std::string_view name);

// The view the view button turns to from the one of the name: follow, cockpit, each fixed view in the
// turn in the file's order, then follow again; follow from one not in the turn.
std::string NextView(const ShipCameras &cameras, std::string_view name);
} // namespace Manifest::Client
