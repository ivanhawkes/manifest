#include "Ports.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <jettison/core/Assert.h>
#include <jettison/ecs/Scheduler.h>
#include <jettison/sim/SimWorld.h>

#include <manifest/company/Company.h>
#include <manifest/world/Periods.h>
#include <manifest/world/State.h>
#include <manifest/world/World.h>

namespace Manifest::Company
{
namespace
{
using Command::Actor;
using Command::Result;
using Jettison::Sim::SimWorld;
using World::ExtractionPhase;
using World::Kind;

struct ExtractionRules
{
	World::Identities &identities;
	const Content::ContentSet &content;
	const Content::ExtractionTuning &tuning;
	World::Periods periods{};
};


// The running clock's count: none before its first observation.
std::uint64_t RunningOf(const entt::registry &registry, const World::Identities &identities)
{
	const entt::entity clock = identities.Find(Kind::Clock, std::string{World::kRunningClockId});
	return clock == entt::null ? 0 : registry.get<const World::RunningClock>(clock).milliseconds;
}


// The entities with the component, in the order of their issued IDs' numbers.
template <typename T>
std::vector<entt::entity> InIssuedOrder(const entt::registry &registry, Kind kind, auto idOf)
{
	std::vector<std::pair<std::uint64_t, entt::entity>> ordered;
	for (const auto [entity, each] : registry.view<const T>().each())
		ordered.emplace_back(World::IssuedNumber(kind, idOf(entity, each)).value_or(0), entity);
	std::ranges::sort(ordered);
	std::vector<entt::entity> entities;
	for (const auto &[number, entity] : ordered)
		entities.push_back(entity);
	return entities;
}


// The region's concession, or null for none yet.
const World::Concession *ConcessionOf(const entt::registry &registry, entt::entity region)
{
	return registry.try_get<const World::Concession>(region);
}


// The venue serving the region, one with a station: one the scenario opens, or a port site built on.
// Null for any other.
const Content::VenueDefinition *Serving(
    const entt::registry &registry, const ExtractionRules &rules, std::string_view venueId,
    std::string_view regionId)
{
	const Content::VenueDefinition *pVenue = Content::FindVenue(rules.content, venueId);
	if (!pVenue || std::ranges::find(pVenue->regions, regionId, &Content::RegionSelection::regionId) ==
	                   pVenue->regions.end())
		return nullptr;
	if (pVenue->site.empty())
		return pVenue;
	const auto *pBuilt = registry.try_get<const World::Construction>(
	    rules.identities.Require(Kind::Market, pVenue->venueId));
	return pBuilt && pBuilt->phase == World::PortPhase::Built ? pVenue : nullptr;
}


// Whether the company's haul may go to the venue's warehouse without its operator's leave: a public
// venue's, or a port its own principal's organisation operates. Another's private port may refuse it
// (L04), so it is no destination.
bool Receives(
    const entt::registry &registry, const ExtractionRules &rules, const Content::VenueDefinition &venue,
    const World::Company &company)
{
	if (venue.isPublic)
		return true;
	const std::string &operatorId =
	    registry.get<const World::Broker>(rules.identities.Require(Kind::Broker, venue.venueId))
	        .operatorId;
	const entt::entity runBy = rules.identities.Find(Kind::Organisation, operatorId);
	return runBy != entt::null &&
	       registry.get<const World::Organisation>(runBy).principalId == company.principalId;
}


Result Observed(SimWorld &world, World::Identities &identities, const ObserveRunning &observe)
{
	if (observe.milliseconds == 0)
		return Result::InvalidQuantity;
	entt::registry &registry = world.Registry();
	const std::string clockId{World::kRunningClockId};
	entt::entity clock = identities.Find(Kind::Clock, clockId);
	if (clock == entt::null)
	{
		clock = identities.MustCreate(registry, Kind::Clock, clockId);
		registry.emplace<World::RunningClock>(clock);
	}
	std::uint64_t &running = registry.get<World::RunningClock>(clock).milliseconds;
	running += std::min(observe.milliseconds, std::numeric_limits<std::uint64_t>::max() - running);

	const auto idOf = [](entt::entity, const World::Concession &concession) { return concession.id; };
	for (const entt::entity region : InIssuedOrder<World::Concession>(registry, Kind::Concession, idOf))
	{
		World::Concession &concession = registry.get<World::Concession>(region);
		if (!concession.Exclusive())
			continue;
		concession.remainingMilliseconds -=
		    std::min(concession.remainingMilliseconds, observe.milliseconds);
		++concession.revision;
		if (!concession.Exclusive())
			world.Events().Emit(
			    World::Activity{
			        .what = "concession-expired",
			        .companyId = concession.companyId,
			        .placeId = concession.regionId});
	}
	return Result::Succeeded;
}


Result Started(
    SimWorld &world, const ExtractionRules &rules, const Actor &actor, const StartExtraction &start)
{
	entt::registry &registry = world.Registry();
	const entt::entity region = rules.identities.Find(Kind::Region, start.regionId);
	const entt::entity company = rules.identities.Find(Kind::Company, start.companyId);
	if (region == entt::null || company == entt::null || !registry.all_of<World::Deposits>(region))
		return Result::UnknownTarget;
	if (registry.get<const World::Company>(company).principalId != actor.id)
		return Result::NotAuthorised;

	// Exploitation needs infrastructure: none before the region's first port gives it a concession,
	// and only its company while that is exclusive.
	const World::Concession *pConcession = ConcessionOf(registry, region);
	if (!pConcession)
		return Result::Closed;
	if (pConcession->Exclusive() && pConcession->companyId != start.companyId)
		return Result::NotAuthorised;
	const Content::VenueDefinition *pVenue = Serving(registry, rules, start.venueId, start.regionId);
	if (!pVenue || !Receives(registry, rules, *pVenue, registry.get<const World::Company>(company)))
		return Result::WrongVenue;
	for (const auto [entity, extraction] : registry.view<const World::Extraction>().each())
		if (extraction.regionId == start.regionId && extraction.companyId == start.companyId)
			return Result::AlreadyQueued;

	const std::string id = rules.identities.MustIssue(Kind::Extraction);
	const entt::entity created = rules.identities.MustCreate(registry, Kind::Extraction, id);
	registry.emplace<World::Extraction>(
	    created,
	    World::Extraction{
	        .companyId = start.companyId, .regionId = start.regionId, .venueId = start.venueId});
	registry.emplace<World::Stock>(created);
	world.Events().Emit(
	    World::Activity{
	        .what = "extraction-start", .companyId = start.companyId, .placeId = start.regionId});
	return Result::Succeeded;
}


Result Delivered(
    SimWorld &world, const ExtractionRules &rules, const Actor &actor, const DeliverExtraction &deliver)
{
	entt::registry &registry = world.Registry();
	const entt::entity project = rules.identities.Find(Kind::Extraction, deliver.extractionId);
	const entt::entity ship = rules.identities.Find(Kind::Ship, deliver.shipId);
	if (project == entt::null || ship == entt::null)
		return Result::UnknownTarget;
	if (!World::Owns(registry, rules.identities, actor.id, ship))
		return Result::NotAuthorised;
	const World::Ship &record = registry.get<const World::Ship>(ship);
	World::Extraction &extraction = registry.get<World::Extraction>(project);
	if (extraction.companyId != record.companyId || extraction.phase != ExtractionPhase::Gathering)
		return Result::Closed;
	if (record.dockedAt.empty())
		return Result::NotDocked;
	if (!Serving(registry, rules, record.dockedAt, extraction.regionId))
		return Result::WrongVenue;

	World::Cargo &cargo = registry.get<World::Cargo>(ship);
	World::Stock &stock = registry.get<World::Stock>(project);
	bool delivered = false;
	for (const Content::ItemTotes &input : rules.tuning.inputs)
	{
		const auto lot = std::ranges::find(cargo.lots, input.itemId, &World::Lot::itemId);
		const std::uint64_t held = HeldTotes(stock, input.itemId);
		if (lot == cargo.lots.end() || held >= input.totes)
			continue;
		const std::uint64_t accepted =
		    AddTotes(stock, record.dockedAt, input.itemId, std::min(lot->totes, input.totes - held));
		lot->totes -= accepted;
		if (lot->totes == 0)
			cargo.lots.erase(lot);
		delivered = true;
		world.Events().Emit(
		    World::Activity{
		        .what = "extraction-goods",
		        .companyId = record.companyId,
		        .shipId = deliver.shipId,
		        .placeId = record.dockedAt,
		        .itemId = input.itemId,
		        .totes = accepted});
	}
	if (!delivered)
		return Result::InsufficientStock;

	// All in: consumed at once, and worked from this step.
	if (std::ranges::all_of(
	        rules.tuning.inputs, [&](const Content::ItemTotes &input)
	        { return HeldTotes(stock, input.itemId) >= input.totes; }))
	{
		registry.remove<World::Stock>(project);
		extraction.phase = ExtractionPhase::Working;
		world.Events().Emit(
		    World::Activity{
		        .what = "extraction-working",
		        .companyId = extraction.companyId,
		        .placeId = extraction.regionId});
	}
	return Result::Succeeded;
}


// Adds the totes to the item's lot, kept in item order.
void AddLot(std::vector<World::Lot> &lots, const std::string &itemId, std::uint64_t totes)
{
	const auto lot = std::ranges::lower_bound(lots, itemId, {}, &World::Lot::itemId);
	if (lot != lots.end() && lot->itemId == itemId)
		lot->totes += totes;
	else
		lots.insert(lot, {itemId, totes});
}


// An hour of the project's work: its haul received, its surface sent, and its reserves taken from.
void Work(SimWorld &world, const ExtractionRules &rules, World::Extraction &extraction)
{
	entt::registry &registry = world.Registry();
	World::Stock &owned =
	    registry.get<World::Stock>(rules.identities.Require(Kind::Company, extraction.companyId));
	std::vector<World::Lot> left;
	for (const World::Lot &lot : extraction.transit)
	{
		const std::uint64_t received = AddTotes(owned, extraction.venueId, lot.itemId, lot.totes);
		extraction.received += received;
		if (received < lot.totes)
			left.push_back({lot.itemId, lot.totes - received});
		if (received > 0)
			world.Events().Emit(
			    World::Activity{
			        .what = "extraction-received",
			        .companyId = extraction.companyId,
			        .placeId = extraction.venueId,
			        .itemId = lot.itemId,
			        .totes = received});
	}
	extraction.transit = std::move(left);
	for (const World::Lot &lot : std::exchange(extraction.surface, {}))
		AddLot(extraction.transit, lot.itemId, lot.totes);

	World::Deposits &deposits =
	    registry.get<World::Deposits>(rules.identities.Require(Kind::Region, extraction.regionId));
	std::uint64_t room = rules.tuning.totesPerHour;
	for (World::Lot &reserve : deposits.reserves)
	{
		const std::uint64_t taken = std::min(room, reserve.totes);
		if (taken == 0)
			continue;
		reserve.totes -= taken;
		room -= taken;
		extraction.extracted += taken;
		AddLot(extraction.surface, reserve.itemId, taken);
		world.Events().Emit(
		    World::Activity{
		        .what = "extracted",
		        .companyId = extraction.companyId,
		        .placeId = extraction.regionId,
		        .itemId = reserve.itemId,
		        .totes = taken});
	}
	if (extraction.surface.empty() && extraction.transit.empty())
	{
		extraction.phase = ExtractionPhase::Exhausted;
		world.Events().Emit(
		    World::Activity{
		        .what = "extraction-exhausted",
		        .companyId = extraction.companyId,
		        .placeId = extraction.regionId});
	}
}


void Advance(SimWorld &world, const ExtractionRules &rules)
{
	const std::uint64_t now = world.Clock().Step();
	if (!World::EndsPeriod(now, rules.periods.hourSteps))
		return;
	entt::registry &registry = world.Registry();
	const bool dayEnds = World::EndsPeriod(now, rules.periods.daySteps);
	const auto idOf = [&](entt::entity entity, const World::Extraction &)
	{ return registry.get<const World::Identity>(entity).id; };
	for (const entt::entity project :
	     InIssuedOrder<World::Extraction>(registry, Kind::Extraction, idOf))
	{
		World::Extraction &extraction = registry.get<World::Extraction>(project);
		if (extraction.phase != ExtractionPhase::Working)
			continue;
		if (!extraction.idle)
			Work(world, rules, extraction);
		if (!dayEnds || extraction.phase != ExtractionPhase::Working)
			continue;

		// The day to come's upkeep, or it is idle through it.
		World::Account &account = registry.get<World::Account>(
		    rules.identities.Require(Kind::CompanyAccount, extraction.companyId));
		extraction.idle = account.balance < rules.tuning.upkeep;
		if (extraction.idle)
			continue;
		account.balance -= rules.tuning.upkeep;
		world.Events().Emit(
		    World::Activity{
		        .what = "extraction-upkeep",
		        .companyId = extraction.companyId,
		        .placeId = extraction.regionId,
		        .credits = -rules.tuning.upkeep});
	}
}


// The last step of the hour, while any project works; never with none.
std::uint64_t AdvanceNext(const SimWorld &world, const ExtractionRules &rules)
{
	for (const auto [entity, extraction] : world.Registry().view<const World::Extraction>().each())
		if (extraction.phase == ExtractionPhase::Working)
			return World::LastStepOf(world.Clock().Step(), rules.periods.hourSteps);
	return std::numeric_limits<std::uint64_t>::max();
}
} // namespace


void GrantConcession(
    SimWorld &world, World::Identities &identities, const std::string &regionId,
    const std::string &companyId)
{
	entt::registry &registry = world.Registry();
	const entt::entity region = identities.Require(Kind::Region, regionId);
	const auto *pDeposits = registry.try_get<const World::Deposits>(region);
	if (!pDeposits || !pDeposits->frontier || ConcessionOf(registry, region))
		return;
	std::vector<std::string> scope;
	for (const World::Lot &reserve : pDeposits->reserves)
		scope.push_back(reserve.itemId);

	const std::uint64_t term = pDeposits->termMilliseconds;
	registry.emplace<World::Concession>(
	    region, World::Concession{
	                .id = identities.MustIssue(Kind::Concession),
	                .planetId = registry.get<const World::Region>(region).planetId,
	                .regionId = regionId,
	                .companyId = companyId,
	                .scope = std::move(scope),
	                .termMilliseconds = term,
	                .grantedAt = RunningOf(registry, identities),
	                .remainingMilliseconds = term,
	                .revision = 1});
	world.Events().Emit(
	    World::Activity{.what = "concession-granted", .companyId = companyId, .placeId = regionId});
}


void RegisterConcessions(
    SimWorld &world, Command::Requests &requests, World::Identities &identities,
    const Content::ContentSet &content)
{
	auto rules = std::make_shared<ExtractionRules>(identities, content, content.tuning.extraction);
	rules->periods = World::PeriodsOf(world.FixedStep(), content.tuning.economy.intervalSeconds);
	requests.Register<ObserveRunning>(
	    std::string{kObserveRunning}, kVersion, Command::ActorKind::Administrator,
	    [&identities](SimWorld &target, const Actor &, const ObserveRunning &observe)
	    { return Observed(target, identities, observe); });
	requests.Register<StartExtraction>(
	    std::string{kStartExtraction}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const StartExtraction &start)
	    { return Started(target, *rules, actor, start); });
	requests.Register<DeliverExtraction>(
	    std::string{kDeliverExtraction}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const DeliverExtraction &deliver)
	    { return Delivered(target, *rules, actor, deliver); });

	using Jettison::Ecs::Access;
	world.RegisterSystem(
	    {.name = std::string{kExtractionSystem},
	     .phase = Jettison::Ecs::TickPhase::Simulation,
	     .access =
	         Access::Of<
	             World::Extraction, World::Identity, World::Deposits, World::Stock, World::Account>()
	             .Writing<World::Extraction, World::Deposits, World::Stock, World::Account>(),
	     .after = {std::string{kPortSystem}},
	     .run = [rules, &world](entt::registry &, double) { Advance(world, *rules); },
	     .before = {std::string{kBerthSystem}}},
	    {.next = [rules](const SimWorld &target) { return AdvanceNext(target, *rules); }});
}
} // namespace Manifest::Company
