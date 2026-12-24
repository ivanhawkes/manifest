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
// an expedition opened (opened); within one system, a moongates'.
struct MapLane
{
	std::string fromGate;
	std::string toGate;
	glm::dvec2 from{0.0};
	glm::dvec2 to{0.0};
	bool within{false};
	bool opened{false};

	bool operator==(const MapLane &) const = default;
};

struct GalaxyMap
{
	std::vector<MapSystem> systems;
	std::vector<MapLane> lanes;

	// How far from its star a system's farthest planet is drawn.
	double reach{0.0};

	// Where the first ship is docked, or the gate or station it is making for.
	std::optional<glm::dvec2> ship;

	bool operator==(const GalaxyMap &) const = default;
};

// The map of the content's galaxy with the stations open, by ID, the pairs the expeditions opened, and
// the ship.
GalaxyMap MakeGalaxyMap(
    const Content::ContentSet &content, std::span<const std::string> open,
    std::span<const Query::ExpeditionView> expeditions, const Query::ShipView *pShip);

const MapSystem *SystemOf(const GalaxyMap &map, std::string_view venueId);

// The places a journey goes by from the ship's to the venue, entering the gates in turn: none with no
// ship or no such station, or for a station of another system with no gates to it.
std::vector<glm::dvec2> WayOver(
    const GalaxyMap &map, std::span<const std::string> gates, std::string_view venueId);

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

// Where each name goes, its left top corner from its mark's middle, the first of them placed first:
// beside its mark, over it or under it, clear of every mark and of the names placed. None for one with
// no room.
std::vector<std::optional<glm::dvec2>> PlaceLabels(std::span<const MapLabel> labels);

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

	bool operator==(const PlaceRow &) const = default;
};

// What the galaxy panel shows beside the travel screen's settings: the marks; the system chosen,
// whether a gate leads to it, whether the ship is docked there, how far it is from the ship's, and its
// stations as the travel screen has them; where the ship is docked, empty in space; and the station
// chosen, whose journey is the travel screen's row for it, with the days it takes.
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

	bool operator==(const GalaxyScreen &) const = default;
};

// Their registration, after the travel screen's rows (RegisterTypes).
void RegisterGalaxyTypes();
} // namespace Manifest::Client
