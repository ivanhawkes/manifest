#include "Systems.h"

#include <jettison/sim/Snapshot.h>
#include <jettison/transit/Link.h>
#include <manifest/space/Routes.h>

#include <doctest/doctest.h>

#include <stdexcept>
#include <string>
#include <vector>

using namespace Jettison;
using Manifest::Space::Place;

namespace
{
Manifest::Space::Galaxy Triangle(double ab, double bc, double ac)
{
	Manifest::Space::Galaxy galaxy;
	galaxy.name = "Triangle";
	galaxy.systems = {
	    {"A"},
	    {"B"},
	    {"C"},
	    {"Lonely"},
	};
	galaxy.lanes = {
	    AiTests::Lane("A", "A to B", "B", "B to A", ab),
	    AiTests::Lane("B", "B to C", "C", "C to B", bc),
	    AiTests::Lane("A", "A to C", "C", "C to A", ac),
	};
	Manifest::Space::Resolve(galaxy);
	return galaxy;
}

} // namespace


TEST_CASE("Routes: across the sample galaxy, end to end and back, by its lanes")
{
	Manifest::Space::Galaxy galaxy = AiTests::Sample();
	galaxy.lanes[1].toll = 6000;

	const auto out = Manifest::Space::PlotRoute(galaxy, {0, ""}, {2, ""});
	REQUIRE(out);
	CHECK(out->seconds == 105.0);
	REQUIRE(out->jumps.size() == 2);
	CHECK(out->jumps[0].lane == 0);
	CHECK(out->jumps[0].jumpPoint == "Halcyon Gate");
	CHECK(out->jumps[0].destination == 1);
	CHECK(out->jumps[0].arrival == "Vesper Gate");
	CHECK(out->jumps[1].jumpPoint == "Vesper Deep Gate");
	CHECK(out->jumps[1].destination == 2);
	CHECK(out->jumps[1].arrival == "Marrow Gate");

	// Each with its lane's toll.
	CHECK(out->jumps[0].toll == 0);
	CHECK(out->jumps[1].toll == 6000);

	const auto back = Manifest::Space::PlotRoute(galaxy, {2, ""}, {0, ""});
	REQUIRE(back);
	CHECK(back->seconds == 105.0);
	REQUIRE(back->jumps.size() == 2);
	CHECK(back->jumps[0].jumpPoint == "Marrow Gate");
	CHECK(back->jumps[1].jumpPoint == "Vesper Gate");
	CHECK(back->jumps[1].arrival == "Halcyon Gate");

	const auto home = Manifest::Space::PlotRoute(galaxy, {1, "Corva Refinery"}, {1, ""});
	REQUIRE(home);
	CHECK(home->jumps.empty());
	CHECK(home->seconds == 0.0);
}


TEST_CASE("Routes: two jumps against one, and the crossing between them weighed")
{
	// A to C is 20 s through B, or 30 s straight.
	const Manifest::Space::Galaxy galaxy = Triangle(10.0, 10.0, 30.0);
	const auto lanesOnly = Manifest::Space::PlotRoute(galaxy, {0, ""}, {2, ""});
	REQUIRE(lanesOnly);
	CHECK(lanesOnly->seconds == 20.0);
	REQUIRE(lanesOnly->jumps.size() == 2);
	CHECK(lanesOnly->jumps[0].jumpPoint == "A to B");
	CHECK(lanesOnly->jumps[1].jumpPoint == "B to C");

	// Crossing B from one gate to the other takes 15 s, which makes the way through B 35 s.
	const Manifest::Space::CrossingCost slowB =
	    [](std::size_t system, std::string_view, std::string_view) { return system == 1 ? 15.0 : 0.0; };
	const auto direct = Manifest::Space::PlotRoute(galaxy, {0, ""}, {2, ""}, slowB);
	REQUIRE(direct);
	CHECK(direct->seconds == 30.0);
	REQUIRE(direct->jumps.size() == 1);
	CHECK(direct->jumps[0].jumpPoint == "A to C");
	CHECK(direct->jumps[0].arrival == "C to A");

	// From a station in A whose gate to C is far from it and from the gate to B, which is close by:
	// 1 + 10 + 15 + 10 through B, against 50 + 30 straight, or 1 + 50 + 30 by way of the gate to B.
	const Manifest::Space::CrossingCost station =
	    [](std::size_t system, std::string_view from, std::string_view to)
	{
		if (system == 0)
			return from == "A to C" || to == "A to C" ? 50.0 : 1.0;
		return system == 1 ? 15.0 : 0.0;
	};
	const auto fromStation = Manifest::Space::PlotRoute(galaxy, {0, "Station"}, {2, ""}, station);
	REQUIRE(fromStation);
	CHECK(fromStation->seconds == 36.0);
	REQUIRE(fromStation->jumps.size() == 2);
	CHECK(fromStation->jumps[0].jumpPoint == "A to B");
}


TEST_CASE("Routes: a crossing is asked only between two bodies, and each route is the same again")
{
	const Manifest::Space::Galaxy galaxy = Triangle(10.0, 10.0, 30.0);
	std::vector<std::string> asked;
	const Manifest::Space::CrossingCost record =
	    [&](std::size_t system, std::string_view from, std::string_view to)
	{
		CHECK_FALSE(from.empty());
		CHECK_FALSE(to.empty());
		CHECK(from != to);
		asked.push_back(std::to_string(system) + ':' + std::string{from} + '>' + std::string{to});
		return 1.0;
	};
	const auto route = Manifest::Space::PlotRoute(galaxy, {0, ""}, {2, "Station"}, record);
	REQUIRE(route);
	const std::vector<std::string> first = asked;
	asked.clear();
	const auto again = Manifest::Space::PlotRoute(galaxy, {0, ""}, {2, "Station"}, record);
	REQUIRE(again);
	CHECK(asked == first);
	CHECK(again->seconds == route->seconds);
	REQUIRE(again->jumps.size() == route->jumps.size());
	for (std::size_t jump = 0; jump < route->jumps.size(); ++jump)
		CHECK(again->jumps[jump].lane == route->jumps[jump].lane);
}


TEST_CASE("Routes: a system no lane reaches has no route, and one the galaxy lacks is refused")
{
	const Manifest::Space::Galaxy galaxy = Triangle(10.0, 10.0, 30.0);
	CHECK_FALSE(Manifest::Space::PlotRoute(galaxy, {0, ""}, {3, ""}));
	CHECK_FALSE(Manifest::Space::PlotRoute(galaxy, {3, ""}, {0, ""}));
	CHECK(Manifest::Space::PlotRoute(galaxy, {3, ""}, {3, ""}));
	CHECK_THROWS_AS(Manifest::Space::PlotRoute(galaxy, {0, ""}, {4, ""}), std::invalid_argument);
	const Manifest::Space::CrossingCost negative = [](std::size_t, std::string_view, std::string_view)
	{ return -1.0; };
	CHECK_THROWS_AS(
	    Manifest::Space::PlotRoute(galaxy, {0, "Station"}, {2, ""}, negative), std::invalid_argument);
}


TEST_CASE("Routes: a link joined between two systems' jump points is a way, as ExitThrough sees it")
{
	using Manifest::Space::kJoinedLink;
	Manifest::Space::Galaxy galaxy = Triangle(10.0, 10.0, 30.0);
	galaxy.systems[3].position = {3.0, 4.0, 0.0};
	galaxy.tollPerLightYear = 100;
	entt::registry links;
	CHECK_FALSE(Manifest::Space::PlotRoute(galaxy, links, {3, ""}, {2, ""}));
	CHECK_FALSE(Manifest::Space::ExitThrough(galaxy, links, 3, "Lonely Gate"));

	(void)Transit::Join(
	    links, {{Sim::FrameId("A"), "A Far Gate"}, {Sim::FrameId("Lonely"), "Lonely Gate"}, 50.0});
	const auto through = Manifest::Space::ExitThrough(galaxy, links, 3, "Lonely Gate");
	REQUIRE(through);
	CHECK(through->lane == kJoinedLink);
	CHECK(through->jumpPoint == "Lonely Gate");
	CHECK(through->destination == 0);
	CHECK(through->arrival == "A Far Gate");
	CHECK(through->transitSeconds == 50.0);
	CHECK(through->toll == 500);
	CHECK(Manifest::Space::ExitThrough(galaxy, links, 0, "A Far Gate")->arrival == "Lonely Gate");
	CHECK(Manifest::Space::ExitThrough(galaxy, links, 0, "A to B")->lane == 0);
	CHECK_FALSE(Manifest::Space::ExitThrough(galaxy, links, 3, "Elsewhere"));

	// Out through the link, then by the lanes the quicker way round; and back the same.
	const auto out = Manifest::Space::PlotRoute(galaxy, links, {3, ""}, {2, ""});
	REQUIRE(out);
	CHECK(out->seconds == 70.0);
	REQUIRE(out->jumps.size() == 3);
	CHECK(out->jumps[0].lane == kJoinedLink);
	CHECK(out->jumps[0].arrival == "A Far Gate");
	CHECK(out->jumps[0].toll == 500);
	CHECK(out->jumps[1].lane == 0);
	CHECK(out->jumps[2].destination == 2);
	const auto back = Manifest::Space::PlotRoute(galaxy, links, {2, ""}, {3, ""});
	REQUIRE(back);
	REQUIRE(back->jumps.size() == 3);
	CHECK(back->jumps[2].lane == kJoinedLink);
	CHECK(back->jumps[2].jumpPoint == "A Far Gate");
	CHECK(back->jumps[2].destination == 3);
	CHECK(back->jumps[2].arrival == "Lonely Gate");

	// The galaxy alone has no such way.
	CHECK_FALSE(Manifest::Space::PlotRoute(galaxy, {3, ""}, {2, ""}));
}


TEST_CASE(
    "Routes: a link joined within a system is a moongates' way, priced by the units it stands for")
{
	using Manifest::Space::kJoinedLink;
	Manifest::Space::Galaxy galaxy = Triangle(10.0, 10.0, 30.0);
	galaxy.secondsPerAu = 360.0;
	galaxy.tollPerAu = 250;
	entt::registry links;
	(void)Transit::Join(
	    links, {{Sim::FrameId("A"), "A Moongate"}, {Sim::FrameId("A"), "A Other Moongate"}, 720.0});

	// Its seconds are its usual passage, 2 AU, and its toll the same units' at the galaxy's rate.
	const auto through = Manifest::Space::ExitThrough(galaxy, links, 0, "A Moongate");
	REQUIRE(through);
	CHECK(through->lane == kJoinedLink);
	CHECK(through->destination == 0);
	CHECK(through->arrival == "A Other Moongate");
	CHECK(through->transitSeconds == 720.0);
	CHECK(through->toll == 500);

	// As a ship enters, by the metres between its ends then, as a lane within a system does; between
	// systems, its own.
	const double metres = Manifest::Space::kMetresPerAu / 2.0;
	const Manifest::Space::Passage within = Manifest::Space::PassageOf(galaxy, *through, 0, metres);
	CHECK(within.seconds == doctest::Approx(180.0));
	CHECK(within.toll == 125);
	const Manifest::Space::Passage across = Manifest::Space::PassageOf(galaxy, *through, 1, metres);
	CHECK(across.seconds == 720.0);
	CHECK(across.toll == 500);
	CHECK(Manifest::Space::PassageWithin(galaxy, 0.0).toll == 0);
}
