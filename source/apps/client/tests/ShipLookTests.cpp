#include "TestHelpers.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>
#include <glm/geometric.hpp>

#include <jettison/physics/Flight.h>
#include <jettison/test/Scratch.h>
#include <jettison/vfs/FileSystem.h>

#include <manifest/client/ShipLook.h>

using Jettison::Physics::Thrust;
using Manifest::Client::PortFiring;
using Manifest::Client::PortKind;
using Manifest::Client::ReadShipLook;
using Manifest::Client::ShipLook;
using Manifest::Client::ThrusterPort;
using Manifest::Client::Warmed;


TEST_CASE("The package's look lights the engines ahead, and each other move its own jets")
{
	Jettison::Vfs::FileSystem files;
	files.AddMount({"base", MANIFEST_MOD_DIRECTORY});
	const ShipLook look = ReadShipLook(files, "hull-skiff");
	CHECK(std::ranges::count(look.ports, PortKind::Engine, &ThrusterPort::kind) == 2);
	for (const ThrusterPort &port : look.ports)
		CHECK(glm::length(port.exhaust) == doctest::Approx(1.0));

	// How many engines and how many jets fire, and the way the jets' exhaust goes together.
	struct Fired
	{
		int engines{0};
		int jets{0};
		glm::dvec3 exhaust{0.0};
	};
	const auto fired = [&](const glm::vec3 &linear, const glm::vec3 &angular)
	{
		Fired found;
		for (const ThrusterPort &port : look.ports)
			if (PortFiring(port, {linear, angular}) > 0.0f)
			{
				++(port.kind == PortKind::Engine ? found.engines : found.jets);
				if (port.kind == PortKind::Jet)
					found.exhaust += port.exhaust;
			}
		return found;
	};
	const Fired still = fired({}, {});
	CHECK(still.engines + still.jets == 0);
	const Fired ahead = fired({0.0f, 0.0f, -1.0f}, {});
	CHECK(ahead.engines == 2);
	CHECK(ahead.jets == 0);

	// Braking, strafing and lifting, the jets that push that way, out the other.
	for (const auto &[linear, jets] : std::vector<std::pair<glm::vec3, int>>{
	         {{0.0f, 0.0f, 1.0f}, 2},
	         {{1.0f, 0.0f, 0.0f}, 2},
	         {{-1.0f, 0.0f, 0.0f}, 2},
	         {{0.0f, 1.0f, 0.0f}, 4},
	         {{0.0f, -1.0f, 0.0f}, 4}})
	{
		CAPTURE(linear.x);
		CAPTURE(linear.y);
		const Fired moved = fired(linear, {});
		CHECK(moved.engines == 0);
		CHECK(moved.jets == jets);
		CHECK(glm::distance(moved.exhaust, glm::dvec3{linear} * -double{jets * 1.0f}) < 1.0e-6);
	}

	// A turn either way about each axis, jets that push no way together, but a yaw's bow jet that
	// pushes its side of the bow back.
	for (glm::length_t axis = 0; axis < 3; ++axis)
		for (const float way : {-1.0f, 1.0f})
		{
			CAPTURE(axis);
			CAPTURE(way);
			glm::vec3 angular{0.0f};
			angular[axis] = way;
			const Fired turned = fired({}, angular);
			CHECK(turned.engines == 0);
			CHECK(turned.jets == (axis == 1 ? 3 : 4));
			CHECK(std::abs(turned.exhaust.x) + std::abs(turned.exhaust.y) < 1.0e-6);
		}
	const auto half = [&](float share) { return PortFiring(look.ports.front(), {{0, 0, -share}, {}}); };
	CHECK(half(0.5f) == doctest::Approx(0.5f));
	CHECK(half(5.0f) == 1.0f);

	// An engine off the middle turns nothing, however the ship is turned.
	CHECK(
	    PortFiring({{0.5, 0.0, 0.5}, {0.0, 0.0, 1.0}, 0.1, PortKind::Engine}, {{}, {0, 1, 0}}) == 0.0f);
}


TEST_CASE("A nozzle warms in about a second of firing and cools over two and a half, at any frame rate")
{
	const auto over = [](float warmth, float firing, double seconds, int frames)
	{
		for (int frame = 0; frame < frames; ++frame)
			warmth = Warmed(warmth, firing, seconds / frames);
		return warmth;
	};
	for (const int frames : {1, 60, 144})
	{
		CAPTURE(frames);
		CHECK(over(0.0f, 1.0f, 1.0, frames) == doctest::Approx(1.0 - std::exp(-1.0)).epsilon(1.0e-4));
		CHECK(over(1.0f, 0.0f, 2.5, frames) == doctest::Approx(std::exp(-1.0)).epsilon(1.0e-4));
	}
	CHECK(over(0.0f, 0.4f, 20.0, 60) == doctest::Approx(0.4f));
	CHECK(Warmed(0.3f, 1.0f, 0.0) == 0.3f);
}


TEST_CASE("A hull's own look replaces the default's, and a file no ship could be drawn by is refused")
{
	const Jettison::Test::Scratch scratch{"ship-look"};
	Jettison::Vfs::FileSystem files;
	(void)scratch.Put("models/one.glb", "a model");
	const std::string good = "version: 1\nmodel: models/one.glb\nmodelLength: 10\n";
	(void)scratch.Put("looks/default.yaml", good);
	const auto port = [&](std::string_view fields)
	{ return std::format("{}ports: [{{{}}}]\n", good, fields); };
	(void)scratch.Put(
	    "looks/hull-own.yaml",
	    port("at: [0.1, 0, 0.5], exhaust: [0, 0, 4], radius: 0.02, kind: Engine"));
	files.AddMount({"base", scratch.Path("")});
	CHECK(ReadShipLook(files, "hull-skiff") == ShipLook{"models/one.glb", 10.0, {}});
	const ShipLook own = ReadShipLook(files, "hull-own");
	REQUIRE(own.ports.size() == 1);
	CHECK(own.ports.front() == ThrusterPort{{0.1, 0, 0.5}, {0, 0, 1}, 0.02, PortKind::Engine});

	for (const std::string &bad :
	     {std::string{"version: 1\nmodelLength: 10\n"},
	      std::string{"version: 1\nmodel: models/none.glb\nmodelLength: 10\n"},
	      std::string{"version: 1\nmodel: models/one.glb\n"},
	      std::string{"version: 1\nmodel: models/one.glb\nmodelLength: -10\n"},
	      std::string{"version: 1\nmodel: models/one.glb\nmodelLength: .nan\n"},
	      std::string{"version: 2\nmodel: models/one.glb\nmodelLength: 10\n"}, good + "nozzles: []\n",
	      port("at: [0, 0, 0.5], exhaust: [0, 0, 1], radius: 0.02, kind: Sail"),
	      port("at: [0, 0, 5], exhaust: [0, 0, 1], radius: 0.02, kind: Jet"),
	      port("at: [.nan, 0, 0.5], exhaust: [0, 0, 1], radius: 0.02, kind: Jet"),
	      port("at: [0, 0, 0.5], radius: 0.02, kind: Jet"),
	      port("at: [0, 0, 0.5], exhaust: [0, .inf, 1], radius: 0.02, kind: Jet"),
	      port("at: [0, 0, 0.5], exhaust: [0, 0, 1], kind: Jet"),
	      port("at: [0, 0, 0.5], exhaust: [0, 0, 1], radius: .nan, kind: Jet"),
	      port("at: [0, 0, 0.5], exhaust: [0, 0, 1], radius: 2, kind: Jet")})
	{
		CAPTURE(bad);
		(void)scratch.Put("looks/hull-bad.yaml", bad);
		CHECK_THROWS_AS((void)ReadShipLook(files, "hull-bad"), std::runtime_error);
	}
	CHECK_THROWS_AS((void)ReadShipLook(Jettison::Vfs::FileSystem{}, "hull-own"), std::runtime_error);
}
