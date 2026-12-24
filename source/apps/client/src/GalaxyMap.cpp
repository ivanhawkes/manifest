#include <manifest/client/GalaxyMap.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <numbers>
#include <set>
#include <utility>

#include <glm/common.hpp>
#include <glm/geometric.hpp>

#include <jettison/reflect/Reflect.h>

#include <manifest/space/Galaxy.h>
#include <manifest/space/StarSystem.h>
#include <manifest/world/State.h>

namespace Manifest::Client
{
namespace
{
// A system's farthest planet is drawn this share of the way to the nearest other system, so no two
// systems meet; and with one system alone, this many light years off.
constexpr double kReachShare = 0.25;
constexpr double kLoneReach = 1.0;

// How far out the nearest of a star's planets, and of a planet's stations, is drawn, of the farthest's
// distance.
constexpr double kNearestPlanet = 0.6;
constexpr double kNearestStation = 0.5;

// How far a planet's farthest station is drawn from it, of its system's reach.
constexpr double kStationReach = 0.35;

// The space kept between a mark and its name, and between two names, in dp.
constexpr double kNameGap = 4.0;


glm::dvec2 Flat(const glm::dvec3 &position)
{
	return {position.x, -position.y};
}


// The least and the most of the orbits about one body, in metres.
struct Orbits
{
	double least{std::numeric_limits<double>::infinity()};
	double most{0.0};
};


// Where a body is drawn from the one it orbits: from the nearest's share of the way to 1 for the
// farthest.
glm::dvec2 From(const Space::OrbitalElements &orbit, const Orbits &all, double nearest)
{
	const double share =
	    all.most > all.least
	        ? glm::mix(nearest, 1.0, (orbit.semiMajorAxis - all.least) / (all.most - all.least))
	        : nearest;
	return share * glm::dvec2{std::cos(orbit.meanAnomalyAtEpoch), -std::sin(orbit.meanAnomalyAtEpoch)};
}


// The planet the system's body is, or is about; null for one about its star, or one the system has not.
const Space::Body *PlanetOf(const Space::StarSystem &system, std::string_view name)
{
	int at = system.Find(name);
	while (at >= 0 && system.bodies[static_cast<std::size_t>(at)].kind != Space::BodyKind::Planet)
		at = system.bodies[static_cast<std::size_t>(at)].parentIndex;
	return at >= 0 ? &system.bodies[static_cast<std::size_t>(at)] : nullptr;
}


double ReachOf(const Space::Galaxy &galaxy)
{
	double nearest = std::numeric_limits<double>::infinity();
	for (std::size_t a = 0; a < galaxy.systems.size(); ++a)
		for (std::size_t b = a + 1; b < galaxy.systems.size(); ++b)
			if (const double apart =
			        glm::distance(Flat(galaxy.systems[a].position), Flat(galaxy.systems[b].position));
			    apart > 0.0)
				nearest = std::min(nearest, apart);
	return std::isfinite(nearest) ? nearest * kReachShare : kLoneReach;
}


struct Box
{
	glm::dvec2 least{0.0};
	glm::dvec2 most{0.0};

	bool Meets(const Box &other) const
	{
		return least.x < other.most.x && other.least.x < most.x && least.y < other.most.y &&
		       other.least.y < most.y;
	}
};
} // namespace


GalaxyMap MakeGalaxyMap(
    const Content::ContentSet &content, std::span<const std::string> open,
    std::span<const Query::ExpeditionView> expeditions, const Query::ShipView *pShip)
{
	GalaxyMap map;
	map.reach = ReachOf(content.galaxy);
	const Content::ScenarioDefinition &scenario = Content::SelectedScenario(content);

	// Every planet's place, for the lanes, and the systems they join.
	std::map<std::string_view, glm::dvec2> planets;
	std::set<std::string_view> joined;
	for (const Space::GalaxySystem &system : content.galaxy.systems)
	{
		MapSystem &shown = map.systems.emplace_back();
		shown.systemId = system.name;
		shown.at = Flat(system.position);
		const auto bodies = std::ranges::find(content.systems, system.name, &Space::StarSystem::name);
		if (bodies == content.systems.end())
			continue;
		const auto orbits = [&bodies](Space::BodyKind kind, std::string_view parent)
		{
			Orbits all;
			for (const Space::Body &body : bodies->bodies)
				if (body.kind == kind && (parent.empty() || body.parent == parent))
					all = {
					    std::min(all.least, body.orbit.semiMajorAxis),
					    std::max(all.most, body.orbit.semiMajorAxis)};
			return all;
		};
		const Orbits about = orbits(Space::BodyKind::Planet, {});
		for (const Space::Body &body : bodies->bodies)
			if (body.kind == Space::BodyKind::Planet)
			{
				const glm::dvec2 at = shown.at + (map.reach * From(body.orbit, about, kNearestPlanet));
				shown.planets.push_back({body.name, at, {}});
				planets.emplace(body.name, at);
			}
		shown.planets.push_back({{}, shown.at, {}});
		for (MapPlanet &planet : shown.planets)
		{
			const Orbits stations = orbits(Space::BodyKind::Station, planet.planetId);
			for (const Content::VenueDefinition &venue : scenario.venues)
			{
				const int body = bodies->Find(venue.venueId);
				if (venue.systemId != system.name || venue.planetId != planet.planetId || body < 0 ||
				    std::ranges::find(open, venue.venueId) == open.end())
					continue;
				const Space::OrbitalElements &orbit =
				    bodies->bodies[static_cast<std::size_t>(body)].orbit;
				planet.stations.push_back(
				    {venue.venueId,
				     planet.at + (map.reach * kStationReach * From(orbit, stations, kNearestStation))});
			}
		}
		std::erase_if(
		    shown.planets,
		    [](const MapPlanet &planet) { return planet.planetId.empty() && planet.stations.empty(); });
	}

	const auto lane = [&](MapLane way, std::string_view from, std::string_view to)
	{
		way.within = from == to;
		if (!way.within)
			joined.insert({from, to});
		map.lanes.push_back(std::move(way));
	};
	const auto systemOf = [&scenario](const std::string &planetId) -> std::string_view
	{
		const auto planet =
		    std::ranges::find(scenario.planets, planetId, &Content::PlanetDefinition::planetId);
		return planet != scenario.planets.end() ? std::string_view{planet->systemId}
		                                        : std::string_view{};
	};
	for (const Content::LaneDefinition &each : scenario.lanes)
		if (planets.contains(each.fromPlanetId) && planets.contains(each.toPlanetId))
			lane(
			    {each.fromGate, each.toGate, planets.at(each.fromPlanetId),
			     planets.at(each.toPlanetId)},
			    systemOf(each.fromPlanetId), systemOf(each.toPlanetId));

	// A gate of a pair, at its planet, or at its star where the content has no such gate.
	const auto gateAt = [&](std::string_view systemId,
	                        std::string_view gate) -> std::optional<glm::dvec2>
	{
		const auto bodies = std::ranges::find(content.systems, systemId, &Space::StarSystem::name);
		const auto shown = std::ranges::find(map.systems, systemId, &MapSystem::systemId);
		if (bodies == content.systems.end() || shown == map.systems.end())
			return std::nullopt;
		const Space::Body *pPlanet = PlanetOf(*bodies, gate);
		return pPlanet != nullptr ? planets.at(pPlanet->name) : shown->at;
	};
	for (const Query::ExpeditionView &view : expeditions)
	{
		const World::Expedition &pair = view.expedition;
		const Content::VenueDefinition *pOrigin = Content::FindVenue(content, pair.venueId);
		if (pair.phase != World::ExpeditionPhase::Open || pOrigin == nullptr)
			continue;
		const std::optional<glm::dvec2> from = gateAt(pOrigin->systemId, pair.jumpPoint);
		const std::optional<glm::dvec2> to = gateAt(pair.targetSystemId, pair.targetJumpPoint);
		if (from && to)
			lane(
			    {pair.jumpPoint, pair.targetJumpPoint, *from, *to, false, true}, pOrigin->systemId,
			    pair.targetSystemId);
	}
	for (MapSystem &system : map.systems)
	{
		system.gated = joined.contains(system.systemId);
		if (!system.gated &&
		    std::ranges::all_of(
		        system.planets, [](const MapPlanet &planet) { return planet.stations.empty(); }))
			system.planets.clear();
	}

	if (pShip == nullptr)
		return map;
	const bool underWay = pShip->dockedAt.empty() && pShip->journey;
	if (underWay)
		for (const MapLane &way : map.lanes)
		{
			if (way.fromGate == pShip->journey->gate)
				map.ship = way.from;
			else if (way.toGate == pShip->journey->gate)
				map.ship = way.to;
		}
	const std::string &venueId = underWay ? pShip->journey->venueId : pShip->dockedAt;
	if (!map.ship)
		for (const MapSystem &system : map.systems)
			for (const MapPlanet &planet : system.planets)
				if (const auto station =
				        std::ranges::find(planet.stations, venueId, &MapStation::venueId);
				    station != planet.stations.end())
					map.ship = station->at;
	return map;
}


const MapSystem *SystemOf(const GalaxyMap &map, std::string_view venueId)
{
	for (const MapSystem &system : map.systems)
		for (const MapPlanet &planet : system.planets)
			if (std::ranges::find(planet.stations, venueId, &MapStation::venueId) !=
			    planet.stations.end())
				return &system;
	return nullptr;
}


std::vector<glm::dvec2> WayOver(
    const GalaxyMap &map, std::span<const std::string> gates, std::string_view venueId)
{
	const MapSystem *pSystem = SystemOf(map, venueId);
	if (!map.ship || pSystem == nullptr ||
	    (gates.empty() && glm::distance(*map.ship, pSystem->at) > 2.0 * map.reach))
		return {};
	std::vector<glm::dvec2> way{*map.ship};
	for (const std::string &gate : gates)
		for (const MapLane &lane : map.lanes)
		{
			if (lane.fromGate == gate)
				way.insert(way.end(), {lane.from, lane.to});
			else if (lane.toGate == gate)
				way.insert(way.end(), {lane.to, lane.from});
		}
	for (const MapPlanet &planet : pSystem->planets)
		for (const MapStation &station : planet.stations)
			if (station.venueId == venueId)
				way.push_back(station.at);
	return way;
}


MapView ViewOf(std::span<const glm::dvec2> places, const glm::dvec2 &size, double margin)
{
	if (places.empty())
		return {};
	glm::dvec2 least = places.front();
	glm::dvec2 most = places.front();
	for (const glm::dvec2 &place : places)
	{
		least = glm::min(least, place);
		most = glm::max(most, place);
	}

	// A hundredth of a light year at the least, so one place alone has a view.
	constexpr double kLeastSpan = 0.01;
	const glm::dvec2 span = glm::max(most - least, glm::dvec2{kLeastSpan});
	const glm::dvec2 room = glm::max(size - (2.0 * margin), glm::dvec2{1.0});
	return {(least + most) / 2.0, std::min(room.x / span.x, room.y / span.y)};
}


MapView Between(const MapView &from, const MapView &to, double share)
{
	const double scale = from.scale * std::pow(to.scale / from.scale, share);
	const double turned = (1.0 / to.scale) - (1.0 / from.scale);

	// A point of the frame shows the place middle + offset / scale, so the middle moves as 1 / scale
	// does.
	constexpr double kStill = 1e-9;
	const double moved =
	    std::abs(turned) * from.scale > kStill ? ((1.0 / scale) - (1.0 / from.scale)) / turned : share;
	return {glm::mix(from.middle, to.middle, moved), scale};
}


std::vector<std::optional<glm::dvec2>> PlaceLabels(std::span<const MapLabel> labels)
{
	std::vector<Box> taken;
	taken.reserve(2 * labels.size());
	for (const MapLabel &label : labels)
		taken.push_back({label.mark - label.radius, label.mark + label.radius});
	std::vector<std::optional<glm::dvec2>> corners;
	corners.reserve(labels.size());
	for (std::size_t each = 0; each < labels.size(); ++each)
	{
		const MapLabel &label = labels[each];
		const glm::dvec2 half = label.size / 2.0;

		// The name's left top corner, its middle the way given from the mark's and its near side the
		// distance off.
		const auto toward = [&half](double x, double y, double distance)
		{ return (glm::dvec2{x, y} * (half + distance)) - half; };
		const double beside = label.radius + kNameGap;
		const double x = label.outward.x < 0.0 ? -1.0 : 1.0;
		const double y = label.outward.y < 0.0 ? -1.0 : 1.0;
		std::vector<glm::dvec2> ways{
		    toward(x, 0.0, beside), toward(0.0, y, beside), toward(0.0, -y, beside),
		    toward(-x, 0.0, beside)};

		if (label.beyond > 0.0)
			for (const double height : {-1.0, 1.0})
				ways.push_back(toward(0.0, height, label.beyond + kNameGap));

		// At a corner it need only clear the mark's round.
		const double corner = beside * std::numbers::sqrt2 / 2.0;
		for (const double side : {x, -x})
			for (const double height : {y, -y})
				ways.push_back(toward(side, height, corner));
		std::optional<glm::dvec2> &placed = corners.emplace_back();
		for (const glm::dvec2 &way : ways)
		{
			const Box box{
			    label.mark + way - (kNameGap / 2.0), label.mark + way + label.size + (kNameGap / 2.0)};
			bool clear = true;
			for (std::size_t other = 0; clear && other < taken.size(); ++other)
				clear = other == each || !box.Meets(taken[other]);
			if (!clear)
				continue;
			placed = way;
			taken.push_back(box);
			break;
		}
	}
	return corners;
}


void RegisterGalaxyTypes()
{
	using namespace Jettison::Reflect;
	constexpr Attribute kSaved = Attribute::Saved;
	RegisterType<PlaceRow>("Manifest.Client.PlaceRow")
	    .Field<&PlaceRow::id>("id", kSaved)
	    .Field<&PlaceRow::kind>("kind", kSaved)
	    .Field<&PlaceRow::left>("left", kSaved)
	    .Field<&PlaceRow::top>("top", kSaved)
	    .Field<&PlaceRow::named>("named", kSaved)
	    .Field<&PlaceRow::nameLeft>("nameLeft", kSaved)
	    .Field<&PlaceRow::nameTop>("nameTop", kSaved)
	    .Field<&PlaceRow::chosen>("chosen", kSaved)
	    .Field<&PlaceRow::faint>("faint", kSaved);
	RegisterType<GalaxyScreen>("Manifest.Client.GalaxyScreen")
	    .Field<&GalaxyScreen::places>("places", kSaved)
	    .Field<&GalaxyScreen::large>("large", kSaved)
	    .Field<&GalaxyScreen::systemId>("systemId", kSaved)
	    .Field<&GalaxyScreen::gated>("gated", kSaved)
	    .Field<&GalaxyScreen::here>("here", kSaved)
	    .Field<&GalaxyScreen::lightYears>("lightYears", kSaved)
	    .Field<&GalaxyScreen::groups>("groups", kSaved)
	    .Field<&GalaxyScreen::venueId>("venueId", kSaved)
	    .Field<&GalaxyScreen::originId>("originId", kSaved)
	    .Field<&GalaxyScreen::journey>("journey", kSaved)
	    .Field<&GalaxyScreen::days>("days", kSaved);
}
} // namespace Manifest::Client
