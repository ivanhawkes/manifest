#include <manifest/client/CentreScreen.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>

#include <jettison/dock/Docks.h>
#include <jettison/reflect/Reflect.h>
#include <jettison/sim/Snapshot.h>

#include <manifest/client/ClientModel.h>
#include <manifest/client/HelmReadout.h>
#include <manifest/client/HudMarks.h>
#include <manifest/travel/Travel.h>
#include <manifest/world/State.h>

namespace Manifest::Client
{
namespace
{
namespace Dock = Jettison::Dock;

// The scope's reaches, in metres, and how much further than what it is to hold each must be, and be
// to come in to it from a longer one.
constexpr std::array kReaches{10.0, 25.0, 50.0, 100.0, 250.0, 500.0, 1000.0, 2500.0, 5000.0, 10'000.0};
constexpr double kRoom = 1.15;
constexpr double kRoomIn = 1.4;

// From far over or under what it is to hold, the scope reaches at least this share of the way to it.
constexpr double kOverShare = 0.25;

// How far from the station's centre the scope is shown to, in metres, and from how near it comes back.
constexpr double kScopeMetres = 8000.0;
constexpr double kScopeAgainMetres = 7000.0;

// The step places on it move by, in the document's pixels, about one of the player's; and the length,
// in them, a pad is drawn at rather than a mark.
constexpr double kStep = 2.0;
constexpr double kLeastPad = 40.0;

constexpr double kHalf = 0.5;
constexpr double kMetresPerKilometre = 1000.0;

double ReachFor(double need, double last)
{
	for (const double reach : kReaches)
		if (need * (last > reach ? kRoomIn : kRoom) <= reach)
			return reach;
	return kReaches.back();
}


// The part of the stroke within the circle about the middle, none for one outside it.
std::optional<std::pair<glm::dvec2, glm::dvec2>> Within(
    const glm::dvec2 &from, const glm::dvec2 &to, double radius)
{
	const glm::dvec2 along = to - from;
	const double square = glm::dot(along, along);
	const double half = glm::dot(from, along);
	const double inside = (half * half) - (square * (glm::dot(from, from) - (radius * radius)));
	if (square <= 0.0 || inside <= 0.0)
		return std::nullopt;
	const double first = std::max(0.0, (-half - std::sqrt(inside)) / square);
	const double last = std::min(1.0, (-half + std::sqrt(inside)) / square);
	if (first >= last)
		return std::nullopt;
	return std::pair{from + (first * along), from + (last * along)};
}
} // namespace


Scope ReadScope(
    const entt::registry &world, const Manifest::Travel::Fleet &fleet, entt::entity ship,
    entt::entity station, const HelmReadout &helm, std::span<const glm::dvec3> others,
    const Scope &last)
{
	namespace Sim = Jettison::Sim;
	const auto *at = world.try_get<Sim::Transform>(ship);
	const auto *stationAt = world.valid(station) ? world.try_get<Sim::Transform>(station) : nullptr;
	if (at == nullptr || stationAt == nullptr)
		return {};
	const glm::dquat inverse = glm::conjugate(at->orientation);

	// To the ship's right and behind it, in metres: right and down the screen.
	const auto turned = [&](const glm::dvec3 &way) -> glm::dvec2
	{
		const glm::dvec3 own = inverse * way;
		return {own.x, own.z};
	};
	const auto flat = [&](const glm::dvec3 &place) { return turned(place - at->position); };

	const bool berth = helm.berth && helm.flown;
	const glm::dvec3 target = berth ? Sim::ToWorld(*stationAt, helm.berthAt) : stationAt->position;
	Scope scope;
	scope.metres = ReachFor(
	    std::max(glm::length(flat(target)), kOverShare * glm::distance(target, at->position)),
	    last.metres);
	scope.kilometres = scope.metres >= kMetresPerKilometre;
	const double reach = scope.kilometres ? scope.metres / kMetresPerKilometre : scope.metres;
	scope.reach = {reach, reach == std::round(reach) ? 0 : 1};
	const double scale = kScopeRadius / scope.metres;
	const auto pixel = [&](const glm::dvec2 &metres) -> glm::ivec2
	{ return glm::ivec2{glm::round(metres * scale / kStep) * kStep}; };
	const auto draw =
	    [&](std::vector<ScopeStroke> &strokes, const glm::dvec3 &from, const glm::dvec3 &to)
	{
		const auto part = Within(flat(from), flat(to), scope.metres);
		if (!part)
			return;
		if (const ScopeStroke stroke{pixel(part->first), pixel(part->second)};
		    stroke.from != stroke.to && std::ranges::find(strokes, stroke) == strokes.end())
			strokes.push_back(stroke);
	};

	// The decks' and piers' boxes by their edges: level with the ship, each is its outline.
	const auto *platform = world.try_get<Dock::Platform>(station);
	const Dock::PlatformLayout *pLayout =
	    platform != nullptr ? fleet.Docks().FindLayout(platform->layout) : nullptr;
	if (pLayout != nullptr)
		for (const std::vector<Dock::Box> *pBoxes : {&pLayout->decks, &pLayout->piers})
			for (const Dock::Box &box : *pBoxes)
			{
				constexpr unsigned kCorners = 8;
				const auto corner = [&](unsigned bits)
				{
					const glm::dvec3 side{
					    (bits & 1u) != 0 ? kHalf : -kHalf, (bits & 2u) != 0 ? kHalf : -kHalf,
					    (bits & 4u) != 0 ? kHalf : -kHalf};
					return Sim::ToWorld(*stationAt, box.centre + (box.size * side));
				};
				for (unsigned from = 0; from < kCorners; ++from)
					for (const unsigned axis : {1u, 2u, 4u})
						if ((from & axis) == 0)
							draw(scope.decks, corner(from), corner(from | axis));
			}

	if (berth)
	{
		const auto *docking = world.try_get<Dock::Docking>(ship);
		const entt::entity held = docking != nullptr ? docking->berth : entt::null;
		const auto *pad = world.valid(held) ? world.try_get<Dock::Berth>(held) : nullptr;
		const Dock::BerthClassDefinition *pClass =
		    pad != nullptr ? fleet.Docks().FindBerthClass(pad->berthClass) : nullptr;
		if (pClass != nullptr && double{pClass->berthSize.y} * scale >= kLeastPad)
		{
			const auto &padAt = world.get<Sim::Transform>(held);
			const glm::dvec2 half = glm::dvec2{pClass->berthSize} * kHalf;
			const auto corner = [&](double x, double z)
			{ return Sim::ToWorld(padAt, glm::dvec3{x * half.x, 0.0, z * half.y}); };
			draw(scope.pad, corner(-1.0, -1.0), corner(1.0, -1.0));
			draw(scope.pad, corner(1.0, -1.0), corner(1.0, 1.0));
			draw(scope.pad, corner(1.0, 1.0), corner(-1.0, 1.0));
			draw(scope.pad, corner(-1.0, 1.0), corner(-1.0, -1.0));

			// The way its ship's nose lies.
			draw(scope.pad, corner(-kHalf, -kHalf), corner(0.0, -1.0));
			draw(scope.pad, corner(kHalf, -kHalf), corner(0.0, -1.0));
		}
		else
			scope.berth = pixel(flat(target));
	}
	for (const glm::dvec3 &other : others)
		if (const glm::dvec2 place = flat(other); glm::length(place) <= scope.metres)
			scope.ships.push_back(pixel(place));
	if (MarksDrift(helm.speed, last.drift.has_value()))
	{
		glm::dvec2 way = turned(helm.drift) * kDriftSeconds;
		if (const double length = glm::length(way); length > scope.metres)
			way *= scope.metres / length;
		scope.drift = pixel(way);
	}
	return scope;
}


CentreReadings ReadCentreScreen(
    ClientModel &model, const entt::registry &world, const HelmReadout &helm,
    std::span<const glm::dvec3> others, const CentreReadings &last)
{
	CentreReadings shown;
	const ShipRow *pShip = ChosenShip(model.View());
	const Manifest::Travel::Fleet *pFleet = model.Fleet();
	if (pShip == nullptr || pFleet == nullptr)
		return shown;
	const auto on = [pShip](World::Leg leg)
	{ return pShip->underWay && pShip->leg == Jettison::Reflect::EnumName(leg); };
	shown.scoped = pShip->dockedAt.empty() && !on(World::Leg::Cruising) &&
	               !on(World::Leg::Transiting) && helm.station &&
	               helm.stationDistance <= (last.scoped ? kScopeMetres : kScopeAgainMetres);
	if (shown.scoped)
	{
		shown.scope = ReadScope(
		    world, *pFleet, model.ShipEntity(), model.StationEntity(), helm, others, last.scope);
		return shown;
	}
	shown.placeId = pShip->underWay            ? pShip->destination
	                : !pShip->dockedAt.empty() ? pShip->dockedAt
	                                           : helm.reference;
	if (pShip->underWay)
		shown.leg = pShip->leg;
	if (last.pMap && last.placeId == shown.placeId && last.leg == shown.leg)
		return last;
	shown.pMap = std::make_shared<const GalaxyMap>(model.Map());
	if (const MapSystem *pSystem = SystemOf(*shown.pMap, shown.placeId))
		shown.systemId = pSystem->systemId;
	return shown;
}


MapAbout AboutShip(const GalaxyMap &map, const glm::dvec2 &size, double margin)
{
	MapAbout about;

	// Its lanes one line: no other journey is drawn beside this one.
	about.course = CourseOf(map, 0.0);
	about.ship = about.course.places.empty() ? map.ship : ShipOn(about.course.places, about.course.at);
	std::vector<glm::dvec2> held = about.course.places;
	if (about.ship)
	{
		double nearest = map.reach * kRoom;
		for (const MapSystem &system : map.systems)
			if (const double off = glm::distance(system.at, *about.ship); off <= nearest)
			{
				nearest = off;
				about.pSystem = &system;
			}
	}
	if (about.pSystem != nullptr)
		held = {about.pSystem->at - map.reach, about.pSystem->at + map.reach};
	about.view = ViewOf(held, size, margin);
	return about;
}
} // namespace Manifest::Client
