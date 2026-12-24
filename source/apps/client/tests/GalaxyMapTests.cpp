#include <algorithm>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <doctest/doctest.h>
#include <glm/geometric.hpp>
#include <glm/vec2.hpp>

#include <jettison/host/Session.h>
#include <jettison/sim/SimWorld.h>

#include <manifest/client/ClientModel.h>
#include <manifest/client/GalaxyMap.h>
#include <manifest/content/Content.h>
#include <manifest/host/Start.h>
#include <manifest/query/Query.h>
#include <manifest/world/State.h>

using Manifest::Client::GalaxyMap;
using Manifest::Client::MapCourse;
using Manifest::Client::MapLabel;
using Manifest::Client::MapLane;
using Manifest::Client::MapPlanet;
using Manifest::Client::MapStation;
using Manifest::Client::MapStroke;
using Manifest::Client::MapSystem;
using Manifest::Client::MapView;
using Manifest::Client::RouteGroup;
using Manifest::Client::RouteRow;

namespace
{
const MapSystem &At(const GalaxyMap &map, std::string_view systemId)
{
	const auto system = std::ranges::find(map.systems, systemId, &MapSystem::systemId);
	REQUIRE(system != map.systems.end());
	return *system;
}


const MapLane &By(const GalaxyMap &map, std::string_view gate)
{
	const auto lane = std::ranges::find_if(
	    map.lanes,
	    [gate](const MapLane &each) { return each.fromGate == gate || each.toGate == gate; });
	REQUIRE(lane != map.lanes.end());
	return *lane;
}
} // namespace


TEST_CASE(
    "The galaxy's map has the systems in their places and the stations the routes have, no others")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "stargates"});
	Jettison::Sim::SimWorld &world = session->World();
	Manifest::Client::ClientModel model{world, Manifest::Host::HostedServices(*session)};
	CHECK_FALSE(model.Map().ship);
	(void)model.Provision("Ada", "Ada Co", "Kestrel");
	model.WatchRoutes(true);
	world.Step();
	model.Refresh();
	REQUIRE(model.View().provisioned);
	const GalaxyMap map = model.Map();

	// The scenario's places, y up the frame.
	REQUIRE(map.systems.size() == 4);
	CHECK(At(map, "SystemTiryns").at == glm::dvec2{3.2, -2.4});
	CHECK(At(map, "SystemUndina").at == glm::dvec2{-6.0, -8.0});

	// No gate leads to Pylos, whose one station the routes have all the same.
	CHECK_FALSE(At(map, "SystemPylos").gated);
	CHECK(At(map, "SystemTiryns").gated);

	// With no station of it open, nothing of it is told but its star.
	const Manifest::Content::ContentSet &content =
	    Manifest::Host::HostedServices(*session).fleet.Content();
	const GalaxyMap closed = Manifest::Client::MakeGalaxyMap(content, {});
	CHECK(At(closed, "SystemPylos").planets.empty());
	CHECK(At(closed, "SystemTiryns").planets.size() == 5);
	CHECK_FALSE(closed.ship);

	// The stations are the routes' and the ship's own.
	std::vector<std::string> shown;
	for (const MapSystem &system : map.systems)
		for (const MapPlanet &planet : system.planets)
		{
			CHECK(glm::distance(planet.at, system.at) <= map.reach * 1.000001);
			for (const MapStation &station : planet.stations)
				shown.push_back(station.venueId);
		}
	std::vector<std::string> known{model.View().ships.front().dockedAt};
	std::size_t lanes = 0;
	for (const RouteGroup &group : model.View().routes)
		for (const RouteRow &route : group.venues)
		{
			CAPTURE(route.venueId);
			known.push_back(route.venueId);
			lanes = std::max(lanes, route.gates.size());

			// A way starts where the ship is, ends at the station, and enters and leaves each gate;
			// none is drawn where none leads.
			const std::vector<glm::dvec2> way = WayOver(map, route.gates, route.venueId, 0.0);
			CHECK(way.empty() == (route.refusal == "NoCourse"));
			if (way.empty())
				continue;
			std::size_t places = 2;
			for (const std::string &gate : route.gates)
				places += LanePlaces(By(map, gate), map.reach, 0.0).size();
			REQUIRE(way.size() == places);
			CHECK(way.front() == *map.ship);
			CHECK(SystemOf(map, route.venueId)->systemId == group.system);
			CHECK(glm::distance(way.back(), SystemOf(map, route.venueId)->at) < 2.0 * map.reach);
		}
	std::ranges::sort(shown);
	std::ranges::sort(known);
	CHECK(shown == known);
	CHECK(lanes >= 2);
}


TEST_CASE("The lanes between two systems run side by side, and each goes to its own planets")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "stargates"});
	const Manifest::Content::ContentSet &content =
	    Manifest::Host::HostedServices(*session).fleet.Content();
	const GalaxyMap map = Manifest::Client::MakeGalaxyMap(content, {});
	const glm::dvec2 undina = At(map, "SystemUndina").at;
	const glm::dvec2 tiryns = At(map, "SystemTiryns").at;
	const glm::dvec2 along = glm::normalize(tiryns - undina);
	constexpr double kGap = 0.1;

	// Each lies a whole number of gaps to the side of the next, whichever way it was written.
	std::vector<double> sides;
	for (const MapLane &lane : map.lanes)
	{
		const std::vector<glm::dvec2> places = LanePlaces(lane, map.reach, kGap);
		CHECK(places.front() == lane.from);
		CHECK(places.back() == lane.to);
		if (lane.within)
			CHECK(places.size() == 2);
		if (std::pair{lane.fromStar, lane.toStar} != std::pair{undina, tiryns} &&
		    std::pair{lane.fromStar, lane.toStar} != std::pair{tiryns, undina})
			continue;
		REQUIRE(places.size() == 4);
		const auto side = [&](const glm::dvec2 &place)
		{ return glm::dot(place - undina, glm::dvec2{-along.y, along.x}); };
		CHECK(side(places[1]) == doctest::Approx(side(places[2])));
		sides.push_back(side(places[1]));
	}
	REQUIRE(sides.size() > 2);
	std::ranges::sort(sides);
	for (std::size_t at = 1; at < sides.size(); ++at)
		CHECK(sides[at] - sides[at - 1] == doctest::Approx(kGap));
}


TEST_CASE("A moongate pair hauled out has its lane, by the fares of its two gates")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "stargates"});
	const Manifest::Content::ContentSet &content =
	    Manifest::Host::HostedServices(*session).fleet.Content();
	const std::size_t authored = Manifest::Client::MakeGalaxyMap(content, {}).lanes.size();
	std::vector<Manifest::World::GateFare> gates;
	const auto post = [&gates](std::string gate, bool moongate)
	{
		Manifest::World::GateFare &fare = gates.emplace_back();
		fare.gateId = std::move(gate);
		fare.moongate = moongate;
	};
	const auto lanes = [&] { return Manifest::Client::MakeGalaxyMap(content, {.gates = gates}).lanes; };

	// The scenario's own pairs have fares too, and are not drawn twice.
	for (const MapLane &lane : lanes())
		for (const std::string &gate : {lane.fromGate, lane.toGate})
			post(gate, lane.within);
	CHECK(lanes().size() == authored);

	// Iphis has no moongate until one is hauled out from Ariadne.
	post("MoongateIphisAriadne", true);
	CHECK(lanes().size() == authored);
	post("MoongateAriadneIphis", true);
	const GalaxyMap map = Manifest::Client::MakeGalaxyMap(content, {.gates = gates});
	REQUIRE(map.lanes.size() == authored + 1);
	const MapLane &hauled = By(map, "MoongateIphisAriadne");
	CHECK(hauled.within);
	const auto planetAt = [&map](std::string_view planetId)
	{ return std::ranges::find(At(map, "SystemTiryns").planets, planetId, &MapPlanet::planetId)->at; };
	CHECK(hauled.toGate == "MoongateIphisAriadne");
	CHECK(hauled.from == planetAt("PlanetAriadne"));
	CHECK(hauled.to == planetAt("PlanetIphis"));
}


TEST_CASE("An expedition's pair has its lane once it is open, and not before")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "stargates"});
	const Manifest::Content::ContentSet &content =
	    Manifest::Host::HostedServices(*session).fleet.Content();
	const GalaxyMap before = Manifest::Client::MakeGalaxyMap(content, {});
	REQUIRE_FALSE(At(before, "SystemPylos").gated);

	std::vector<Manifest::Query::ExpeditionView> expeditions(1);
	Manifest::World::Expedition &pair = expeditions.front().expedition;
	pair.venueId = "VenueMiklagardr";
	pair.jumpPoint = "UndinaGate";
	pair.targetSystemId = "SystemPylos";
	pair.targetJumpPoint = "PylosGate";
	pair.phase = Manifest::World::ExpeditionPhase::Preparing;
	CHECK(Manifest::Client::MakeGalaxyMap(content, {.expeditions = expeditions}) == before);

	pair.phase = Manifest::World::ExpeditionPhase::Open;
	const GalaxyMap map = Manifest::Client::MakeGalaxyMap(content, {.expeditions = expeditions});
	CHECK(map.lanes.size() == before.lanes.size() + 1);
	CHECK(By(map, "UndinaGate").opened);
	CHECK(At(map, "SystemPylos").gated);
}


TEST_CASE("A ship under way is drawn further along its route at each leg, and one that is gone nowhere")
{
	using Manifest::World::Leg;
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "stargates"});
	Jettison::Sim::SimWorld &world = session->World();
	Manifest::Client::ClientModel model{world, Manifest::Host::HostedServices(*session)};
	(void)model.Provision("Ada", "Ada Co", "Kestrel");
	model.WatchRoutes(true);
	world.Step();
	model.Refresh();
	const std::string origin = model.View().ships.front().dockedAt;
	const RouteRow *pFar = nullptr;
	std::vector<std::string> open{origin};
	for (const RouteGroup &group : model.View().routes)
		for (const RouteRow &route : group.venues)
		{
			open.push_back(route.venueId);
			if (route.gates.size() == 2)
				pFar = &route;
		}
	REQUIRE(pFar != nullptr);
	const Manifest::Content::ContentSet &content =
	    Manifest::Host::HostedServices(*session).fleet.Content();
	Manifest::Query::ShipView ship;
	ship.shipId = "Ship1";
	Manifest::World::Journey &journey = ship.journey.emplace();
	journey.venueId = pFar->venueId;
	journey.route = pFar->gates;
	const auto map = [&](std::string_view lastDocked)
	{
		return Manifest::Client::MakeGalaxyMap(
		    content, {.open = open, .pShip = &ship, .lastDocked = lastDocked});
	};

	// From the pad it left to the pad it makes for, never back.
	double last = -1.0;
	for (std::size_t gate = 0; gate <= pFar->gates.size(); ++gate)
		for (const Leg leg : {Leg::Clearing, Leg::Cruising, Leg::Transiting, Leg::Arriving})
		{
			if (leg == (gate < pFar->gates.size() ? Leg::Arriving : Leg::Transiting))
				continue;
			CAPTURE(gate);
			journey.gate = gate < pFar->gates.size() ? pFar->gates[gate] : std::string{};
			journey.leg = leg;
			const GalaxyMap shown = map(origin);
			CHECK_FALSE(shown.ship);
			const MapCourse course = CourseOf(shown, 0.1);
			REQUIRE(course.places.size() > 2);
			CHECK(course.at > last);
			last = course.at;
			REQUIRE(Manifest::Client::ShipOn(course.places, course.at));
			if (gate == 0 && leg == Leg::Clearing)
				CHECK(*Manifest::Client::ShipOn(course.places, course.at) == course.places.front());
			if (leg == Leg::Arriving)
				CHECK(*Manifest::Client::ShipOn(course.places, course.at) == course.places.back());
		}

	// Not seen to leave, as in a world loaded since, it starts at its first gate; left from another
	// system, likewise.
	journey.gate = pFar->gates.front();
	journey.leg = Leg::Cruising;
	const MapCourse unseen = CourseOf(map({}), 0.1);
	CHECK(unseen.places.front() == LanePlaces(By(map({}), journey.gate), map({}).reach, 0.1).front());
	CHECK(unseen.at == 0.0);
	CHECK(CourseOf(map(pFar->venueId), 0.1).places == unseen.places);

	// Arrived, it is at the station; and sold, or with no ship at all, nothing of it is left.
	journey.leg = Leg::Arrived;
	ship.dockedAt = pFar->venueId;
	CHECK(map(origin).ship);
	CHECK_FALSE(map(origin).voyage);
	const GalaxyMap gone = Manifest::Client::MakeGalaxyMap(content, {.open = open});
	CHECK_FALSE(gone.ship);
	CHECK_FALSE(gone.voyage);
	CHECK(CourseOf(gone, 0.1).places.empty());
	CHECK_FALSE(Manifest::Client::ShipOn({}, 0.0));
}


TEST_CASE("The map's view holds what it is to, and a place both views show at one point stays there")
{
	const std::vector<glm::dvec2> places{{-6.0, -8.0}, {3.2, 0.0}};
	const glm::dvec2 size{1000.0, 800.0};
	const MapView whole = Manifest::Client::ViewOf(places, size, 50.0);
	const auto inFrame = [&size](const MapView &view, const glm::dvec2 &place)
	{ return ((place - view.middle) * view.scale) + (size / 2.0); };
	for (const glm::dvec2 &place : places)
	{
		const glm::dvec2 at = inFrame(whole, place);
		CHECK(at.x >= 49.999);
		CHECK(at.x <= 950.001);
		CHECK(at.y >= 49.999);
		CHECK(at.y <= 750.001);
	}
	CHECK(Manifest::Client::ViewOf({}, size, 50.0) == MapView{});

	// Zoomed four times about a point of the frame.
	const glm::dvec2 pointer{700.0, 200.0};
	const glm::dvec2 offset = pointer - (size / 2.0);
	const glm::dvec2 place = whole.middle + (offset / whole.scale);
	const MapView close{place - (offset / (4.0 * whole.scale)), 4.0 * whole.scale};
	for (const double share : {0.0, 0.3, 0.7, 1.0})
		CHECK(
		    glm::distance(inFrame(Manifest::Client::Between(whole, close, share), place), pointer) <
		    1e-6);
}


TEST_CASE("A name goes beside its mark clear of every mark and every other name, or nowhere")
{
	const glm::dvec2 size{80.0, 16.0};
	const std::vector<MapLabel> labels{
	    {{100.0, 100.0}, 6.0, size, {1.0, 0.0}},
	    {{130.0, 100.0}, 6.0, size, {1.0, 0.0}},
	    {{130.0, 112.0}, 6.0, size, {-1.0, 0.0}},
	    {{500.0, 500.0}, 6.0, size, {-1.0, 0.0}}};
	const auto corners = Manifest::Client::PlaceLabels(labels, {}, {1000.0, 1000.0});
	REQUIRE(corners.size() == labels.size());

	// The first's right is taken by the second's mark; the last lies the way it would rather.
	REQUIRE(corners[0]);
	CHECK(corners[0]->x < 0.0);
	REQUIRE(corners[3]);
	CHECK(corners[3]->x == -6.0 - 4.0 - size.x);
	for (std::size_t one = 0; one < labels.size(); ++one)
		for (std::size_t other = 0; corners[one] && other < labels.size(); ++other)
		{
			const glm::dvec2 least = labels[one].mark + *corners[one];
			const glm::dvec2 most = least + size;
			const auto apart = [&](const glm::dvec2 &from, const glm::dvec2 &to)
			{ return most.x <= from.x || to.x <= least.x || most.y <= from.y || to.y <= least.y; };
			CHECK(apart(
			    labels[other].mark - labels[other].radius, labels[other].mark + labels[other].radius));
			if (other != one && corners[other])
				CHECK(apart(
				    labels[other].mark + *corners[other], labels[other].mark + *corners[other] + size));
		}
}


TEST_CASE(
    "A name goes off the lines and inside the frame where it can, and over a line where it cannot")
{
	const glm::dvec2 size{80.0, 16.0};
	const glm::dvec2 frame{400.0, 400.0};
	const std::vector<MapLabel> middle{{{200.0, 200.0}, 6.0, size, {1.0, 0.0}}};
	const auto placed = [&](const std::vector<MapLabel> &labels, const std::vector<MapStroke> &strokes)
	{
		const auto corners = Manifest::Client::PlaceLabels(labels, strokes, frame);
		REQUIRE(corners.front());
		return *corners.front();
	};
	const glm::dvec2 free = placed(middle, {});
	CHECK(free.x > 0.0);

	// A line up the frame through where it would lie puts it elsewhere; one that misses does not.
	const MapStroke across{{250.0, 0.0}, {250.0, 400.0}};
	const glm::dvec2 aside = placed(middle, {across});
	CHECK(200.0 + aside.x + size.x <= 250.0);
	CHECK(placed(middle, {{{0.0, 100.0}, {400.0, 100.0}}}) == free);

	// Lines everywhere: where it would have been.
	std::vector<MapStroke> hatched;
	for (double at = 0.0; at < 400.0; at += 5.0)
		hatched.push_back({{at, 0.0}, {at, 400.0}});
	CHECK(placed(middle, hatched) == free);

	// By the frame's edge, it lies inward.
	const std::vector<MapLabel> edge{{{380.0, 200.0}, 6.0, size, {1.0, 0.0}}};
	CHECK(380.0 + placed(edge, {}).x + size.x <= frame.x);
}
