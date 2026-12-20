#include "Ports.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <limits>
#include <memory>
#include <numbers>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <glm/geometric.hpp>

#include <jettison/math/Integer.h>
#include <jettison/sim/SimWorld.h>
#include <jettison/sim/Snapshot.h>
#include <jettison/transit/Link.h>
#include <jettison/transit/Portal.h>

#include <manifest/company/Company.h>
#include <manifest/space/Galaxy.h>
#include <manifest/space/Gates.h>
#include <manifest/space/Lanes.h>
#include <manifest/space/StarSystem.h>
#include <manifest/types/Units.h>
#include <manifest/world/Periods.h>
#include <manifest/world/State.h>
#include <manifest/world/World.h>

namespace Manifest::Company
{
namespace
{
using Command::Actor;
using Command::Result;
using Jettison::Sim::FrameId;
using Jettison::Sim::SimWorld;
using World::ExpeditionPhase;
using World::Kind;

// The hours light takes to cross a light year: a Julian year's.
constexpr double kHoursPerLightYear = 8766.0;
constexpr double kMillisecondsPerHour = 3'600'000.0;

// The longest flight the running clock counts, in milliseconds: half its range, so an arrival's count
// never overflows.
constexpr double kMostFlightMilliseconds = 0x1p62;

// The longest outage a pair's owner may set, in running hours: a century, well within the clock.
constexpr double kMostOutageHours = 876'000.0;

// How far round its planet a gate site an expedition makes (L11) is from the system's first jump point,
// for each site the system has with it: the golden angle, so no two ever stand together.
constexpr double kSiteTurn = 2.0 * std::numbers::pi * (2.0 - std::numbers::phi);

// How far past its planet's last gate a hauled moongate's stands, in metres: as the content's gates do.
constexpr double kGateSpacingMetres = 60'000.0;
constexpr std::string_view kPlanetPrefix = "Planet";
constexpr std::string_view kMoongatePrefix = "Moongate";

struct ExpeditionRules
{
	World::Identities &identities;
	const Travel::Fleet &fleet;
	const Content::ContentSet &content;
	const Content::ExpeditionTuning &tuning;
	World::Periods periods{};
};


// A system an expedition may fly to: where it is in the galaxy, in light years, and its definition.
struct Place
{
	glm::dvec3 position{0.0};
	const Space::StarSystem *pSystem{nullptr};
};


// The system of that ID: the scenario's, or one the world generated (L12); none for neither.
std::optional<Place> PlaceOf(
    const entt::registry &registry, const ExpeditionRules &rules, std::string_view systemId)
{
	if (const int found = rules.content.galaxy.Find(systemId); found >= 0)
	{
		const auto system = static_cast<std::size_t>(found);
		return Place{rules.content.galaxy.systems[system].position, &rules.content.systems[system]};
	}
	const Space::GeneratedSystem *pGenerated = Space::GeneratedOf(registry, FrameId(systemId));
	return pGenerated ? std::optional{Place{pGenerated->position, &pGenerated->system}} : std::nullopt;
}


// The jump point of the system a gate site an expedition makes there is placed as (L11): its first, or
// null for a system of none.
const Space::Body *ModelSite(const Space::StarSystem &system)
{
	const auto model = std::ranges::find(system.bodies, Space::BodyKind::JumpPoint, &Space::Body::kind);
	return model == system.bodies.end() ? nullptr : &*model;
}


// The system the expedition's origin gate stands in: its venue's.
const std::string &OriginOf(const ExpeditionRules &rules, const World::Expedition &expedition)
{
	return Content::FindVenue(rules.content, expedition.venueId)->systemId;
}


// Whether a lane, a link or another expedition's gate is at the system's jump point already.
bool Taken(
    const entt::registry &registry, const ExpeditionRules &rules, const std::string &systemId,
    const std::string &jumpPoint)
{
	const int system = rules.content.galaxy.Find(systemId);
	if ((system >= 0 &&
	     Space::ExitThrough(rules.content.galaxy, static_cast<std::size_t>(system), jumpPoint)) ||
	    Jettison::Transit::Through(registry, {FrameId(systemId), jumpPoint}))
		return true;
	for (const auto [entity, each] : registry.view<const World::Expedition>().each())
		if (each.phase != ExpeditionPhase::Cancelled &&
		    ((OriginOf(rules, each) == systemId && each.jumpPoint == jumpPoint) ||
		     (each.targetSystemId == systemId && each.targetJumpPoint == jumpPoint)))
			return true;
	return false;
}


// Whether the principal directs an expedition's sponsor: the company's principal, or the director of
// the region's governor (L88), whom an AI-run region has none of.
bool Directs(
    const entt::registry &registry, const ExpeditionRules &rules, std::string_view principalId,
    const std::string &companyId, const std::string &regionId)
{
	const std::optional<std::string_view> director =
	    regionId.empty()
	        ? std::optional<std::string_view>{registry
	                                              .get<const World::Company>(rules.identities.Require(
	                                                  Kind::Company, companyId))
	                                              .principalId}
	        : World::DirectorOf(
	              registry, rules.identities,
	              registry.get<const World::Region>(rules.identities.Require(Kind::Region, regionId)));
	return director && !director->empty() && *director == principalId;
}


// The account an expedition's sponsor pays from and is paid back to: its company's, or its region's
// public account (L88).
World::Account &AccountOf(
    entt::registry &registry, const ExpeditionRules &rules, const std::string &companyId,
    const std::string &regionId)
{
	return registry.get<World::Account>(
	    regionId.empty() ? rules.identities.Require(Kind::CompanyAccount, companyId)
	                     : rules.identities.Require(Kind::PublicAccount, regionId));
}


// The part of the services charged as the expedition is funded, never refunded.
std::int64_t Mobilisation(const Content::ExpeditionTuning &tuning)
{
	return Jettison::Math::MulDiv(
	           tuning.services, tuning.mobilisationBps, Core::kWholeBps, Jettison::Math::Round::HalfUp)
	    .value();
}


// The steps a preparation may take before it pauses, from funding and from each extension (L88).
std::uint64_t DeadlineSteps(const ExpeditionRules &rules)
{
	return std::uint64_t{rules.tuning.deadlineDays} * rules.periods.daySteps;
}


Result Funded(
    SimWorld &world, const ExpeditionRules &rules, const Actor &actor, const FundExpedition &fund)
{
	entt::registry &registry = world.Registry();
	const bool government = !fund.regionId.empty();
	const entt::entity sponsor = government ? rules.identities.Find(Kind::Region, fund.regionId)
	                                        : rules.identities.Find(Kind::Company, fund.companyId);
	const Content::VenueDefinition *pVenue = Content::FindVenue(rules.content, fund.venueId);
	const std::optional<Place> target = PlaceOf(registry, rules, fund.targetSystemId);
	if (government != fund.companyId.empty() || sponsor == entt::null || !pVenue || !target)
		return Result::UnknownTarget;
	if (!Directs(registry, rules, actor.id, fund.companyId, fund.regionId))
		return Result::NotAuthorised;

	// An accessible origin: a venue whose station is there to deliver at, and for a government one
	// serving its region, where its tenders deliver (L88).
	if (rules.fleet.StationOf(registry, fund.venueId) == entt::null ||
	    (government &&
	     std::ranges::find(pVenue->regions, fund.regionId, &Content::RegionSelection::regionId) ==
	         pVenue->regions.end()))
		return Result::WrongVenue;
	// A target jump point of none is a gate site of the expedition's own (L11), made as it arrives.
	const bool site = fund.targetJumpPoint.empty();
	const std::optional<Place> origin = PlaceOf(registry, rules, pVenue->systemId);
	if (!origin ||
	    Space::Gates::FindGate(registry, FrameId(pVenue->systemId), fund.jumpPoint) == entt::null ||
	    (site ? !ModelSite(*target->pSystem)
	          : Space::Gates::FindGate(registry, FrameId(fund.targetSystemId), fund.targetJumpPoint) ==
	                entt::null))
		return Result::UnknownTarget;

	// Another system, far enough that no flight arrives in the step it launches.
	if (pVenue->systemId == fund.targetSystemId ||
	    glm::distance(origin->position, target->position) < rules.tuning.leastLightYears)
		return Result::InvalidQuantity;
	if (Taken(registry, rules, pVenue->systemId, fund.jumpPoint) ||
	    (!site && Taken(registry, rules, fund.targetSystemId, fund.targetJumpPoint)))
		return Result::SiteTaken;
	World::Account &account = AccountOf(registry, rules, fund.companyId, fund.regionId);
	const std::int64_t contingency = Jettison::Math::MulDiv(
	                                     rules.tuning.services, rules.tuning.contingencyBps,
	                                     Core::kWholeBps, Jettison::Math::Round::HalfUp)
	                                     .value();
	// A government holds its equipment's public tenders at funding too (L88, D-168); a company buys
	// its equipment at the market with its own credits as it goes, and what it holds is none of it.
	const std::int64_t equipment = government ? rules.tuning.publicEquipment : 0;
	const std::int64_t cost = rules.tuning.services + contingency + equipment;
	if (account.balance < cost)
		return Result::InsufficientFunds;

	account.balance -= cost;
	const std::string id = rules.identities.MustIssue(Kind::Expedition);
	const entt::entity created = rules.identities.MustCreate(registry, Kind::Expedition, id);
	registry.emplace<World::Expedition>(
	    created, World::Expedition{
	                 .companyId = fund.companyId,
	                 .regionId = fund.regionId,
	                 .venueId = fund.venueId,
	                 .jumpPoint = fund.jumpPoint,
	                 .targetSystemId = fund.targetSystemId,
	                 .targetJumpPoint = site ? "Gate" + id : fund.targetJumpPoint,
	                 .reserved = cost - Mobilisation(rules.tuning),
	                 .deadline = world.Clock().Step() + DeadlineSteps(rules)});
	registry.emplace<World::Stock>(created);
	world.Events().Emit(
	    World::Activity{
	        .what = "expedition-funded",
	        .companyId = fund.companyId,
	        .placeId = fund.venueId,
	        .credits = -cost});
	return Result::Succeeded;
}


Result Delivered(
    SimWorld &world, const ExpeditionRules &rules, const Actor &actor, const DeliverExpedition &deliver)
{
	entt::registry &registry = world.Registry();
	const entt::entity project = rules.identities.Find(Kind::Expedition, deliver.expeditionId);
	const entt::entity ship = rules.identities.Find(Kind::Ship, deliver.shipId);
	if (project == entt::null || ship == entt::null)
		return Result::UnknownTarget;
	if (!World::Owns(registry, rules.identities, actor.id, ship))
		return Result::NotAuthorised;
	const World::Ship &record = registry.get<const World::Ship>(ship);
	World::Expedition &expedition = registry.get<World::Expedition>(project);
	if (expedition.companyId != record.companyId || expedition.phase != ExpeditionPhase::Preparing)
		return Result::Closed;
	if (record.dockedAt.empty())
		return Result::NotDocked;
	if (World::SettingOut(registry, ship))
		return Result::Travelling;
	if (record.dockedAt != expedition.venueId)
		return Result::WrongVenue;

	World::Stock &stock = registry.get<World::Stock>(project);
	if (!Unload(
	        world, rules.tuning.inputs, registry.get<World::Cargo>(ship), stock, record, deliver.shipId,
	        "expedition-goods"))
		return Result::InsufficientStock;

	(void)World::Equip(world, project, rules.tuning.inputs);
	return Result::Succeeded;
}


// The expedition, and whether the actor's principal directs its sponsor: what a sponsor's command
// first asks.
std::pair<entt::entity, Result> Owned(
    const entt::registry &registry, const ExpeditionRules &rules, const Actor &actor,
    const std::string &expeditionId)
{
	const entt::entity project = rules.identities.Find(Kind::Expedition, expeditionId);
	if (project == entt::null)
		return {project, Result::UnknownTarget};
	const World::Expedition &expedition = registry.get<const World::Expedition>(project);
	return {
	    project, Directs(registry, rules, actor.id, expedition.companyId, expedition.regionId)
	                 ? Result::Succeeded
	                 : Result::NotAuthorised};
}


Result Launched(
    SimWorld &world, const ExpeditionRules &rules, const Actor &actor, const LaunchExpedition &launch)
{
	entt::registry &registry = world.Registry();
	const auto [project, owned] = Owned(registry, rules, actor, launch.expeditionId);
	if (owned != Result::Succeeded)
		return owned;
	World::Expedition &expedition = registry.get<World::Expedition>(project);
	const std::uint64_t now = world.Clock().Step();
	const std::uint64_t worked =
	    expedition.begun + (std::uint64_t{rules.tuning.workDays} * rules.periods.daySteps);
	if (expedition.phase != ExpeditionPhase::Building || now < worked || now >= expedition.deadline)
		return Result::Closed;

	// The flight quoted from the systems' positions, the terms frozen with it.
	const std::string &originId = OriginOf(rules, expedition);
	const double lightYears = glm::distance(
	    PlaceOf(registry, rules, originId)->position,
	    PlaceOf(registry, rules, expedition.targetSystemId)->position);
	const double flight = lightYears * kHoursPerLightYear / rules.tuning.ftlMultiple /
	                      rules.tuning.pacing * kMillisecondsPerHour;
	if (!(flight < kMostFlightMilliseconds))
		return Result::InvalidQuantity;

	// The services paid from what is held, the rest released; what is held short of them waits for the
	// cap raised (L88).
	const std::int64_t services = rules.tuning.services - Mobilisation(rules.tuning);
	if (expedition.reserved < services)
		return Result::InsufficientFunds;
	AccountOf(registry, rules, expedition.companyId, expedition.regionId).balance +=
	    expedition.reserved - services;
	world.Events().Emit(
	    World::Activity{
	        .what = "expedition-launched",
	        .companyId = expedition.companyId,
	        .placeId = expedition.targetSystemId,
	        .credits = expedition.reserved - services});
	expedition.reserved = 0;
	expedition.phase = ExpeditionPhase::InFlight;
	expedition.lightYears = lightYears;
	expedition.ftlMultiple = rules.tuning.ftlMultiple;
	expedition.pacing = rules.tuning.pacing;
	expedition.convention = World::kFlightConvention;
	expedition.launchedAt = RunningOf(registry, rules.identities);
	expedition.flightMilliseconds =
	    std::max<std::uint64_t>(1, static_cast<std::uint64_t>(std::llround(flight)));
	expedition.commissioningMilliseconds = static_cast<std::uint64_t>(
	    std::llround(rules.tuning.commissioningHours * kMillisecondsPerHour));

	// The carrier leaves from the origin gate, through none.
	const entt::entity gate = Space::Gates::FindGate(registry, FrameId(originId), expedition.jumpPoint);
	registry.emplace_or_replace<Jettison::Sim::Transform>(
	    project, registry.get<const Jettison::Sim::Transform>(gate));
	registry.emplace_or_replace<Jettison::Sim::InFrame>(project, FrameId(originId));
	Jettison::Transit::Depart(registry, project);
	return Result::Succeeded;
}


// The jump points round the planet: its system's, and those added while the world runs.
std::vector<const Space::Body *> GatesOf(
    const entt::registry &registry, const Space::StarSystem &system, std::string_view planet)
{
	std::vector<const Space::Body *> gates;
	const auto take = [&](const std::vector<Space::Body> &bodies)
	{
		for (const Space::Body &body : bodies)
			if (body.kind == Space::BodyKind::JumpPoint && body.parent == planet)
				gates.push_back(&body);
	};
	take(system.bodies);
	if (const Space::GateSites *pSites = Space::SitesOf(registry, FrameId(system.name)))
		take(pSites->sites);
	return gates;
}


// Whether one of the planet's gates leads to another planet of its system.
bool HasMoongate(
    const entt::registry &registry, const ExpeditionRules &rules, std::size_t system,
    const std::vector<const Space::Body *> &gates)
{
	return std::ranges::any_of(
	    gates,
	    [&](const Space::Body *pGate)
	    {
		    const std::optional<Space::Exit> exit =
		        Space::ExitThrough(rules.content.galaxy, registry, system, pGate->name);
		    return exit && exit->destination == system;
	    });
}


// A moongate's site over the planet, past its last gate, named for the planet it leads to.
Space::Body MoongateSite(
    const Space::Body &model, std::string_view planet, std::string_view toward,
    const std::vector<const Space::Body *> &gates)
{
	const auto bare = [](std::string_view name)
	{ return name.starts_with(kPlanetPrefix) ? name.substr(kPlanetPrefix.size()) : name; };
	Space::Body site = model;
	site.name = std::format("{}{}{}", kMoongatePrefix, bare(planet), bare(toward));
	site.parent = planet;
	for (const Space::Body *pGate : gates)
		site.orbit.meanAnomalyAtEpoch = std::max(
		    site.orbit.meanAnomalyAtEpoch,
		    pGate->orbit.meanAnomalyAtEpoch + kGateSpacingMetres / model.orbit.semiMajorAxis);
	return site;
}


Result Hauled(
    SimWorld &world, const ExpeditionRules &rules, const Actor &actor, const HaulMoongate &haul)
{
	entt::registry &registry = world.Registry();
	const entt::entity ship = rules.identities.Find(Kind::Ship, haul.shipId);
	if (ship == entt::null)
		return Result::UnknownTarget;
	if (!World::Owns(registry, rules.identities, actor.id, ship))
		return Result::NotAuthorised;
	const World::Ship &record = registry.get<const World::Ship>(ship);
	if (record.dockedAt.empty())
		return Result::NotDocked;
	if (World::SettingOut(registry, ship))
		return Result::Travelling;
	const Content::VenueDefinition *pVenue = Content::FindVenue(rules.content, record.dockedAt);
	const Space::Galaxy &galaxy = rules.content.galaxy;
	const int found = pVenue ? galaxy.Find(pVenue->systemId) : -1;
	if (found < 0 || !(galaxy.secondsPerAu > 0.0))
		return Result::UnknownTarget;
	const auto index = static_cast<std::size_t>(found);
	const Space::StarSystem &system = rules.content.systems[index];
	const auto planetOf = [&](const std::string &name) -> const Space::Body *
	{
		const int at = system.Find(name);
		return at >= 0 && system.bodies[static_cast<std::size_t>(at)].kind == Space::BodyKind::Planet
		           ? &system.bodies[static_cast<std::size_t>(at)]
		           : nullptr;
	};
	const Space::Body *pPlanet = planetOf(haul.planetId);
	const Space::Body *pPartner = planetOf(haul.partnerPlanetId);
	const Space::Body *pModel = ModelSite(system);
	if (!pPlanet || !pPartner || !pModel)
		return Result::UnknownTarget;
	if (pPlanet == pPartner)
		return Result::InvalidQuantity;
	const std::vector<const Space::Body *> planetGates = GatesOf(registry, system, haul.planetId);
	const std::vector<const Space::Body *> partnerGates =
	    GatesOf(registry, system, haul.partnerPlanetId);
	if (!HasMoongate(registry, rules, index, partnerGates))
		return Result::UnknownTarget;
	const std::array<Space::Body, 2> sites{
	    MoongateSite(*pModel, haul.planetId, haul.partnerPlanetId, planetGates),
	    MoongateSite(*pModel, haul.partnerPlanetId, haul.planetId, partnerGates)};
	if (HasMoongate(registry, rules, index, planetGates) ||
	    std::ranges::any_of(
	        sites, [&](const Space::Body &site)
	        { return Space::FindBody(system, registry, site.name) != nullptr; }))
		return Result::SiteTaken;

	const Content::MoongateTuning &tuning = rules.content.tuning.moongates;
	World::Account &account =
	    registry.get<World::Account>(rules.identities.Require(Kind::CompanyAccount, record.companyId));
	if (account.balance < tuning.services)
		return Result::InsufficientFunds;
	World::Cargo &cargo = registry.get<World::Cargo>(ship);
	const auto held = [&](const Content::ItemTotes &good)
	{
		const auto lot = std::ranges::find(cargo.lots, good.itemId, &World::Lot::itemId);
		return lot != cargo.lots.end() && lot->totes >= good.totes;
	};
	if (!std::ranges::all_of(tuning.inputs, held))
		return Result::InsufficientStock;

	account.balance -= tuning.services;
	for (const Content::ItemTotes &good : tuning.inputs)
		std::ranges::find(cargo.lots, good.itemId, &World::Lot::itemId)->totes -= good.totes;
	std::erase_if(cargo.lots, [](const World::Lot &lot) { return lot.totes == 0; });

	// The planets' usual passage, the farther one's distance from the star, as a galaxy's moongates'
	// are.
	const double usualMetres = std::max(pPlanet->orbit.semiMajorAxis, pPartner->orbit.semiMajorAxis);
	const std::uint64_t frame = FrameId(system.name);
	const entt::entity first = rules.fleet.Gates().AddSite(world, frame, sites[0]);
	const entt::entity second = rules.fleet.Gates().AddSite(world, frame, sites[1]);
	(void)Jettison::Transit::Join(
	    registry, {{frame, sites[0].name},
	               {frame, sites[1].name},
	               Space::PassageWithin(galaxy, usualMetres).seconds});
	for (const auto &[gate, site] : {std::pair{first, &sites[0]}, std::pair{second, &sites[1]}})
		registry.emplace<World::GateFare>(
		    gate, World::GateFare{
		              .gateId = site->name,
		              .operatorId = {},
		              .moongate = true,
		              .companyId = record.companyId});
	world.Events().Emit(
	    World::Activity{
	        .what = "moongate-hauled",
	        .companyId = record.companyId,
	        .shipId = haul.shipId,
	        .placeId = haul.planetId,
	        .toId = haul.partnerPlanetId,
	        .credits = -tuning.services});
	return Result::Succeeded;
}


Result Banned(SimWorld &world, const ExpeditionRules &rules, const Actor &actor, const SetPairBans &set)
{
	entt::registry &registry = world.Registry();
	const auto [project, owned] = Owned(registry, rules, actor, set.expeditionId);
	std::vector<std::string> banned = set.banned;
	std::ranges::sort(banned);
	if (project == entt::null || std::ranges::adjacent_find(banned) != banned.end() ||
	    !std::ranges::all_of(
	        banned, [&](const std::string &id)
	        { return rules.identities.Find(Kind::Company, id) != entt::null; }))
		return Result::UnknownTarget;
	if (owned != Result::Succeeded)
		return owned;
	registry.get<World::Expedition>(project).banned = std::move(banned);
	return Result::Succeeded;
}


Result Outaged(
    SimWorld &world, const ExpeditionRules &rules, const Actor &actor, const SetPairOutage &set)
{
	entt::registry &registry = world.Registry();
	const auto [project, owned] = Owned(registry, rules, actor, set.expeditionId);
	if (owned != Result::Succeeded)
		return owned;
	World::Expedition &expedition = registry.get<World::Expedition>(project);
	if (expedition.phase < ExpeditionPhase::InFlight)
		return Result::Closed;
	if (!std::isfinite(set.hours) || set.hours < 0.0 || set.hours > kMostOutageHours)
		return Result::InvalidQuantity;
	const auto milliseconds =
	    static_cast<std::uint64_t>(std::llround(set.hours * kMillisecondsPerHour));
	expedition.outageUntil =
	    milliseconds == 0 ? 0 : RunningOf(registry, rules.identities) + milliseconds;
	world.Events().Emit(
	    World::Activity{
	        .what = milliseconds == 0 ? "pair-restored" : "pair-outage",
	        .companyId = expedition.companyId,
	        .placeId = expedition.targetSystemId});
	return Result::Succeeded;
}


Result Cancelled(
    SimWorld &world, const ExpeditionRules &rules, const Actor &actor, const CancelExpedition &cancel)
{
	entt::registry &registry = world.Registry();
	const auto [project, owned] = Owned(registry, rules, actor, cancel.expeditionId);
	if (owned != Result::Succeeded)
		return owned;
	World::Expedition &expedition = registry.get<World::Expedition>(project);
	if (expedition.phase != ExpeditionPhase::Preparing && expedition.phase != ExpeditionPhase::Building)
		return Result::Closed;

	// What it holds back to its sponsor, which it came from; the mobilisation and what was paid stay
	// spent. A government's open tenders follow as the step's tenders run (Procurement::kTenders).
	AccountOf(registry, rules, expedition.companyId, expedition.regionId).balance +=
	    expedition.reserved;
	world.Events().Emit(
	    World::Activity{
	        .what = "expedition-cancelled",
	        .companyId = expedition.companyId,
	        .placeId = expedition.venueId,
	        .credits = expedition.reserved});
	expedition.reserved = 0;
	expedition.phase = ExpeditionPhase::Cancelled;

	// A company's equipment delivered back into its stock at the venue, as far as the warehouse has
	// room; the rest, and a government's, the expedition holds, as a cancelled project does.
	auto *pStock = registry.try_get<World::Stock>(project);
	if (!pStock || !expedition.regionId.empty())
		return Result::Succeeded;
	World::Stock &store = registry.get_or_emplace<World::Stock>(
	    rules.identities.Require(Kind::Company, expedition.companyId));
	for (World::Holding &holding : pStock->holdings)
		holding.available -= AddTotes(store, holding.venueId, holding.itemId, holding.available);
	std::erase_if(
	    pStock->holdings, [](const World::Holding &holding) { return holding.available == 0; });
	if (pStock->holdings.empty())
		registry.remove<World::Stock>(project);
	return Result::Succeeded;
}


Result Extended(
    SimWorld &world, const ExpeditionRules &rules, const Actor &actor, const ExtendExpedition &extend)
{
	entt::registry &registry = world.Registry();
	const auto [project, owned] = Owned(registry, rules, actor, extend.expeditionId);
	if (owned != Result::Succeeded)
		return owned;
	World::Expedition &expedition = registry.get<World::Expedition>(project);
	const std::uint64_t now = world.Clock().Step();
	if ((expedition.phase != ExpeditionPhase::Preparing &&
	     expedition.phase != ExpeditionPhase::Building) ||
	    now < expedition.deadline)
		return Result::Closed;

	// Its origin gate's work goes on from where it paused, or from now if it began paused.
	if (expedition.phase == ExpeditionPhase::Building)
		expedition.begun += now - std::max(expedition.deadline, expedition.begun);
	expedition.deadline = now + DeadlineSteps(rules);
	world.Events().Emit(
	    World::Activity{
	        .what = "expedition-extended",
	        .companyId = expedition.companyId,
	        .placeId = expedition.venueId});
	return Result::Succeeded;
}


Result Raised(
    SimWorld &world, const ExpeditionRules &rules, const Actor &actor, const RaiseExpeditionCap &raise)
{
	entt::registry &registry = world.Registry();
	const auto [project, owned] = Owned(registry, rules, actor, raise.expeditionId);
	if (owned != Result::Succeeded)
		return owned;
	World::Expedition &expedition = registry.get<World::Expedition>(project);
	if (expedition.phase != ExpeditionPhase::Preparing && expedition.phase != ExpeditionPhase::Building)
		return Result::Closed;
	if (raise.credits < 1 || raise.credits > Core::kMaxCredits - expedition.reserved)
		return Result::InvalidQuantity;
	World::Account &account = AccountOf(registry, rules, expedition.companyId, expedition.regionId);
	if (account.balance < raise.credits)
		return Result::InsufficientFunds;
	account.balance -= raise.credits;
	expedition.reserved += raise.credits;
	world.Events().Emit(
	    World::Activity{
	        .what = "expedition-cap-raised",
	        .companyId = expedition.companyId,
	        .placeId = expedition.venueId,
	        .credits = -raise.credits});
	return Result::Succeeded;
}


// The carrier comes out at its target's gate, through no gate and no lane, and its commissioning
// starts as it arrives. A site of its own (L11) it makes there as it comes out, with its gate: placed
// as the system's first jump point is, kSiteTurn further round its planet for each site the system has
// with it, its frame and gate published in this step (Space::Gates::AddSite).
void Arrive(SimWorld &world, const ExpeditionRules &rules, entt::entity project)
{
	entt::registry &registry = world.Registry();
	World::Expedition &expedition = registry.get<World::Expedition>(project);
	const std::uint64_t frame = FrameId(expedition.targetSystemId);
	entt::entity gate = Space::Gates::FindGate(registry, frame, expedition.targetJumpPoint);
	if (gate == entt::null)
	{
		Space::Body site = *ModelSite(*PlaceOf(registry, rules, expedition.targetSystemId)->pSystem);
		const Space::GateSites *pSites = Space::SitesOf(registry, frame);
		site.name = expedition.targetJumpPoint;
		site.orbit.meanAnomalyAtEpoch +=
		    kSiteTurn * static_cast<double>((pSites ? pSites->sites.size() : 0) + 1);
		gate = rules.fleet.Gates().AddSite(world, frame, std::move(site));
	}
	Jettison::Transit::Exit exit{registry.get<const Jettison::Sim::Transform>(gate), {}, 0.0};
	Jettison::Transit::ComeOut(
	    registry, rules.fleet.Physics(), std::span{&project, 1}, std::span{&frame, 1},
	    std::span{&exit, 1}, Space::LaneTravel::kArrivalClearance);
	expedition.arrivedAt = expedition.launchedAt + expedition.flightMilliseconds;
	expedition.phase = ExpeditionPhase::Commissioning;
	world.Events().Emit(
	    World::Activity{
	        .what = "expedition-arrived",
	        .companyId = expedition.companyId,
	        .placeId = expedition.targetSystemId});
}


// Both gates ready: the pair joined as one link, in the step that opens it, so a save holds both or
// neither; the carrier is part of the remote gate. Funding refused another expedition either jump
// point, so neither ends a link yet.
void Open(SimWorld &world, const ExpeditionRules &rules, entt::entity project)
{
	entt::registry &registry = world.Registry();
	World::Expedition &expedition = registry.get<World::Expedition>(project);
	(void)Jettison::Transit::Join(
	    registry, {{FrameId(OriginOf(rules, expedition)), expedition.jumpPoint},
	               {FrameId(expedition.targetSystemId), expedition.targetJumpPoint},
	               expedition.lightYears * rules.tuning.laneSecondsPerLightYear});

	// Its gates' fares, at a scale of 1, and their tolls the sponsor's (L10): no organisation operates
	// a company's, so its principal sets them (Travel::SetFareScale). A government's are public assets
	// (L88), run by its region's governor as a lane's are, their tolls the regions' below, and its
	// crossing supplies stocked in the pair's own Stock, which its tenders deliver into.
	const std::string operatorId =
	    expedition.regionId.empty()
	        ? std::string{}
	        : registry
	              .get<const World::Region>(rules.identities.Require(Kind::Region, expedition.regionId))
	              .governorId;
	if (!expedition.regionId.empty())
		registry.emplace<World::Stock>(project);
	for (const auto &[systemId, jumpPoint] :
	     {std::pair{OriginOf(rules, expedition), expedition.jumpPoint},
	      std::pair{expedition.targetSystemId, expedition.targetJumpPoint}})
	{
		World::GateFare fare;
		fare.gateId = jumpPoint;
		fare.operatorId = operatorId;
		fare.companyId = expedition.companyId;
		registry.emplace<World::GateFare>(
		    Space::Gates::FindGate(registry, FrameId(systemId), jumpPoint), std::move(fare));
	}
	registry.remove<Jettison::Sim::Transform, Jettison::Sim::InFrame>(project);
	expedition.phase = ExpeditionPhase::Open;
	world.Events().Emit(
	    World::Activity{
	        .what = "expedition-open",
	        .companyId = expedition.companyId,
	        .placeId = expedition.targetSystemId});
}


// Commissioned: ready, and Blocked until its pair is back in service, if it is out (L10).
void Block(SimWorld &world, entt::entity project)
{
	World::Expedition &expedition = world.Registry().get<World::Expedition>(project);
	expedition.phase = ExpeditionPhase::Blocked;
	if (expedition.outageUntil > 0)
		world.Events().Emit(
		    World::Activity{
		        .what = "expedition-blocked",
		        .companyId = expedition.companyId,
		        .placeId = expedition.targetSystemId});
}


// The pair back in service as its outage ends.
void Restore(SimWorld &world, entt::entity project)
{
	World::Expedition &expedition = world.Registry().get<World::Expedition>(project);
	if (expedition.outageUntil == 0)
		return;
	expedition.outageUntil = 0;
	world.Events().Emit(
	    World::Activity{
	        .what = "pair-restored",
	        .companyId = expedition.companyId,
	        .placeId = expedition.targetSystemId});
}


// As the running clock is observed: each expedition whose arrival it has reached arrives, each whose
// commissioning it has passed is ready, each pair whose outage it has passed is back in service, and
// each ready and in service opens, in its ID's order.
void Advance(SimWorld &world, const ExpeditionRules &rules)
{
	entt::registry &registry = world.Registry();
	const std::uint64_t running = RunningOf(registry, rules.identities);
	const auto idOf = [&](entt::entity entity, const World::Expedition &)
	{ return registry.get<const World::Identity>(entity).id; };
	for (const entt::entity project :
	     World::InIssuedOrder<World::Expedition>(registry, Kind::Expedition, idOf))
	{
		const World::Expedition &expedition = registry.get<const World::Expedition>(project);
		if (expedition.phase == ExpeditionPhase::InFlight &&
		    running >= expedition.launchedAt + expedition.flightMilliseconds)
			Arrive(world, rules, project);
		if (expedition.phase == ExpeditionPhase::Commissioning &&
		    running >= expedition.arrivedAt + expedition.commissioningMilliseconds)
			Block(world, project);
		if (running >= expedition.outageUntil)
			Restore(world, project);
		if (expedition.phase == ExpeditionPhase::Blocked && expedition.outageUntil == 0)
			Open(world, rules, project);
	}
}
} // namespace


Observed RegisterExpeditions(
    SimWorld &world, Command::Requests &requests, World::Identities &identities,
    const Travel::Fleet &fleet, const Content::ContentSet &content)
{
	auto rules =
	    std::make_shared<ExpeditionRules>(identities, fleet, content, content.tuning.expeditions);
	rules->periods = World::PeriodsOf(world.FixedStep(), content.tuning.economy.intervalSeconds);
	requests.Register<FundExpedition>(
	    std::string{kFundExpedition}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const FundExpedition &fund)
	    { return Funded(target, *rules, actor, fund); });
	requests.Register<DeliverExpedition>(
	    std::string{kDeliverExpedition}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const DeliverExpedition &deliver)
	    { return Delivered(target, *rules, actor, deliver); });
	requests.Register<LaunchExpedition>(
	    std::string{kLaunchExpedition}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const LaunchExpedition &launch)
	    { return Launched(target, *rules, actor, launch); });
	requests.Register<CancelExpedition>(
	    std::string{kCancelExpedition}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const CancelExpedition &cancel)
	    { return Cancelled(target, *rules, actor, cancel); });
	requests.Register<ExtendExpedition>(
	    std::string{kExtendExpedition}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const ExtendExpedition &extend)
	    { return Extended(target, *rules, actor, extend); });
	requests.Register<RaiseExpeditionCap>(
	    std::string{kRaiseExpeditionCap}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const RaiseExpeditionCap &raise)
	    { return Raised(target, *rules, actor, raise); });
	requests.Register<SetPairBans>(
	    std::string{kSetPairBans}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const SetPairBans &set)
	    { return Banned(target, *rules, actor, set); });
	requests.Register<SetPairOutage>(
	    std::string{kSetPairOutage}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const SetPairOutage &set)
	    { return Outaged(target, *rules, actor, set); });
	requests.Register<HaulMoongate>(
	    std::string{kHaulMoongate}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const HaulMoongate &haul)
	    { return Hauled(target, *rules, actor, haul); });
	return [rules](SimWorld &target) { Advance(target, *rules); };
}
} // namespace Manifest::Company
