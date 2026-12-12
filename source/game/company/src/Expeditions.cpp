#include "Ports.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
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
		if ((OriginOf(rules, each) == systemId && each.jumpPoint == jumpPoint) ||
		    (each.targetSystemId == systemId && each.targetJumpPoint == jumpPoint))
			return true;
	return false;
}


// The part of the services charged as the expedition is funded, never refunded.
std::int64_t Mobilisation(const Content::ExpeditionTuning &tuning)
{
	return Jettison::Math::MulDiv(
	           tuning.services, tuning.mobilisationBps, Core::kWholeBps, Jettison::Math::Round::HalfUp)
	    .value();
}


Result Funded(
    SimWorld &world, const ExpeditionRules &rules, const Actor &actor, const FundExpedition &fund)
{
	entt::registry &registry = world.Registry();
	const entt::entity company = rules.identities.Find(Kind::Company, fund.companyId);
	const Content::VenueDefinition *pVenue = Content::FindVenue(rules.content, fund.venueId);
	const std::optional<Place> target = PlaceOf(registry, rules, fund.targetSystemId);
	if (company == entt::null || !pVenue || !target)
		return Result::UnknownTarget;
	if (registry.get<const World::Company>(company).principalId != actor.id)
		return Result::NotAuthorised;

	// An accessible origin: a venue whose station is there to deliver at.
	if (rules.fleet.StationOf(registry, fund.venueId) == entt::null)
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
	World::Account &account =
	    registry.get<World::Account>(rules.identities.Require(Kind::CompanyAccount, fund.companyId));
	const std::int64_t contingency = Jettison::Math::MulDiv(
	                                     rules.tuning.services, rules.tuning.contingencyBps,
	                                     Core::kWholeBps, Jettison::Math::Round::HalfUp)
	                                     .value();
	const std::int64_t cost = rules.tuning.services + contingency;
	if (account.balance < cost)
		return Result::InsufficientFunds;

	account.balance -= cost;
	const std::string id = rules.identities.MustIssue(Kind::Expedition);
	const entt::entity created = rules.identities.MustCreate(registry, Kind::Expedition, id);
	registry.emplace<World::Expedition>(
	    created, World::Expedition{
	                 .companyId = fund.companyId,
	                 .venueId = fund.venueId,
	                 .jumpPoint = fund.jumpPoint,
	                 .targetSystemId = fund.targetSystemId,
	                 .targetJumpPoint = site ? "Gate" + id : fund.targetJumpPoint,
	                 .reserved = cost - Mobilisation(rules.tuning)});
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
	if (record.dockedAt != expedition.venueId)
		return Result::WrongVenue;

	World::Stock &stock = registry.get<World::Stock>(project);
	if (!Unload(
	        world, rules.tuning.inputs, registry.get<World::Cargo>(ship), stock, record, deliver.shipId,
	        "expedition-goods"))
		return Result::InsufficientStock;

	// All in: consumed at once, the gates built from them, and the origin gate worked from this step.
	if (AllIn(stock, rules.tuning.inputs))
	{
		registry.remove<World::Stock>(project);
		expedition.phase = ExpeditionPhase::Building;
		expedition.begun = world.Clock().Step();
		world.Events().Emit(
		    World::Activity{
		        .what = "expedition-building",
		        .companyId = expedition.companyId,
		        .placeId = expedition.venueId});
	}
	return Result::Succeeded;
}


Result Launched(
    SimWorld &world, const ExpeditionRules &rules, const Actor &actor, const LaunchExpedition &launch)
{
	entt::registry &registry = world.Registry();
	const entt::entity project = rules.identities.Find(Kind::Expedition, launch.expeditionId);
	if (project == entt::null)
		return Result::UnknownTarget;
	World::Expedition &expedition = registry.get<World::Expedition>(project);
	const entt::entity company = rules.identities.Require(Kind::Company, expedition.companyId);
	if (registry.get<const World::Company>(company).principalId != actor.id)
		return Result::NotAuthorised;
	const std::uint64_t worked =
	    expedition.begun + (std::uint64_t{rules.tuning.workDays} * rules.periods.daySteps);
	if (expedition.phase != ExpeditionPhase::Building || world.Clock().Step() < worked)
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

	// The services paid from what is held, the contingency released.
	const std::int64_t services =
	    std::min(expedition.reserved, rules.tuning.services - Mobilisation(rules.tuning));
	World::Account &account = registry.get<World::Account>(
	    rules.identities.Require(Kind::CompanyAccount, expedition.companyId));
	account.balance += expedition.reserved - services;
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


// The expedition, and whether the actor's principal owns its company: what an owner's command first
// asks.
std::pair<entt::entity, Result> Owned(
    const entt::registry &registry, const ExpeditionRules &rules, const Actor &actor,
    const std::string &expeditionId)
{
	const entt::entity project = rules.identities.Find(Kind::Expedition, expeditionId);
	if (project == entt::null)
		return {project, Result::UnknownTarget};
	const entt::entity company = rules.identities.Require(
	    Kind::Company, registry.get<const World::Expedition>(project).companyId);
	return {
	    project, registry.get<const World::Company>(company).principalId == actor.id
	                 ? Result::Succeeded
	                 : Result::NotAuthorised};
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
	// them, so its company's principal sets them (Travel::SetFareScale).
	for (const auto &[systemId, jumpPoint] :
	     {std::pair{OriginOf(rules, expedition), expedition.jumpPoint},
	      std::pair{expedition.targetSystemId, expedition.targetJumpPoint}})
	{
		World::GateFare fare;
		fare.gateId = jumpPoint;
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
	     InIssuedOrder<World::Expedition>(registry, Kind::Expedition, idOf))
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
	requests.Register<SetPairBans>(
	    std::string{kSetPairBans}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const SetPairBans &set)
	    { return Banned(target, *rules, actor, set); });
	requests.Register<SetPairOutage>(
	    std::string{kSetPairOutage}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const SetPairOutage &set)
	    { return Outaged(target, *rules, actor, set); });
	return [rules](SimWorld &target) { Advance(target, *rules); };
}
} // namespace Manifest::Company
