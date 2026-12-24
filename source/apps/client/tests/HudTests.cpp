#include <doctest/doctest.h>

#include <cmath>
#include <limits>

#include <glm/gtc/quaternion.hpp>
#include <glm/trigonometric.hpp>
#include <glm/vec3.hpp>

#include <manifest/client/HelmReadout.h>
#include <manifest/client/HudMarks.h>
#include <manifest/content/Content.h>
#include <manifest/query/Query.h>

using Manifest::Client::HelmReadout;
using Manifest::Client::HudFrame;
using Manifest::Client::HudMark;
using Manifest::Client::MarksDrift;
using Manifest::Client::PlaceMark;

namespace
{
// A frame of 720 lines seen at 90 degrees, so a point as far aside as ahead is at the top or foot, and
// its arrows' oval: 600 by 230 above the middle and 210 below it.
constexpr HudFrame kFrame{
    .size = {1280.0, 720.0},
    .tanHalfFov = 1.0,
    .margin = 16.0,
    .side = 40.0,
    .top = 130.0,
    .bottom = 150.0};

// How far in from the margin a mark at the edge comes back, a fiftieth of the frame's height.
constexpr double kReturn = 14.4;

HudMark Place(const glm::dvec3 &toward, const HudMark &last = {})
{
	return PlaceMark(toward, kFrame, last);
}
} // namespace


TEST_CASE("A mark stands where the camera sees the thing, at any width of frame")
{
	CHECK(Place({0.0, 0.0, -10.0}) == HudMark{true, false, 640.0, 360.0, 0.0});
	CHECK(Place({5.0, 2.5, -10.0}) == HudMark{true, false, 820.0, 270.0, 0.0});

	// As far aside in a wider frame, which sees more to its sides.
	HudFrame wide = kFrame;
	wide.size.x = 1680.0;
	CHECK(PlaceMark({-22.0, 0.0, -10.0}, wide, {}) == HudMark{true, false, 48.0, 360.0, 0.0});
	CHECK(Place({-22.0, 0.0, -10.0}) == HudMark{true, true, 40.0, 360.0, -90.0});
}


TEST_CASE("A mark out of sight is an arrow at the edge, turned the way to look, ahead or behind")
{
	CHECK(Place({0.0, 20.0, -10.0}) == HudMark{true, true, 640.0, 130.0, 0.0});
	CHECK(Place({10.0, 0.0, 10.0}) == HudMark{true, true, 1240.0, 360.0, 90.0});
	CHECK(Place({0.0, -10.0, 10.0}) == HudMark{true, true, 640.0, 570.0, 180.0});

	// Between the two it rides the oval; and passing from before the camera to behind it moves it none.
	const HudMark before = Place({10.0, -10.0, -0.001});
	const HudMark behind = Place({10.0, -10.0, 0.001});
	CHECK(before.angle == 135.0);
	CHECK(before == behind);
	CHECK(
	    std::pow((before.x - 640.0) / 600.0, 2.0) + std::pow((before.y - 360.0) / 210.0, 2.0) ==
	    doctest::Approx(1.0).epsilon(0.01));
}


TEST_CASE("No mark stands over a dash, over which its arrow rides, wherever the pilot looks")
{
	using Manifest::Client::DashUnder;
	const auto looking = [](double pitch, double yaw)
	{
		return glm::angleAxis(glm::radians(yaw), glm::dvec3{0.0, 1.0, 0.0}) *
		       glm::angleAxis(glm::radians(pitch), glm::dvec3{1.0, 0.0, 0.0});
	};

	// Looking level, a sill 26.565 degrees down is half way from the middle to the foot, to either
	// side.
	constexpr double kHalfDown = -26.565051;
	CHECK(DashUnder(kHalfDown, looking(0.0, 0.0), kFrame) == doctest::Approx(180.0));
	CHECK(DashUnder(kHalfDown, looking(0.0, 90.0), kFrame) == doctest::Approx(180.0));

	// More of it the further down the look, to half the frame; none looking up or with no sill.
	CHECK(DashUnder(kHalfDown, looking(-10.0, 30.0), kFrame) > 200.0);
	CHECK(DashUnder(kHalfDown, looking(-60.0, 0.0), kFrame) == 360.0);
	CHECK(DashUnder(kHalfDown, looking(30.0, 0.0), kFrame) == 0.0);
	CHECK(DashUnder(-90.0, looking(-2.5, 0.0), kFrame) == 0.0);

	HudFrame cockpit = kFrame;
	cockpit.dash = 180.0;
	cockpit.bottom = 40.0;
	CHECK(PlaceMark({0.0, -4.0, -10.0}, cockpit, {}) == HudMark{true, false, 640.0, 504.0, 0.0});
	CHECK(PlaceMark({0.0, -5.0, -10.0}, cockpit, {}) == HudMark{true, true, 640.0, 500.0, 180.0});
	CHECK(PlaceMark({0.0, 5.0, -10.0}, cockpit, {}) == HudMark{true, false, 640.0, 180.0, 0.0});
}


TEST_CASE("A mark at the frame's edge does not flicker, and none is drawn towards no edge")
{
	// Half a pixel past the margin it leaves; half a pixel within it, it stays an arrow, until it is
	// well inside.
	const auto up = [](double pixels) { return glm::dvec3{0.0, pixels, -360.0}; };
	const HudMark in = Place(up(343.5));
	CHECK_FALSE(in.edge);
	const HudMark out = Place(up(344.5), in);
	CHECK(out.edge);
	CHECK(Place(up(343.5), out).edge);
	CHECK(Place(up(344.0 - kReturn + 0.5), out).edge);
	CHECK_FALSE(Place(up(344.0 - kReturn - 0.5), out).edge);

	// Straight behind is towards no edge: dropped within two degrees, back past three.
	const auto astern = [](double degrees)
	{ return glm::dvec3{std::tan(degrees * 3.14159265 / 180.0), 0.0, 1.0}; };
	const HudMark seen = Place(astern(2.5), out);
	CHECK(seen.shown);
	CHECK_FALSE(Place(astern(2.5)).shown);
	CHECK_FALSE(Place(astern(1.5), seen).shown);
	CHECK(Place(astern(3.5)).shown);
	CHECK_FALSE(Place({0.0, 0.0, 1.0}, seen).shown);
	CHECK_FALSE(Place({0.0, 0.0, 0.0}, seen).shown);

	// A ship as good as still drifts no way.
	CHECK_FALSE(MarksDrift(0.4, false));
	CHECK(MarksDrift(0.5, false));
	CHECK(MarksDrift(0.4, true));
	CHECK_FALSE(MarksDrift(0.2, true));
}


TEST_CASE("A ship's stores are told by what is left, and its shields only where its hull has a rating")
{
	Manifest::Content::ContentSet content;
	content.tuning.lifeSupport.oxygenKilogramsPerOccupantDay = 0.8;
	Manifest::Content::ShipClassSpec hull;
	hull.hullId = "HullPlain";
	hull.occupants = 2;
	content.hulls.push_back(hull);
	hull.hullId = "HullShielded";
	hull.baseStats[Manifest::Core::EffectStat::ShieldFront] = 60.0;
	content.hulls.push_back(hull);

	Manifest::Query::ShipView ship;
	ship.hullId = "HullPlain";
	ship.fuel = {3000.4, 2.0};
	ship.fuelTanks = {4000.0, 12.5};
	ship.lifeSupport.tanks = {8.0, 8.0};
	const auto read = [&]
	{
		HelmReadout readout;
		ReadStores(ship, content, readout);
		return readout;
	};
	HelmReadout readout = read();
	CHECK(readout.reactionMass == 3000);
	CHECK_FALSE(readout.massLow);
	CHECK(readout.pellets == 2);
	CHECK(readout.pelletsLow);
	CHECK(readout.oxygenDays == doctest::Approx(10.0));
	CHECK_FALSE(readout.oxygenLow);
	CHECK_FALSE(readout.shielded);

	// A recycler makes the same oxygen last longer.
	content.gameMode.skills.emplace_back();
	content.gameMode.skills.back().skillId = "SkillRecycler";
	content.gameMode.skills.back().targetEffectID = "AlgaeRecycler";
	content.tuning.lifeSupport.recyclerShares = {0.5};
	ship.systems = {{"SkillRecycler", 1}};
	CHECK(read().oxygenDays == doctest::Approx(20.0));
	ship.systems.clear();

	ship.hullId = "HullShielded";
	ship.lifeSupport.tanks = {6.0};
	readout = read();
	CHECK(readout.oxygenLow);
	CHECK(readout.shielded);
	CHECK(readout.shieldFront == 60.0);
	CHECK(readout.shieldSide == 0.0);

	// A server's numbers that are none, or past any, and a hull it has not.
	ship.fuel = {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::max()};
	ship.lifeSupport.tanks = {-5.0, std::numeric_limits<double>::infinity()};
	readout = read();
	CHECK(readout.reactionMass == 0);
	CHECK(readout.pellets == 1'000'000'000'000);
	CHECK(readout.oxygenDays == 0.0);
	ship.hullId = "HullNone";
	CHECK_FALSE(read().shielded);
}


TEST_CASE("A ship's rescue is told as its air runs low, while it is towed and once it has cost")
{
	Manifest::Content::ContentSet content;
	content.tuning.lifeSupport.oxygenKilogramsPerOccupantDay = 1.0;
	content.tuning.rescue.dockingFees = 50;
	content.tuning.charges.padClasses = {{"skiff", 100, 0}};
	content.dockHulls["hull-plain"].berthClass = "skiff";
	Manifest::Content::ShipClassSpec hull;
	hull.hullId = "HullPlain";
	hull.occupants = 1;
	content.hulls.push_back(hull);

	Manifest::Query::ShipView ship;
	ship.hullId = "HullPlain";
	ship.lifeSupport.tanks = {10.0};
	ship.lifeSupport.cartridges = {30.0};
	const auto read = [&]
	{
		HelmReadout readout;
		ReadRescue(ship, content, readout);
		return readout;
	};
	CHECK(read() == HelmReadout{});

	// On the less of its oxygen and its scrubbing.
	ship.lifeSupport.cartridges = {4.0};
	CHECK(read().rescue == "low");
	CHECK(read().airDays == doctest::Approx(4.0));
	CHECK(read().rescueFee == 5'000);

	ship.journey.emplace();
	ship.journey->venueId = "VenueNear";
	ship.journey->rescueFee = 7'000;
	CHECK(read().rescue == "tow");
	CHECK(read().towedTo == "VenueNear");
	CHECK(read().rescueFee == 7'000);
	ship.journey->leg = Manifest::World::Leg::Arrived;
	CHECK(read().rescue == "paid");
	CHECK(read().rescueFee == 7'000);
	ship.hullId = "HullNone";
	CHECK(read() == HelmReadout{});
}
