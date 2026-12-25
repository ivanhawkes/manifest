#include "TestHelpers.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>
#include <glm/geometric.hpp>

#include <jettison/dock/Docks.h>
#include <jettison/host/Session.h>
#include <jettison/physics/Flight.h>
#include <jettison/test/Scratch.h>
#include <jettison/vfs/FileSystem.h>

#include <manifest/client/ShipCameras.h>
#include <manifest/client/ShipLook.h>
#include <manifest/host/Start.h>
#include <manifest/travel/Travel.h>

using Jettison::Physics::Thrust;
using Manifest::Client::CabinLamp;
using Manifest::Client::CabinSwitch;
using Manifest::Client::PortFiring;
using Manifest::Client::PortKind;
using Manifest::Client::ReadShipLook;
using Manifest::Client::ShipLook;
using Manifest::Client::ThrusterPort;
using Manifest::Client::Warmed;


TEST_CASE("Each of the package's looks lights the engines ahead, and each other move its own jets")
{
	Jettison::Vfs::FileSystem files;
	files.AddMount({"base", MANIFEST_MOD_DIRECTORY});
	std::string hull;
	std::ptrdiff_t engines = 0;
	SUBCASE("starter")
	{
		hull = "hull-lone-trader-starter";
		engines = 2;
	}
	SUBCASE("trader")
	{
		hull = "hull-trader-long-haul";
		engines = 2;
	}
	SUBCASE("freighter")
	{
		hull = "hull-freighter-medium";
		engines = 3;
	}
	SUBCASE("carrier")
	{
		hull = "hull-pulse-carrier";
		engines = 5;
	}
	CAPTURE(hull);
	const ShipLook look = ReadShipLook(files, hull);
	CHECK(std::ranges::count(look.ports, PortKind::Engine, &ThrusterPort::kind) == engines);
	for (const ThrusterPort &port : look.ports)
		CHECK(glm::length(port.exhaust) == doctest::Approx(1.0));

	// How many engines and how many jets fire, the way the jets' exhaust goes together,
	// and the way their push turns the ship.
	struct Fired
	{
		int engines{0};
		int jets{0};
		glm::dvec3 exhaust{0.0};
		glm::dvec3 turn{0.0};
	};
	const auto fired = [&](const glm::vec3 &linear, const glm::vec3 &angular)
	{
		Fired found;
		for (const ThrusterPort &port : look.ports)
			if (const float firing = PortFiring(port, {linear, angular}); firing > 0.0f)
			{
				++(port.kind == PortKind::Engine ? found.engines : found.jets);
				if (port.kind == PortKind::Jet)
				{
					found.exhaust += port.exhaust;
					found.turn += glm::cross(port.at, -port.exhaust) * double{firing};
				}
			}
		return found;
	};
	const Fired still = fired({}, {});
	CHECK(still.engines + still.jets == 0);
	const Fired ahead = fired({0.0f, 0.0f, -1.0f}, {});
	CHECK(ahead.engines == engines);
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

	// A turn either way about each axis, jets that turn it that way together, a yaw's with a bow jet
	// that pushes its side of the bow back.
	for (glm::length_t axis = 0; axis < 3; ++axis)
		for (const float way : {-1.0f, 1.0f})
		{
			CAPTURE(axis);
			CAPTURE(way);
			glm::vec3 angular{0.0f};
			angular[axis] = way;
			const Fired turned = fired({}, angular);
			CHECK(turned.engines == 0);
			CHECK(turned.jets >= (axis == 1 ? 3 : 4));
			CHECK(glm::dot(glm::normalize(turned.turn), glm::dvec3{angular}) > 0.95);
		}
	const auto engine = std::ranges::find(look.ports, PortKind::Engine, &ThrusterPort::kind);
	const auto half = [&](float share) { return PortFiring(*engine, {{0, 0, -share}, {}}); };
	CHECK(half(0.5f) == doctest::Approx(0.5f));
	CHECK(half(5.0f) == 1.0f);

	// An engine off the middle turns nothing, however the ship is turned.
	CHECK(
	    PortFiring({{0.5, 0.0, 0.5}, {0.0, 0.0, 1.0}, 0.1, PortKind::Engine}, {{}, {0, 1, 0}}) == 0.0f);
}


TEST_CASE(
    "Each ship's model is its hull's length, and a hull with no look has the default's, the carrier's")
{
	const auto session = Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	const Jettison::Dock::Docks &docks = Manifest::Host::HostedServices(*session).fleet.Docks();
	Jettison::Vfs::FileSystem files;
	files.AddMount({"base", MANIFEST_MOD_DIRECTORY});
	for (const char *pHull :
	     {"hull-lone-trader-starter", "hull-trader-long-haul", "hull-freighter-medium",
	      "hull-pulse-carrier"})
	{
		CAPTURE(pHull);
		REQUIRE(docks.FindVehicle(pHull) != nullptr);
		CHECK(
		    ReadShipLook(files, pHull).modelLength ==
		    doctest::Approx(docks.FindVehicle(pHull)->length));
	}
	CHECK(ReadShipLook(files, "hull-skiff") == ReadShipLook(files, "hull-pulse-carrier"));
}


// L126: a cabin and no lamp or switch is a file ReadShipLook refuses, so each that reads has them.
TEST_CASE("Every ship has lamps that light its cabin and their switch, before the pilot's eye")
{
	Jettison::Vfs::FileSystem files;
	files.AddMount({"base", MANIFEST_MOD_DIRECTORY});
	const std::vector<std::string> looks = files.Enumerate("looks");
	REQUIRE(looks.size() == 5);
	for (const std::string &path : looks)
	{
		CAPTURE(path);
		const std::string hull = std::filesystem::path{path}.stem().string();
		const ShipLook look = ReadShipLook(files, hull);
		const glm::dvec3 eye = Manifest::Client::ReadShipCameras(files, hull).seat;
		double nearest = 1.0;
		for (const Manifest::Client::CabinLamp &lamp : look.lamps)
			if (lamp.reach > 0.0 && lamp.width > 0.0)
			{
				CHECK(lamp.glow > 0.0f);
				nearest = std::min(nearest, glm::distance(lamp.at, eye) / lamp.reach);
			}
		CHECK_FALSE(look.glows.empty());

		// The default is the carrier's look for any hull, whose cameras are not the carrier's.
		if (hull == "default")
			continue;
		CHECK(nearest < 1.0);
		const glm::dvec3 way = (look.lampSwitch.at - eye) * look.modelLength;
		CHECK(glm::length(way) < 2.0);
		CHECK(way.z < 0.0);
		CHECK(glm::dot(look.lampSwitch.facing, -way) > 0.0);

		// A ship with landing gear has its lever in the seat's reach too.
		REQUIRE(look.gearLever.has_value() == files.Exists(std::format("defs/parts/{}.yaml", hull)));
		if (look.gearLever)
		{
			const glm::dvec3 lever = (look.gearLever->at - eye) * look.modelLength;
			CHECK(glm::length(lever) < 2.0);
			CHECK(lever.z < 0.0);
			CHECK(glm::dot(look.gearLever->facing, -lever) > 0.0);
		}
	}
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
	const auto lamps = [](std::string_view lamp, std::string_view lampSwitch)
	{
		return std::format(
		    "version: 1\nmodel: models/one.glb\nmodelLength: 10\nlamps: [{{{}}}]\nlampSwitch: {{{}}}\n",
		    lamp, lampSwitch);
	};
	const std::string lamp =
	    "at: [0, 0.1, 0], facing: [0, -2, 0], along: [0.1, 0, 0], width: 0.01, glow: 1, reach: 0.2";
	const std::string lampSwitch = "at: [0, 0, 0], facing: [0, 0, 3]";
	const std::string good = lamps(lamp, lampSwitch);
	const std::string lit = good.substr(good.find("lamps:"));
	(void)scratch.Put("looks/default.yaml", good);
	const auto port = [&](std::string_view fields)
	{ return std::format("{}ports: [{{{}}}]\n", good, fields); };
	(void)scratch.Put(
	    "looks/hull-own.yaml",
	    port("at: [0.1, 0, 0.5], exhaust: [0, 0, 4], radius: 0.02, kind: Engine"));
	files.AddMount({"base", scratch.Path("")});
	const ShipLook plain = ReadShipLook(files, "hull-skiff");
	CHECK(plain.model == "models/one.glb");
	CHECK(plain.modelLength == 10.0);
	CHECK(plain.ports.empty());
	REQUIRE(plain.lamps.size() == 1);
	CHECK(plain.lamps.front() == CabinLamp{{0, 0.1, 0}, {0, -1, 0}, {0.1, 0, 0}, 0.01, 1.0f, 0.2});
	CHECK(plain.lampSwitch == CabinSwitch{{0, 0, 0}, {0, 0, 1}});
	const ShipLook own = ReadShipLook(files, "hull-own");
	REQUIRE(own.ports.size() == 1);
	CHECK(own.ports.front() == ThrusterPort{{0.1, 0, 0.5}, {0, 0, 1}, 0.02, PortKind::Engine});

	for (const std::string &bad :
	     {"version: 1\nmodelLength: 10\n" + lit,
	      "version: 1\nmodel: models/none.glb\nmodelLength: 10\n" + lit,
	      "version: 1\nmodel: models/one.glb\n" + lit,
	      "version: 1\nmodel: models/one.glb\nmodelLength: -10\n" + lit,
	      "version: 1\nmodel: models/one.glb\nmodelLength: .nan\n" + lit,
	      "version: 2\nmodel: models/one.glb\nmodelLength: 10\n" + lit,
	      std::string{"version: 1\nmodel: models/one.glb\nmodelLength: 10\n"},
	      good.substr(0, good.find("lampSwitch:")),
	      lamps(lamp, "at: [0, 0, 0]"),
	      lamps(lamp, "at: [0, 7, 0], facing: [0, 0, 1]"),
	      lamps(
	          "at: [0, 0.1, 0], facing: [0, -1, 0], along: [0.1, 0, 0], width: 0.01, glow: 1",
	          lampSwitch),
	      lamps("at: [0, 0.1, 0], along: [0.1, 0, 0], reach: 0.2", lampSwitch),
	      lamps("at: [0, 0.1, 0], facing: [0, -1, 0], along: [0, 0.1, 0], reach: 0.2", lampSwitch),
	      lamps("at: [0, 0.1, 0], facing: [0, -1, 0], along: [0.1, 0, 0], reach: 9", lampSwitch),
	      lamps(
	          "at: [0, 0.1, 0], facing: [0, -1, 0], along: [0.1, 0, 0], glow: .nan, reach: 0.2",
	          lampSwitch),
	      good + "nozzles: []\n",
	      good + "gearLever: {at: [0, 7, 0], facing: [0, 0, 1]}\n",
	      good + "gearLever: {at: [0, 0, 0]}\n",
	      good + "grip: [5, 0, 0.1]\n",
	      good + "grip: [-0.1, 0, 0.1]\n",
	      good + "grip: [0.1, .nan, 0.1]\n",
	      port("at: [0, 0, 0.5], exhaust: [0, 0, 1], radius: 0.02, kind: Sail"),
	      port("at: [0, 0, 5], exhaust: [0, 0, 1], radius: 0.02, kind: Jet"),
	      port("at: [.nan, 0, 0.5], exhaust: [0, 0, 1], radius: 0.02, kind: Jet"),
	      port("at: [0, 0, 0.5], radius: 0.02, kind: Jet"),
	      port("at: [0, 0, 0.5], exhaust: [0, .inf, 1], radius: 0.02, kind: Jet"),
	      port("at: [0, 0, 0.5], exhaust: [0, 0, 1], kind: Jet"),
	      port("at: [0, 0, 0.5], exhaust: [0, 0, 1], radius: .nan, kind: Jet"),
	      port("at: [0, 0, 0.5], exhaust: [0, 0, 1], radius: 2, kind: Jet"),
	      good + "buttons: [{screen: Left, page: Radio, at: [0, 0, 0], facing: [0, 1, 0]}]\n",
	      good + "buttons: [{screen: Left, page: Map, at: [0, 0, 5], facing: [0, 1, 0]}]\n",
	      good + "buttons: [{screen: Left, page: Map, at: [0, 0, 0]}]\n"})
	{
		CAPTURE(bad);
		(void)scratch.Put("looks/hull-bad.yaml", bad);
		CHECK_THROWS_AS((void)ReadShipLook(files, "hull-bad"), std::runtime_error);
	}
	CHECK_THROWS_AS((void)ReadShipLook(Jettison::Vfs::FileSystem{}, "hull-own"), std::runtime_error);
}
