#include <algorithm>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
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

using Manifest::Client::GalaxyMap;
using Manifest::Client::MapLabel;
using Manifest::Client::MapPlanet;
using Manifest::Client::MapStation;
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
} // namespace


TEST_CASE(
    "The galaxy's map has the systems in their places and the stations the routes have, no others")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "stargates"});
	Jettison::Sim::SimWorld &world = session->World();
	Manifest::Client::ClientModel model{world, Manifest::Host::HostedServices(*session)};
	CHECK(model.Map().systems.empty());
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
	const GalaxyMap closed = Manifest::Client::MakeGalaxyMap(content, {}, {}, nullptr);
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
			const std::vector<glm::dvec2> way = WayOver(map, route.gates, route.venueId);
			CHECK(way.empty() == (route.refusal == "NoCourse"));
			if (way.empty())
				continue;
			REQUIRE(way.size() == 2 + (2 * route.gates.size()));
			CHECK(way.front() == *map.ship);
			CHECK(SystemOf(map, route.venueId)->systemId == group.system);
			CHECK(glm::distance(way.back(), SystemOf(map, route.venueId)->at) < 2.0 * map.reach);
		}
	std::ranges::sort(shown);
	std::ranges::sort(known);
	CHECK(shown == known);
	CHECK(lanes >= 2);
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
	const auto corners = Manifest::Client::PlaceLabels(labels);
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
