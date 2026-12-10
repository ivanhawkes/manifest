#include "Files.h"
#include "Systems.h"

#include <manifest/space/Galaxy.h>

#include <jettison/serialise/Archive.h>
#include <manifest/space/StarSystem.h>

#include <doctest/doctest.h>

#include <glm/vec3.hpp>

#include <functional>
#include <limits>
#include <string>

using namespace Manifest::Space;
using Jettison::AiTests::Lane;
using Jettison::Serialise::FormatError;
using Manifest::SpaceTests::ReadSystem;
using Manifest::SpaceTests::Replace;

namespace
{
// Three systems in a line and a fourth on a branch from the middle one, before Resolve.
Galaxy Unresolved()
{
	Galaxy galaxy;
	galaxy.name = "Test";
	galaxy.tollPerLightYear = 1000;
	galaxy.systems = {
	    {"Near", {0.0, 0.0, -2.0}}, {"Middle", {0.0, 0.0, 0.0}}, {"Far", {3.0, 4.0, 0.0}}, {"Branch"}};
	galaxy.lanes = {
	    Lane("Near", "Near Gate", "Middle", "West Gate", 30.0),
	    Lane("Far", "Far Gate", "Middle", "East Gate", 45.0),
	    Lane("Middle", "South Gate", "Branch", "Branch Gate", 0.0),
	};
	return galaxy;
}


Galaxy Test()
{
	Galaxy galaxy = Unresolved();
	Resolve(galaxy);
	return galaxy;
}


const char *const kMiddle = R"(version: 1
name: Middle
bodies:
  - name: Middle
    kind: Star
    radius: 7.0e8
    gravitationalParameter: 1.32712440018e20
  - name: West Gate
    kind: JumpPoint
    parent: Middle
    orbit:
      semiMajorAxis: 4.0e11
  - name: East Gate
    kind: JumpPoint
    parent: Middle
    orbit:
      semiMajorAxis: 5.0e11
  - name: South Gate
    kind: JumpPoint
    parent: Middle
    orbit:
      semiMajorAxis: 6.0e11
  - name: Rock
    kind: Planet
    parent: Middle
    orbit:
      semiMajorAxis: 1.0e11
)";
} // namespace


TEST_CASE("Galaxy: each lane's ends resolved to their systems, and its toll by its length")
{
	const Galaxy galaxy = Test();
	REQUIRE(galaxy.systems.size() == 4);
	CHECK(galaxy.Find("Far") == 2);
	CHECK(galaxy.Find("Nowhere") == -1);
	REQUIRE(galaxy.lanes.size() == 3);
	CHECK(galaxy.lanes[1].a.systemIndex == 2);
	CHECK(galaxy.lanes[1].b.systemIndex == 1);
	CHECK(galaxy.lanes[2].transitSeconds == 0.0);

	// A lane's toll is its length at the galaxy's rate: 2 light years from Near to Middle, 5 from
	// Middle to Far, and none from Middle to Branch, which has no position and is at the origin too.
	CHECK(galaxy.lanes[0].toll == 2000);
	CHECK(galaxy.lanes[1].toll == 5000);
	CHECK(galaxy.lanes[2].toll == 0);
}


TEST_CASE("Galaxy: a system's exits are its lanes in the galaxy's order, seen from its end")
{
	const Galaxy galaxy = Test();

	// The middle system is the b end of the first two lanes and the a end of the third: each is seen
	// from the middle, whichever end the galaxy lists first.
	const std::vector<Exit> middle = Exits(galaxy, 1);
	REQUIRE(middle.size() == 3);
	CHECK(middle[0].lane == 0);
	CHECK(middle[0].jumpPoint == "West Gate");
	CHECK(middle[0].destination == 0);
	CHECK(middle[0].arrival == "Near Gate");
	CHECK(middle[0].transitSeconds == 30.0);
	CHECK(middle[1].jumpPoint == "East Gate");
	CHECK(middle[1].destination == 2);
	CHECK(middle[1].arrival == "Far Gate");
	CHECK(middle[1].toll == 5000);
	CHECK(middle[2].jumpPoint == "South Gate");
	CHECK(middle[2].destination == 3);

	const std::vector<Exit> near = Exits(galaxy, 0);
	REQUIRE(near.size() == 1);
	CHECK(near[0].jumpPoint == "Near Gate");
	CHECK(near[0].destination == 1);
	CHECK(near[0].arrival == "West Gate");

	// A lane is travelled both ways: out through one end is in through the other.
	const auto east = ExitThrough(galaxy, 1, "East Gate");
	REQUIRE(east);
	const auto back = ExitThrough(galaxy, east->destination, east->arrival);
	REQUIRE(back);
	CHECK(back->lane == east->lane);
	CHECK(back->destination == 1);
	CHECK(back->arrival == "East Gate");
	CHECK_FALSE(ExitThrough(galaxy, 1, "Rock"));
}


TEST_CASE("Galaxy: a graph that does not hold is refused, naming the system or the lane")
{
	const auto refuses = [](const std::function<void(Galaxy &)> &change, const char *message)
	{
		Galaxy galaxy = Unresolved();
		change(galaxy);
		CHECK_THROWS_WITH_AS(Resolve(galaxy), doctest::Contains(message), FormatError);
	};

	refuses([](Galaxy &galaxy) { galaxy.systems[2].name = "Near"; }, "system 'Near' is listed twice");
	refuses([](Galaxy &galaxy) { galaxy.systems[3].name.clear(); }, "system 3 has no name");
	refuses(
	    [](Galaxy &galaxy) { galaxy.lanes[1].a.system = "Distant"; },
	    "lane 1 ('Distant' to 'Middle') ends in 'Distant', which the galaxy does not list");
	refuses(
	    [](Galaxy &galaxy) { galaxy.lanes[2].b.system = "Middle"; },
	    "lane 2 ('Middle' to 'Middle') joins a system to itself");
	refuses(
	    [](Galaxy &galaxy) { galaxy.lanes[1].b.jumpPoint = "West Gate"; },
	    "jump point 'West Gate' in 'Middle' is an end of lane 0 and of lane 1");
	refuses(
	    [](Galaxy &galaxy) { galaxy.lanes[1].a.jumpPoint.clear(); }, "names no jump point in 'Far'");
	refuses(
	    [](Galaxy &galaxy) { galaxy.lanes[1].transitSeconds = -1.0; }, "has a negative transit time");
	refuses([](Galaxy &galaxy) { galaxy.tollPerLightYear = -1; }, "has a negative toll per light year");
	refuses(
	    [](Galaxy &galaxy) { galaxy.systems[2].position.x = std::numeric_limits<double>::quiet_NaN(); },
	    "'Far' is nowhere");
	refuses([](Galaxy &galaxy) { galaxy.systems.clear(); }, "lists no systems");
}


TEST_CASE("Galaxy: a system is checked against the lanes that end in it")
{
	const Galaxy galaxy = Test();
	const StarSystem middle = ReadSystem(kMiddle);
	CHECK_NOTHROW(CheckJumpPoints(galaxy, 1, middle));

	const auto refuses = [&galaxy](std::size_t system, const std::string &text, const char *message)
	{
		const StarSystem starSystem = ReadSystem(text);
		CHECK_THROWS_WITH_AS(
		    CheckJumpPoints(galaxy, system, starSystem), doctest::Contains(message), FormatError);
	};
	refuses(2, kMiddle, "system 'Far' is given the system named 'Middle'");
	refuses(
	    1, Replace(kMiddle, "name: East Gate", "name: Eastern Gate"),
	    "leaves 'Middle' through 'East Gate', which the system does not have");
	refuses(
	    1,
	    Replace(
	        kMiddle, "name: South Gate\n    kind: JumpPoint", "name: South Gate\n    kind: Station"),
	    "leaves 'Middle' through 'South Gate', which is not a jump point");
}


TEST_CASE("Galaxy: the sample galaxy's lanes each end at a jump point of its systems")
{
	const Galaxy galaxy = Jettison::AiTests::Sample();
	const StarSystem systems[] = {
	    Jettison::AiTests::Halcyon(), Jettison::AiTests::Vesper(), Jettison::AiTests::Marrow()};
	REQUIRE(galaxy.systems.size() == 3);
	for (std::size_t system = 0; system < galaxy.systems.size(); ++system)
	{
		CAPTURE(galaxy.systems[system].name);
		CHECK_NOTHROW(CheckJumpPoints(galaxy, system, systems[system]));
		CHECK_FALSE(Exits(galaxy, system).empty());
	}

	// Halcyon to Marrow is two jumps, through Vesper.
	REQUIRE(Exits(galaxy, 0).size() == 1);
	CHECK(galaxy.systems[Exits(galaxy, 0)[0].destination].name == "Vesper");
	CHECK(Exits(galaxy, 1).size() == 2);
}
