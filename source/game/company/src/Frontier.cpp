#include "Ports.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <numbers>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <glm/geometric.hpp>

#include <jettison/ecs/Scheduler.h>
#include <jettison/math/Random.h>
#include <jettison/physics/Components.h>
#include <jettison/physics/PhysicsWorld.h>
#include <jettison/sim/SimWorld.h>
#include <jettison/sim/Snapshot.h>

#include <manifest/company/Company.h>
#include <manifest/content/Growth.h>
#include <manifest/space/Gates.h>
#include <manifest/space/StarSystem.h>
#include <manifest/trade/Trade.h>
#include <manifest/world/Periods.h>
#include <manifest/world/State.h>
#include <manifest/world/World.h>

namespace Manifest::Company
{
namespace
{
using Jettison::Sim::FrameId;
using Jettison::Sim::SimWorld;
using World::Kind;

// A generated system's first planet is b, as a star's found planets are lettered, the rest after it.
constexpr char kFirstPlanet = 'B';

// The first planet is kInnermost to kInnermost and kInnermostSpread times as far from its star as the
// model planet is from its own, and each next kOrbitRatio times as far as the last.
constexpr double kInnermost = 0.6;
constexpr double kInnermostSpread = 0.8;
constexpr double kOrbitRatio = 1.7;

// An empty region's health and happiness: no one there is sick or unhappy.
constexpr double kEmptyHealth = 100.0;
constexpr double kEmptyHappiness = 100.0;

constexpr double kFullTurn = 2.0 * std::numbers::pi;

// What a generated system's bodies are made as: the star, a planet and the gate site over it of the
// scenario's first system with a jump point over a planet, so its ring's shape is defined already; and
// the station of the scenario's first port site, none in a scenario with none (L90).
struct Model
{
	Space::Body star;
	Space::Body planet;
	Space::Body gate;
	std::optional<Space::Body> station;
};

struct FrontierRules
{
	World::Identities &identities;
	const Travel::Fleet &fleet;
	const Content::ContentSet &content;
	const Content::FrontierTuning &tuning;
	std::optional<Model> model;
	std::uint64_t intervalSteps{0};
};


std::optional<Space::Body> StationOf(const Content::ContentSet &content)
{
	for (const Content::VenueDefinition &venue : Content::SelectedScenario(content).venues)
		if (!venue.site.empty())
		{
			const Space::StarSystem &system =
			    *std::ranges::find(content.systems, venue.systemId, &Space::StarSystem::name);
			return system.bodies[static_cast<std::size_t>(system.Find(venue.venueId))];
		}
	return std::nullopt;
}


std::optional<Model> ModelOf(const Content::ContentSet &content)
{
	for (const Space::StarSystem &system : content.systems)
		for (const Space::Body &gate : system.bodies)
		{
			const int parent = system.Find(gate.parent);
			if (gate.kind == Space::BodyKind::JumpPoint && parent >= 0 &&
			    system.bodies[static_cast<std::size_t>(parent)].kind == Space::BodyKind::Planet)
				return Model{
				    system.bodies.front(), system.bodies[static_cast<std::size_t>(parent)], gate,
				    StationOf(content)};
		}
	return std::nullopt;
}


// The body as the model's, renamed and placed round its parent, its period left to Space::Resolve.
Space::Body Made(const Space::Body &model, std::string name, std::string parent, double turn)
{
	Space::Body body = model;
	body.name = std::move(name);
	body.parent = std::move(parent);
	body.parentIndex = -1;
	body.orbit.meanAnomalyAtEpoch = turn;
	body.orbit.period = 0.0;
	return body;
}


// Where the next system is: beyond the farthest of the galaxy's, those generated too, from their
// middle, by the edge, at the turn round it. Taken in name order, so the sums are the same after a
// load.
glm::dvec3 EdgeOf(const FrontierRules &rules, double turn)
{
	std::vector<std::pair<std::string, glm::dvec3>> systems;
	systems.reserve(rules.content.galaxy.systems.size());
	for (const Space::GalaxySystem &system : rules.content.galaxy.systems)
		systems.emplace_back(system.name, system.position);
	std::ranges::sort(systems, {}, &std::pair<std::string, glm::dvec3>::first);
	glm::dvec3 middle{0.0};
	for (const auto &[name, position] : systems)
		middle += position;
	middle /= static_cast<double>(systems.size());
	double farthest = 0.0;
	for (const auto &[name, position] : systems)
		farthest = std::max(farthest, glm::distance(position, middle));
	return middle +
	       ((farthest + rules.tuning.edgeLightYears) * glm::dvec3{std::cos(turn), std::sin(turn), 0.0});
}


// The next system, the count-th generated, from the world's generator as it stands (which nothing draws
// on, so its seed) and the count, published in this step: its frame with its gate sites and their
// gates (Jettison's frames defined while the world runs, J115), and on each of its planets a frontier
// region no one lives in and, where the scenario has port sites, one for a colony's port (L90), half a
// turn from the gate, so a save holds all of it or none.
void Generate(SimWorld &world, const FrontierRules &rules, std::uint64_t count)
{
	entt::registry &registry = world.Registry();
	const Model &model = *rules.model;
	Jettison::Math::Random random =
	    Jettison::Math::Random::FromKeys(world.Random().State().state, count);
	const std::string name = "Frontier" + std::to_string(count);
	Space::StarSystem system{.name = "System" + name, .bodies = {}};
	system.bodies.push_back(Made(model.star, "Star" + name, "", 0.0));
	const auto planets = static_cast<std::uint32_t>(
	    random.Range(1, static_cast<std::int32_t>(rules.tuning.mostPlanets)));
	double distance =
	    model.planet.orbit.semiMajorAxis * (kInnermost + (kInnermostSpread * random.NextDouble()));
	std::vector<Content::RegionDefinition> regions;
	for (std::uint32_t at = 0; at < planets; ++at)
	{
		const std::string planet = name + static_cast<char>(kFirstPlanet + at);
		Space::Body &made = system.bodies.emplace_back(Made(
		    model.planet, "Planet" + planet, system.bodies.front().name,
		    kFullTurn * random.NextDouble()));
		made.orbit.semiMajorAxis = distance;
		distance *= kOrbitRatio;
		const double turn = kFullTurn * random.NextDouble();
		system.bodies.push_back(Made(model.gate, "Gate" + planet, "Planet" + planet, turn));
		if (model.station)
			system.bodies.push_back(
			    Made(*model.station, "Venue" + planet, "Planet" + planet, turn + (kFullTurn / 2.0)));

		Content::RegionDefinition &region = regions.emplace_back();
		region.regionId = Content::RegionOn("Planet" + planet);
		region.planetId = "Planet" + planet;
		region.health = kEmptyHealth;
		region.happiness = kEmptyHappiness;
		region.frontier = true;
		for (const Content::ItemTotes &deposit : rules.tuning.deposits)
		{
			const std::uint64_t least = (deposit.totes + 1) / 2;
			const auto more = static_cast<std::uint64_t>(
			    random.NextDouble() * static_cast<double>(deposit.totes - least + 1));
			region.deposits.push_back({deposit.itemId, std::min(deposit.totes, least + more)});
		}
	}

	const std::uint64_t frame = FrameId(system.name);
	const glm::dvec3 position = EdgeOf(rules, kFullTurn * random.NextDouble());
	const entt::entity holder = registry.create();
	registry.emplace<Jettison::Physics::RunTimeFrame>(holder, frame);
	registry.emplace<Space::GeneratedSystem>(holder, std::move(system), position);
	rules.fleet.Physics().MakeFrames(registry);
	(void)rules.fleet.Gates().MakeGates(world, frame);
	for (const Content::RegionDefinition &region : regions)
		(void)World::CreateRegion(world, rules.identities, rules.content, region);
	rules.identities.Grow(registry);
	for (const Content::VenueDefinition &venue : Content::SelectedScenario(rules.content).venues)
		if (venue.systemId == "System" + name)
		{
			World::CreateVenue(world, rules.identities, rules.content, venue);
			Trade::PublishNew(world, rules.identities, rules.content, venue.venueId);
		}
	world.Events().Emit(
	    World::Activity{.what = "frontier-generated", .companyId = {}, .placeId = "System" + name});
}


// At an interval's end, a system generated if the world has fewer people than the tuning's for each
// ship: people summed in region ID order, so the sum is the same after a load.
void Grow(SimWorld &world, const FrontierRules &rules)
{
	if (!rules.model || !World::EndsPeriod(world.Clock().Step(), rules.intervalSteps))
		return;
	const entt::registry &registry = world.Registry();
	const std::size_t ships = registry.view<const World::Ship>().size();
	std::vector<std::pair<std::string, double>> regions;
	for (const auto [entity, identity, region] :
	     registry.view<const World::Identity, const World::Region>().each())
		regions.emplace_back(identity.id, region.population);
	std::ranges::sort(regions);
	double people = 0.0;
	for (const auto &[id, population] : regions)
		people += population;
	if (ships == 0 || people >= rules.tuning.peoplePerShip * static_cast<double>(ships))
		return;
	Generate(world, rules, registry.view<const Space::GeneratedSystem>().size() + 1);
}


// The interval's last step; never in a world with no model to make a system as.
std::uint64_t GrowNext(const SimWorld &world, const FrontierRules &rules)
{
	return rules.model ? World::LastStepOf(world.Clock().Step(), rules.intervalSteps)
	                   : std::numeric_limits<std::uint64_t>::max();
}
} // namespace


void RegisterFrontier(
    SimWorld &world, World::Identities &identities, const Travel::Fleet &fleet,
    const Content::ContentSet &content)
{
	auto rules = std::make_shared<FrontierRules>(identities, fleet, content, content.tuning.frontier);
	rules->model = ModelOf(content);
	rules->intervalSteps =
	    World::PeriodsOf(world.FixedStep(), content.tuning.economy.intervalSeconds).daySteps *
	    content.tuning.frontier.intervalDays;

	using Jettison::Ecs::Access;
	world.RegisterSystem(
	    {.name = std::string{kFrontierSystem},
	     .phase = Jettison::Ecs::TickPhase::Simulation,
	     .access =
	         Access::Of<
	             World::Ship, World::Identity, World::Region, World::Knowledge, World::Facilities,
	             World::Deposits, World::Account, World::Stock, World::Pantry, World::Production,
	             World::Broker, World::Sales, World::Fees, World::Pricing, World::Reports, World::Order,
	             Space::GeneratedSystem, Jettison::Physics::RunTimeFrame, Space::Gate,
	             Jettison::Sim::Transform, Jettison::Sim::InFrame, Jettison::Physics::OnRails,
	             Jettison::Physics::LocalFrame, Jettison::Physics::Body>()
	             .Writing<
	                 World::Identity, World::Region, World::Knowledge, World::Facilities,
	                 World::Deposits, World::Account, World::Stock, World::Pantry, World::Production,
	                 World::Broker, World::Sales, World::Fees, World::Pricing, World::Reports,
	                 Space::GeneratedSystem, Jettison::Physics::RunTimeFrame, Space::Gate,
	                 Jettison::Sim::Transform, Jettison::Sim::InFrame, Jettison::Physics::OnRails,
	                 Jettison::Physics::LocalFrame, Jettison::Physics::Body>(),
	     .after = {std::string{kBerthSystem}},
	     .run = [rules, &world](entt::registry &, double) { Grow(world, *rules); },
	     .afterIfRegistered = {std::string{Trade::kObserve}}},
	    {.next = [rules](const SimWorld &target) { return GrowNext(target, *rules); }});
}
} // namespace Manifest::Company
