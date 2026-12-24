#include <manifest/client/ShipLook.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <stdexcept>

#include <glm/geometric.hpp>

#include <jettison/physics/Flight.h>
#include <jettison/vfs/FileSystem.h>

#include "HullFile.h"

namespace Manifest::Client
{
namespace
{
constexpr Jettison::Serialise::FormatVersion kLookVersion{1};

// A port and a grip are on their ship, within a length of its middle, and a port no wider than the ship
// is long.
constexpr double kFarthestPart = 1.0;
constexpr double kWidestPort = 0.5;

// The seconds over which a nozzle's warmth rises towards how hard it fires and falls back: a time
// constant each, so it is two thirds of the way after that long. Slow, as hot metal is; a jet's pulse
// of a few steps barely warms it.
constexpr double kWarmSeconds = 1.0;
constexpr double kCoolSeconds = 2.5;

// The least lever, in shares of the ship's length, a jet turns its ship by: one pushing through the
// middle turns nothing.
constexpr double kLeastLever = 1.0e-4;

bool Finite(const glm::dvec3 &value)
{
	return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}


bool OnShip(const glm::dvec3 &place)
{
	const glm::dvec3 off = glm::abs(place);
	return Finite(place) && std::max({off.x, off.y, off.z}) <= kFarthestPart;
}


bool Positive(double value)
{
	return std::isfinite(value) && value > 0.0;
}
} // namespace


ShipLook ReadShipLook(const Jettison::Vfs::FileSystem &files, std::string_view hull)
{
	auto [look, path] = ReadHullFile<ShipLook>(files, "looks", hull, kLookVersion);
	if (look.model.empty() || !files.Exists(look.model))
		throw std::runtime_error{std::format("{}: there is no model '{}'", path, look.model)};
	if (!Positive(look.modelLength))
		throw std::runtime_error{std::format("{}: the model's length is {}", path, look.modelLength)};
	if (!OnShip(look.grip) || look.grip.x < 0.0 || look.grip.z < 0.0)
		throw std::runtime_error{
		    std::format("{}: the grip is not on the ship's starboard side, aft", path)};
	for (std::size_t index = 0; index < look.ports.size(); ++index)
	{
		ThrusterPort &port = look.ports[index];
		const double way = glm::length(port.exhaust);
		if (!OnShip(port.at))
			throw std::runtime_error{std::format("{}: port {} is off the ship", path, index + 1)};
		if (!Positive(way))
			throw std::runtime_error{std::format("{}: port {}'s exhaust goes no way", path, index + 1)};
		if (!Positive(port.radius) || port.radius > kWidestPort)
			throw std::runtime_error{
			    std::format("{}: port {}'s radius is {}", path, index + 1, port.radius)};
		port.exhaust /= way;
	}
	for (std::size_t index = 0; index < look.buttons.size(); ++index)
	{
		CabinButton &button = look.buttons[index];
		const double way = glm::length(button.facing);
		if (!OnShip(button.at) || !Positive(way))
			throw std::runtime_error{
			    std::format("{}: button {} is off the ship or faces no way", path, index + 1)};
		button.facing /= way;
	}
	return look;
}


float PortFiring(const ThrusterPort &port, const Jettison::Physics::Thrust &thrust)
{
	// The way the port pushes the ship, against its exhaust.
	const glm::dvec3 push = -port.exhaust;
	double firing = std::max(glm::dot(push, glm::dvec3{thrust.linear}), 0.0);
	if (port.kind == PortKind::Jet)
	{
		const glm::dvec3 turn = glm::cross(port.at, push);
		if (const double lever = glm::length(turn); lever > kLeastLever)
			firing += std::max(glm::dot(turn / lever, glm::dvec3{thrust.angular}), 0.0);
	}
	return static_cast<float>(std::min(firing, 1.0));
}


float Warmed(float warmth, float firing, double seconds)
{
	const double slowness = firing > warmth ? kWarmSeconds : kCoolSeconds;
	return warmth + (firing - warmth) * static_cast<float>(1.0 - std::exp(-seconds / slowness));
}
} // namespace Manifest::Client
