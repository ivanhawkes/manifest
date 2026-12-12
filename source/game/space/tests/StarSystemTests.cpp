#include "Files.h"

#include <manifest/space/StarSystem.h>

#include <jettison/core/File.h>
#include <jettison/serialise/Archive.h>

#include <doctest/doctest.h>

#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>

#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

using namespace Manifest::Space;
using Jettison::Serialise::FormatError;
using Manifest::SpaceTests::ReadSystem;
using Manifest::SpaceTests::Replace;

namespace
{
const char *const kSystem = R"(version: 1
name: Test
bodies:
  - name: Sun
    kind: Star
    radius: 7.0e8
    gravitationalParameter: 1.32712440018e20
  - name: World
    kind: Planet
    parent: Sun
    radius: 6.371e6
    gravitationalParameter: 3.986004418e14
    orbit:
      semiMajorAxis: 1.496e11
      eccentricity: 0.0167
    rotation:
      period: 86164
      axialTilt: 0.4
  - name: Dock
    kind: Station
    parent: World
    radius: 60
    orbit:
      semiMajorAxis: 6.791e6
      inclination: 0.9
)";

} // namespace


TEST_CASE("Star system: read, the hierarchy resolved and the periods derived")
{
	const StarSystem system = ReadSystem(kSystem);
	REQUIRE(system.bodies.size() == 3);
	CHECK(system.name == "Test");
	CHECK(system.bodies[0].parentIndex == -1);
	CHECK(system.bodies[1].parentIndex == 0);
	CHECK(system.bodies[2].parentIndex == 1);
	CHECK(system.bodies[2].kind == BodyKind::Station);
	CHECK(system.Find("Dock") == 2);
	CHECK(system.Find("Nowhere") == -1);

	// A sidereal year, and a low orbit's ninety-two minutes.
	CHECK(system.bodies[1].orbit.period / 86400.0 == doctest::Approx(365.25).epsilon(1e-3));
	CHECK(system.bodies[2].orbit.period == doctest::Approx(5569.6).epsilon(1e-4));
}


TEST_CASE("Star system: a gate over a planet holds still over it and never turns")
{
	const StarSystem system = ReadSystem(
	    Jettison::Core::ReadTextFile(
	        std::string{MANIFEST_SPACE_FIXTURE_DIR "/systems/"} + "halcyon.yaml"));
	const auto gate = static_cast<std::size_t>(system.Find("Halcyon Gate"));
	const glm::dvec3 over = Evaluate(system.bodies[gate].orbit, 0.0);
	CHECK(glm::length(over) > 0.0);
	for (const double time : {1000.0, 86400.0, 3.0e7})
	{
		CAPTURE(time);
		CHECK(Evaluate(system.bodies[gate].orbit, time) == over);
		CHECK(JumpPointFacing(system, gate, time) == JumpPointFacing(system, gate, 0.0));
	}
}


TEST_CASE("Star system: a hierarchy that does not hold is refused, naming the body")
{
	const auto refused = [](const std::string &text, const std::string &why)
	{
		CAPTURE(why);
		CHECK_THROWS_WITH_AS(ReadSystem(text), doctest::Contains(why.c_str()), FormatError);
	};
	refused(Replace(kSystem, "parent: World", "parent: Moon"), "'Dock' orbits 'Moon'");
	refused(Replace(kSystem, "name: Dock", "name: World"), "'World' is listed twice");
	refused(Replace(kSystem, "    parent: Sun\n", ""), "'World' names no parent");
	refused(Replace(kSystem, "eccentricity: 0.0167", "eccentricity: 1.2"), "outside [0, 1)");
	refused(Replace(kSystem, "radius: 60", "radius: -60"), "negative radius");
	refused(
	    Replace(kSystem, "    gravitationalParameter: 3.986004418e14\n", ""),
	    "'Dock' gives no period, and its parent 'World' no gravitational parameter");
	refused("version: 1\nname: Empty\nbodies: []\n", "has no bodies");
	refused(
	    Replace(kSystem, "    kind: Planet\n", "    kind: Planet\n    layout: yard\n"),
	    "'World' names a layout, which only a station is built to");

	StarSystem system = ReadSystem(kSystem);
	std::swap(system.bodies[1], system.bodies[2]);
	CHECK_THROWS_WITH_AS(
	    Resolve(system), doctest::Contains("'Dock' orbits 'World', which is not listed before it"),
	    FormatError);
}


TEST_CASE("Star system: a body's ancestors run from it out to the primary")
{
	const StarSystem system = ReadSystem(kSystem);
	CHECK(Ancestors(system, 2) == std::vector<std::size_t>{2, 1, 0});
	CHECK(Ancestors(system, 0) == std::vector<std::size_t>{0});
}


TEST_CASE("Star system: positions add up the hierarchy, the same bits by either path")
{
	const StarSystem system = ReadSystem(kSystem);
	for (const double t : {0.0, 1234.5, 3.0e7})
	{
		const auto positions = EvaluateSystem(system, t);
		REQUIRE(positions.size() == 3);
		CHECK(positions[0] == glm::dvec3{0.0});
		CHECK(glm::length(positions[1]) == doctest::Approx(1.496e11).epsilon(0.0167 * 1.01));
		CHECK(glm::length(positions[2] - positions[1]) == doctest::Approx(6.791e6));
		for (std::size_t body = 0; body < positions.size(); ++body)
		{
			const glm::dvec3 alone = EvaluateBody(system, body, t);
			for (int axis = 0; axis < 3; ++axis)
				CHECK(
				    std::bit_cast<std::uint64_t>(alone[axis]) ==
				    std::bit_cast<std::uint64_t>(positions[body][axis]));
		}
	}
}


TEST_CASE("Star system: the sample system in the assets reads")
{
	const StarSystem system =
	    ReadSystem(Jettison::Core::ReadTextFile(MANIFEST_SPACE_FIXTURE_DIR "/systems/halcyon.yaml"));
	CHECK(system.name == "Halcyon");
	const int station = system.Find("Ostra Highport");
	REQUIRE(station > 0);
	CHECK(system.bodies[static_cast<std::size_t>(station)].kind == BodyKind::Station);
	CHECK(system.bodies[static_cast<std::size_t>(station)].parentIndex == system.Find("Ostra"));

	// Built to its layout in the docks' definitions (defs/stations), whose sphere its radius is.
	CHECK(system.bodies[static_cast<std::size_t>(station)].layout == "ostra-highport");
}


TEST_CASE("Star system: the sample gates keep to their planets, moons and stars, and face a planet")
{
	// As Manifest's: a moon gate about a planet, a star gate about a sun. A gate about a planet or a
	// moon faces it; one about a star faces the planet nearest it, which changes as they orbit, so
	// it is the nearest's the facing is checked against.
	struct Gate
	{
		const char *file;
		const char *gate;
		const char *parent;
		BodyKind parentKind;
	};
	for (const Gate &gate :
	     {Gate{"halcyon", "Halcyon Gate", "Ostra", BodyKind::Planet},
	      Gate{"vesper", "Vesper Gate", "Corva", BodyKind::Planet},
	      Gate{"vesper", "Vesper Deep Gate", "Vesper", BodyKind::Star},
	      Gate{"marrow", "Marrow Gate", "Marrow", BodyKind::Star}})
	{
		CAPTURE(gate.gate);
		const StarSystem system = ReadSystem(
		    Jettison::Core::ReadTextFile(
		        std::string{MANIFEST_SPACE_FIXTURE_DIR "/systems/"} + gate.file + ".yaml"));
		const auto index = static_cast<std::size_t>(system.Find(gate.gate));
		REQUIRE(system.bodies[index].kind == BodyKind::JumpPoint);
		CHECK(system.bodies[index].parentIndex == system.Find(gate.parent));
		CHECK(
		    system.bodies[static_cast<std::size_t>(system.Find(gate.parent))].kind == gate.parentKind);
		for (const double time : {0.0, 1000.0, 86400.0, 3.0e7})
		{
			CAPTURE(time);
			const std::vector<glm::dvec3> bodies = EvaluateSystem(system, time);
			const glm::dvec3 from = bodies[index];
			auto faced = static_cast<std::size_t>(system.Find(gate.parent));
			if (gate.parentKind == BodyKind::Star)
			{
				double nearest = std::numeric_limits<double>::infinity();
				for (std::size_t other = 0; other < system.bodies.size(); ++other)
					if (system.bodies[other].kind == BodyKind::Planet &&
					    glm::distance(bodies[other], from) < nearest)
					{
						nearest = glm::distance(bodies[other], from);
						faced = other;
					}
			}
			const glm::dquat facing = JumpPointFacing(system, index, time);
			const glm::dvec3 ahead = facing * glm::dvec3{0.0, 0.0, -1.0};
			CHECK(glm::dot(ahead, glm::normalize(bodies[faced] - from)) == doctest::Approx(1.0));

			// Level: its X axis is square to the system's +Y.
			CHECK(std::abs((facing * glm::dvec3{1.0, 0.0, 0.0}).y) < 1.0e-9);
		}
	}
	CHECK_THROWS_AS(JumpPointFacing(ReadSystem(kSystem), 0, 0.0), std::invalid_argument);
}


TEST_CASE("Star system: a body turned by positions placed for it is turned as by its own, to the bit")
{
	const StarSystem system = ReadSystem(
	    Jettison::Core::ReadTextFile(std::string{MANIFEST_SPACE_FIXTURE_DIR "/systems/vesper.yaml"}));
	for (const double time : {0.0, 86400.0, 3.0e7})
	{
		const std::vector<glm::dvec3> placed = EvaluateSystem(system, time);
		for (std::size_t body = 0; body < system.bodies.size(); ++body)
		{
			CAPTURE(body);
			const glm::dquat own = BodyOrientation(system, body, time);
			const glm::dquat given =
			    BodyOrientation(system, body, time, [&](std::size_t of) { return placed[of]; });
			for (int axis = 0; axis < 4; ++axis)
				CHECK(
				    std::bit_cast<std::uint64_t>(given[axis]) ==
				    std::bit_cast<std::uint64_t>(own[axis]));
		}
	}
}
