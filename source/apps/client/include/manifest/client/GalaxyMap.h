#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <glm/vec2.hpp>

#include <manifest/client/ClientModel.h>
#include <manifest/content/Content.h>
#include <manifest/query/Query.h>
#include <manifest/world/State.h>

namespace Manifest::Client
{
// The galaxy panel's map (docs/client.md, "The galaxy panel"), with nothing of the UI in it. It is seen
// from above the galaxy's plane, x to the right and y up the frame, the height left out: the scenarios'
// systems all lie at height 0, as those generated do. A place is in light years from the galaxy's
// origin, its y turned over to run down the frame.
//
// A system's own bodies are not to that scale, or they would all be one point: each planet stands the
// way it lay from its star at the game's start, nearer or farther as its orbit is smaller or larger,
// and its stations about it likewise.
struct MapStation
{
	std::string venueId;
	glm::dvec2 at{0.0};

	bool operator==(const MapStation &) const = default;
};

// A planet with its stations; with no ID, the stations in its system's open space.
struct MapPlanet
{
	std::string planetId;
	glm::dvec2 at{0.0};
	std::vector<MapStation> stations;

	bool operator==(const MapPlanet &) const = default;
};

// A system, and whether a gate leads to it. With neither a gate nor an open station, no planet of it is
// known.
struct MapSystem
{
	std::string systemId;
	glm::dvec2 at{0.0};
	bool gated{false};
	std::vector<MapPlanet> planets;

	bool operator==(const MapSystem &) const = default;
};

// A pair of gates and the lane between them, each gate at its planet: a scenario's, or a stargate pair
// an expedition opened (opened); within one system, a moongates', the scenario's or a pair hauled out.
struct MapLane
{
	std::string fromGate;
	std::string toGate;
	glm::dvec2 from{0.0};
	glm::dvec2 to{0.0};
	bool within{false};
	bool opened{false};

	// Of a lane between two systems, their stars, and which of those between the two it is: they run
	// side by side, this many places to the right of the middle one, looking along it.
	glm::dvec2 fromStar{0.0};
	glm::dvec2 toStar{0.0};
	double strand{0.0};

	bool operator==(const MapLane &) const = default;
};

// A ship's journey, while it is off its pad: where it goes and the gates it was to enter by,
// the first of them still before it, and its leg. Where it set out from is empty where the client did
// not see it do so, as in a world loaded since.
struct MapVoyage
{
	std::string venueId;
	std::string originId;
	std::vector<std::string> gates;
	std::size_t next{0};
	World::Leg leg{World::Leg::Departing};

	bool operator==(const MapVoyage &) const = default;
};

// One of the company's ships the player is not with: where it is docked, or was last, or its journey;
// neither for one nowhere on the map.
struct MapShip
{
	std::optional<glm::dvec2> at;
	std::optional<MapVoyage> voyage;

	bool operator==(const MapShip &) const = default;
};

struct GalaxyMap
{
	std::vector<MapSystem> systems;
	std::vector<MapLane> lanes;

	// How far from its star a system's farthest planet is drawn.
	double reach{0.0};

	// Where the ship the player is with is docked, or was last if it has left with nowhere to go; or
	// its journey; and their company's others.
	std::optional<glm::dvec2> ship;
	std::optional<MapVoyage> voyage;
	std::vector<MapShip> others;

	bool operator==(const GalaxyMap &) const = default;
};

// A ship, null for none, with the station it was last seen docked at.
struct ShipSource
{
	const Query::ShipView *pShip{nullptr};
	std::string_view lastDocked{};
};

// What the map is made from beside the content: the stations open, by ID; the expeditions, whose open
// pairs it has; the gates' fares, by which a moongate pair hauled out is known; and the ship the player
// is with and their company's others.
struct MapSources
{
	std::span<const std::string> open{};
	std::span<const Query::ExpeditionView> expeditions{};
	std::span<const World::GateFare> gates{};
	ShipSource ship{};
	std::span<const ShipSource> others{};
};

GalaxyMap MakeGalaxyMap(const Content::ContentSet &content, const MapSources &sources);

const MapSystem *SystemOf(const GalaxyMap &map, std::string_view venueId);

// The places a lane is drawn through. One between two systems goes from its planet to the edge of its
// system, across beside the others of the two, the gap in light years between each and the next, and in
// to the other planet; so however many there are, each can be followed.
std::vector<glm::dvec2> LanePlaces(const MapLane &lane, double reach, double gap);

// The places a journey goes by from the ship's to the venue, entering the gates in turn, its lanes the
// gap apart: none with no ship docked or no such station, or for a station of another system with no
// gates to it.
std::vector<glm::dvec2> WayOver(
    const GalaxyMap &map, std::span<const std::string> gates, std::string_view venueId, double gap);

// The places a journey under way goes by, and how far along them the ship is drawn: the whole part
// the place it has passed, the rest its share of the way to the next. The leg gives that, not the
// ship's position: at the start of its way across a system, half way over it or a lane, or at its end.
struct MapCourse
{
	std::vector<glm::dvec2> places;
	double at{0.0};
};

MapCourse CourseOf(const GalaxyMap &map, const MapVoyage &voyage, double gap);

// The journey of the ship the player is with; no places for one on none.
MapCourse CourseOf(const GalaxyMap &map, double gap);

// Where the ship is drawn on the places, the course's own or those a frame shows them at.
std::optional<glm::dvec2> ShipOn(std::span<const glm::dvec2> places, double at);

// The part of the map a frame shows: the place at its middle, and how many dp a light year is.
struct MapView
{
	glm::dvec2 middle{0.0};
	double scale{1.0};

	bool operator==(const MapView &) const = default;
};

// The view that holds the places, with the margin in dp about them, in a frame of the size.
MapView ViewOf(std::span<const glm::dvec2> places, const glm::dvec2 &size, double margin);

// The view this share of the way from one to another: a place the two show at one point of the frame
// stays there all the way, so a zoom about the pointer does.
MapView Between(const MapView &from, const MapView &to, double share);

// A name to be put beside its mark, both in the frame's dp: the mark's middle and radius, the name's
// size, the way it would rather lie, and how far from the middle it may be put over or under where
// nothing nearer is clear, 0 for nowhere.
struct MapLabel
{
	glm::dvec2 mark{0.0};
	double radius{0.0};
	glm::dvec2 size{0.0};
	glm::dvec2 outward{1.0, 0.0};
	double beyond{0.0};
};

// A line of the frame, in its dp, that a name is not to lie on if it can be helped.
struct MapStroke
{
	glm::dvec2 from{0.0};
	glm::dvec2 to{0.0};
};

// Where each name goes, its left top corner from its mark's middle, the first of them placed first:
// beside its mark, over it or under it, clear of every mark and of the names placed. Of the ways that
// are, the first off every line and inside the frame, or else the first. None for one with no room.
std::vector<std::optional<glm::dvec2>> PlaceLabels(
    std::span<const MapLabel> labels, std::span<const MapStroke> strokes, const glm::dvec2 &frame);

// A mark of the map as galaxy.rml has it, in the frame's dp: a star system, a planet or a station, by
// its name, with where the name is from its middle.
struct PlaceRow
{
	std::string id;
	std::string kind;
	double left{0.0};
	double top{0.0};
	bool named{false};
	double nameLeft{0.0};
	double nameTop{0.0};
	bool chosen{false};
	bool faint{false};

	// The one the keys go from: the one of them all that Tab stops at.
	bool current{false};

	bool operator==(const PlaceRow &) const = default;
};

// What the galaxy panel shows beside the travel screen's settings: the marks; the system chosen,
// whether a gate leads to it, whether the ship is docked there, how far it is from the ship's, and its
// stations as the travel screen has them; where the ship is docked, empty in space; the station
// chosen, whose journey is the travel screen's row for it, with the days it takes, none for the one the
// ship is bound for; and whether any lane is one an expedition opened, for the legend.
struct GalaxyScreen
{
	std::vector<PlaceRow> places;
	bool large{false};
	std::string systemId;
	bool gated{false};
	bool here{false};
	double lightYears{0.0};
	std::vector<RouteGroup> groups;
	std::string venueId;
	std::string originId;
	std::vector<RouteRow> journey;
	double days{0.0};
	bool opened{false};

	bool operator==(const GalaxyScreen &) const = default;
};

// Their registration, after the travel screen's rows (RegisterTypes).
void RegisterGalaxyTypes();
} // namespace Manifest::Client
