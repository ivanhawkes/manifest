#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include <doctest/doctest.h>
#include <glm/common.hpp>
#include <glm/geometric.hpp>

#include <jettison/dock/Docks.h>
#include <jettison/host/Session.h>
#include <jettison/sim/SimWorld.h>
#include <jettison/sim/Snapshot.h>

#include <manifest/client/Charts.h>
#include <manifest/client/ClientModel.h>
#include <manifest/client/HelmReadout.h>
#include <manifest/host/Start.h>
#include <manifest/travel/Travel.h>

namespace Dock = Jettison::Dock;
namespace Sim = Jettison::Sim;
using Manifest::Client::AboutShip;
using Manifest::Client::ClientModel;
using Manifest::Client::HelmReadout;
using Manifest::Client::kScopeRadius;
using Manifest::Client::MapReadings;
using Manifest::Client::NearStation;
using Manifest::Client::ReadMap;
using Manifest::Client::ReadScope;
using Manifest::Client::Scope;
using Manifest::Client::ScreenFigure;

namespace
{
// A company with its starter docked in the trading world, and its model.
struct Played
{
	Played()
	    : world{session->World()}, services{Manifest::Host::HostedServices(*session)},
	      model{world, services}
	{
		model.Provision("Ada", "Ada Co", "Kestrel");
		Step();
	}

	void Step()
	{
		world.Step();
		model.Refresh();
	}

	std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Sim::SimWorld &world;
	Manifest::Host::Services services;
	ClientModel model;
};
} // namespace


TEST_CASE("The scope shows the station, the berth, the other ships and the drift about the ship's nose")
{
	Played played;
	entt::registry &registry = played.world.Registry();
	const Manifest::Travel::Fleet &fleet = *played.model.Fleet();
	const entt::entity ship = played.model.ShipEntity();
	const entt::entity station = played.model.StationEntity();
	const Sim::Transform home = registry.get<Sim::Transform>(ship);
	const auto &stationAt = registry.get<Sim::Transform>(station);
	const auto put = [&](const glm::dvec3 &off)
	{
		registry.get<Sim::Transform>(ship).position = home.position + (home.orientation * off);
		return glm::conjugate(stationAt.orientation) * (home.position - stationAt.position);
	};

	// 30 m behind its berth and 4 m to its left, it is ahead and to the right, by the way a nose lies
	// on it: a pad drawn as large as it is, the ship reaching 50 m.
	HelmReadout helm;
	helm.berth = helm.flown = true;
	helm.berthAt = put({-4.0, 0.0, 30.0});
	const std::array others{
	    home.position + (home.orientation * glm::dvec3{-4.0, 0.0, 10.0}),
	    home.position + (home.orientation * glm::dvec3{400.0, 0.0, 0.0})};
	const Scope near = ReadScope(registry, fleet, ship, station, helm, others, {});
	CHECK(near.metres == 50.0);
	CHECK(near.reach == ScreenFigure{50.0, 0});
	const double scale = kScopeRadius / near.metres;
	CHECK_FALSE(near.berth);
	REQUIRE(near.pad.size() == 6);
	glm::dvec2 middle{0.0};
	for (std::size_t side = 0; side < 4; ++side)
		middle += glm::dvec2{near.pad[side].from} / 4.0;
	CHECK(middle.x == doctest::Approx(4.0 * scale).epsilon(0.1));
	CHECK(middle.y == doctest::Approx(-30.0 * scale).epsilon(0.05));
	CHECK(near.pad.back().to.y < near.pad[2].from.y);

	// The ship in reach alone, and the pier under it.
	REQUIRE(near.ships.size() == 1);
	CHECK(near.ships.front().x == 0);
	CHECK(near.ships.front().y == doctest::Approx(-20.0 * scale).epsilon(0.05));
	for (const auto &stroke : near.decks)
		CHECK(glm::length(glm::dvec2{stroke.from}) <= kScopeRadius + 2.0);
	CHECK_FALSE(near.drift);

	// Drifting to its right and ahead, as its nose has it.
	helm.speed = 5.0;
	helm.drift = home.orientation * glm::dvec3{3.0, 0.0, -4.0};
	const Scope drifting = ReadScope(registry, fleet, ship, station, helm, others, near);
	REQUIRE(drifting.drift);
	CHECK(drifting.drift->x == doctest::Approx(15.0 * scale).epsilon(0.05));
	CHECK(drifting.drift->y == doctest::Approx(-20.0 * scale).epsilon(0.05));

	// A hand's breadth on, nothing that can be seen has changed; and it holds its reach till the berth
	// is well inside the next.
	const Scope still = ReadScope(registry, fleet, ship, station, helm, others, drifting);
	CHECK(still == drifting);
	helm.berthAt = put({0.0, 0.0, 20.0});
	CHECK(ReadScope(registry, fleet, ship, station, helm, {}, near).metres == 50.0);
	CHECK(ReadScope(registry, fleet, ship, station, helm, {}, {}).metres == 25.0);
	helm.berthAt = put({0.0, 0.0, 15.0});
	CHECK(ReadScope(registry, fleet, ship, station, helm, {}, near).metres == 25.0);

	// Far over it, a quarter of the way there; and from further off a pad is a mark.
	helm.berthAt = put({0.0, 160.0, 0.0});
	CHECK(ReadScope(registry, fleet, ship, station, helm, {}, {}).metres == 50.0);
	helm.berthAt = put({0.0, 0.0, 900.0});
	const Scope far = ReadScope(registry, fleet, ship, station, helm, {}, {});
	CHECK(far.kilometres);
	CHECK(far.reach == ScreenFigure{2.5, 1});
	CHECK(far.pad.empty());
	REQUIRE(far.berth);
	CHECK(far.berth->y < 0);
	CHECK(far.decks.size() >= 20);
	registry.get<Sim::Transform>(ship) = home;
}


TEST_CASE("The station is near a ship that flies within the scope's reach of it, and on no cruise")
{
	Manifest::Client::Screen view;
	HelmReadout helm;
	helm.station = true;
	helm.stationDistance = 6'900.0;
	CHECK_FALSE(NearStation(view, helm, false));
	view.ships.emplace_back();
	Manifest::Client::ShipRow &ship = view.ships.front();
	ship.chosen = true;
	CHECK(NearStation(view, helm, false));
	helm.stationDistance = 7'500.0;
	CHECK_FALSE(NearStation(view, helm, false));
	CHECK(NearStation(view, helm, true));
	helm.stationDistance = 8'100.0;
	CHECK_FALSE(NearStation(view, helm, true));
	helm.stationDistance = 100.0;
	ship.underWay = true;
	ship.leg = "Departing";
	CHECK(NearStation(view, helm, false));
	ship.leg = "Cruising";
	CHECK_FALSE(NearStation(view, helm, false));
	ship.underWay = false;
	ship.dockedAt = "phestos";
	CHECK_FALSE(NearStation(view, helm, false));
}


TEST_CASE("The map page has the map docked and on the way, made again as its leg changes")
{
	Played played;
	ClientModel &model = played.model;
	const auto read = [&](const MapReadings &last) { return ReadMap(model, model.Readout(), last); };
	const MapReadings docked = read({});
	const std::string home = docked.placeId;
	CHECK(home == model.View().ships.front().dockedAt);
	CHECK(docked.leg.empty());
	CHECK_FALSE(docked.systemId.empty());
	REQUIRE(docked.pMap);
	constexpr glm::dvec2 kSize{640.0, 352.0};
	const auto at = AboutShip(*docked.pMap, kSize, 20.0);
	REQUIRE(at.pSystem != nullptr);
	CHECK(at.pSystem->systemId == docked.systemId);
	CHECK(at.course.places.empty());
	REQUIRE(at.ship);
	const auto in = [&kSize](const Manifest::Client::MapAbout &about, const glm::dvec2 &place)
	{ return ((place - about.view.middle) * about.view.scale) + (kSize / 2.0); };
	for (const auto &planet : at.pSystem->planets)
	{
		CHECK(glm::all(glm::greaterThanEqual(in(at, planet.at), glm::dvec2{0.0})));
		CHECK(glm::all(glm::lessThanEqual(in(at, planet.at), kSize)));
	}
	played.Step();
	CHECK(read(docked) == docked);

	// Sent to another station, with no screen shown that asks for the routes: its way is on the map.
	std::string other;
	model.WatchRoutes(true);
	played.Step();
	played.Step();
	for (const auto &group : model.View().routes)
		for (const auto &route : group.venues)
			if (other.empty() && route.venueId != home && route.refusal.empty())
				other = route.venueId;
	REQUIRE_FALSE(other.empty());
	model.WatchRoutes(false);
	model.Travel(other);
	played.Step();
	MapReadings shown = docked;
	std::vector<std::string> legs;
	for (int step = 0; step < 60 * 600 && model.View().ships.front().leg != "Cruising"; ++step)
	{
		played.Step();
		MapReadings next = read(shown);
		if (next.leg != shown.leg)
			legs.push_back(next.leg);
		else
			CHECK(next.pMap == shown.pMap);
		shown = std::move(next);
	}
	REQUIRE(shown.leg == "Cruising");
	CHECK(legs.size() >= 2);
	CHECK(shown.placeId == other);
	const auto way = AboutShip(*shown.pMap, kSize, 20.0);
	REQUIRE(way.course.places.size() >= 2);
	REQUIRE(way.ship);
	CHECK(glm::distance(*way.ship, way.course.places.front()) > 0.0);
	CHECK(glm::distance(*way.ship, way.course.places.back()) > 0.0);
}
