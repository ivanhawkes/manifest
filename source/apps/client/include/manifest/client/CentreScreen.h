#pragma once

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <entt/entt.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <manifest/client/GalaxyMap.h>
#include <manifest/client/LeftScreen.h>

namespace Manifest::Travel
{
class Fleet;
}

namespace Manifest::Client
{
class ClientModel;
struct HelmReadout;

// How far from its middle the scope reaches, in the pixels of the centre screen's document.
inline constexpr double kScopeRadius = 212.0;

// The scope: the space about the ship as it flies near a station, seen down on from over it, its nose
// up the screen, in whole steps of the document's pixels from the scope's middle, right and down. How
// far it reaches, in metres, and as it is read; the station's decks and piers; the berth held, its pad
// with the way a nose lies on it, or a mark where the pad would be a speck; the other ships; and where
// the ship drifts to in kDriftSeconds, none at rest.
struct ScopeStroke
{
	glm::ivec2 from{0};
	glm::ivec2 to{0};

	bool operator==(const ScopeStroke &) const = default;
};

struct Scope
{
	double metres{0.0};
	ScreenFigure reach;
	bool kilometres{false};
	std::vector<ScopeStroke> decks;
	std::vector<ScopeStroke> pad;
	std::optional<glm::ivec2> berth;
	std::vector<glm::ivec2> ships;
	std::optional<glm::ivec2> drift;

	bool operator==(const Scope &) const = default;
};

inline constexpr double kDriftSeconds = 5.0;

// What the cockpit's centre screen shows (docs/client.md, "The centre screen"): the scope or, docked,
// far from the station or on a cruise or a lane, the galaxy panel's map (MakeGalaxyMap) about the ship,
// with the place it is bound for, docked at or flies by, and its journey's leg, empty for none.
struct CentreReadings
{
	bool scoped{false};
	Scope scope;
	std::string placeId;
	std::string systemId;
	std::string leg;
	std::shared_ptr<const GalaxyMap> pMap;

	bool operator==(const CentreReadings &) const = default;
};

// The scope of a ship in the world, with the others in sight at their places in it, after the one
// shown last, whose reach it keeps till the ship is well inside the next.
Scope ReadScope(
    const entt::registry &world, const Manifest::Travel::Fleet &fleet, entt::entity ship,
    entt::entity station, const HelmReadout &helm, std::span<const glm::dvec3> others,
    const Scope &last);

// The centre screen's readings of the ship the player is with, after those it showed last. The map is
// made again only as the ship's place or its journey's leg changes, by which it is drawn.
CentreReadings ReadCentreScreen(
    ClientModel &model, const entt::registry &world, const HelmReadout &helm,
    std::span<const glm::dvec3> others, const CentreReadings &last);

// The part of the map about the ship: the system it is in or, on a lane between two, its whole way; in
// a frame of the size with the margin about it. And the way, and where the ship is on it, or docked.
struct MapAbout
{
	const MapSystem *pSystem{nullptr};
	MapView view;
	MapCourse course;
	std::optional<glm::dvec2> ship;
};

MapAbout AboutShip(const GalaxyMap &map, const glm::dvec2 &size, double margin);
} // namespace Manifest::Client
