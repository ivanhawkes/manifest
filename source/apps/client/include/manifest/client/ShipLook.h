#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include <glm/glm.hpp>

#include <manifest/client/CabinPages.h>

namespace Jettison::Physics
{
struct Thrust;
}

namespace Jettison::Vfs
{
class FileSystem;
}

namespace Manifest::Client
{
// A main engine, which shows a plume, or a manoeuvring jet, which shows a puff.
enum class PortKind : std::uint8_t
{
	Engine,
	Jet
};
inline constexpr std::size_t kPortKindCount = 2;

// A nozzle a ship's thrust leaves by: the middle of its mouth, the way its exhaust goes, a unit vector
// once read, and its mouth's radius inside its wall.
struct ThrusterPort
{
	glm::dvec3 at{0.0};
	glm::dvec3 exhaust{0.0};
	double radius{0.0};
	PortKind kind{PortKind::Jet};

	bool operator==(const ThrusterPort &) const = default;
};

// A button in its cabin, which turns a screen to a page: the middle of its cap and the way it faces, a
// unit vector once read.
struct CabinButton
{
	CabinPlace screen{CabinPlace::Left};
	CabinPage page{CabinPage::Flight};
	glm::dvec3 at{0.0};
	glm::dvec3 facing{0.0};

	bool operator==(const CabinButton &) const = default;
};

// What a ship is drawn as (docs/client.md, "The helm"): its model, nose along -Z, and that model's own
// length in metres, which is drawn at the hull's; where one of a berth's clamps bites its side, the
// other three its mirrors across the ship and along it, none at its middle; its ports, in shares of the
// ship's length in its own axes as its cameras are (ShipCameras); and the screens its model has in its
// cabin, by the places its materials name, with their buttons, placed as its ports are.
struct ShipLook
{
	std::string model;
	double modelLength{0.0};
	glm::dvec3 grip{0.0};
	std::vector<ThrusterPort> ports;
	std::vector<std::string> screens;
	std::vector<CabinButton> buttons;

	bool operator==(const ShipLook &) const = default;
};

// The look authored for the dock hull, looks/<hull>.yaml, or looks/default.yaml where it has none of
// its own. Throws std::runtime_error naming the file when it is missing, does not read, names a model
// the content does not have, or has a length, place, direction or radius no ship could.
ShipLook ReadShipLook(const Jettison::Vfs::FileSystem &files, std::string_view hull);

// How hard a port fires for what the ship's thrusters fired, from 0 to 1: by how far its push is along
// the linear thrust and, for a jet, how far the turn its push makes about the ship's middle is along
// the turn fired, each a share of full.
float PortFiring(const ThrusterPort &port, const Jettison::Physics::Thrust &thrust);

// A nozzle's warmth, from 0 to 1, the seconds later: brought towards how hard it fires, sooner up than
// down, so an engine just shut down still shows warm.
float Warmed(float warmth, float firing, double seconds);
} // namespace Manifest::Client
