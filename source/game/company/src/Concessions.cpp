#include "Ports.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <jettison/core/Assert.h>
#include <jettison/ecs/Scheduler.h>
#include <jettison/math/Integer.h>
#include <jettison/sim/SimWorld.h>
#include <jettison/sim/Snapshot.h>

#include <manifest/company/Company.h>
#include <manifest/space/StarSystem.h>
#include <manifest/trade/Economy.h>
#include <manifest/types/Units.h>
#include <manifest/world/Haulage.h>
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
using World::ColonyPhase;
using World::ExtractionPhase;
using World::Kind;

struct ExtractionRules
{
	World::Identities &identities;
	const Content::ContentSet &content;
	const Content::ExtractionTuning &tuning;
	World::Periods periods{};
};


// The people a need's daily quantity is for.
constexpr double kPerThousand = 1'000.0;


// Whether the scenario's economy holds the region: a generated one (L12) is in none till its colony's
// port is built (L90).
bool InEconomy(const ExtractionRules &rules, std::string_view regionId)
{
	return std::ranges::any_of(
	    Content::SelectedScenario(rules.content).regions,
	    [&](const Content::RegionDefinition &region) { return region.regionId == regionId; });
}


// Whether the region is on a planet of a system the world generated (L12), which its colony
// terraforms (L90).
bool OnGeneratedWorld(
    const entt::registry &registry, const ExtractionRules &rules, const std::string &regionId)
{
	const std::string &planetId =
	    registry.get<const World::Region>(rules.identities.Require(Kind::Region, regionId)).planetId;
	for (const auto [holder, generated] : registry.view<const Space::GeneratedSystem>().each())
		if (generated.system.Find(planetId) >= 0)
			return true;
	return false;
}


// Takes a tote of the item from the stock's first holding of it with one; whether it held one.
bool TakeTote(World::Stock &stock, std::string_view itemId)
{
	const auto holding = std::ranges::find_if(
	    stock.holdings,
	    [&](const World::Holding &each) { return each.itemId == itemId && each.available > 0; });
	if (holding == stock.holdings.end())
		return false;
	if (--holding->available == 0 && holding->reserved == 0)
		stock.holdings.erase(holding);
	return true;
}


// The region's concession, or null for none yet.
const World::Concession *ConcessionOf(const entt::registry &registry, entt::entity region)
{
	return registry.try_get<const World::Concession>(region);
}


// The venue serving the region, one with a station: one the scenario opens, or a port site built on, or
// the origin of a pair to the generated system the region is in. Null for any other.
const Content::VenueDefinition *Serving(
    const entt::registry &registry, const ExtractionRules &rules, std::string_view venueId,
    std::string_view regionId)
{
	const Content::VenueDefinition *pVenue = Content::FindVenue(rules.content, venueId);
	if (!pVenue)
		return nullptr;
	if (std::ranges::find(pVenue->regions, regionId, &Content::RegionSelection::regionId) ==
	    pVenue->regions.end())
		return PairServes(registry, rules.identities, venueId, regionId) ? pVenue : nullptr;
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


Result Observe(SimWorld &world, World::Identities &identities, const ObserveRunning &observe)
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
	for (const entt::entity region :
	     World::InIssuedOrder<World::Concession>(registry, Kind::Concession, idOf))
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


// A working project's robots (L87) installed from the ship: as many totes of the tuning's robotItem
// aboard as still stand in for none of its workers.
Result Installed(
    SimWorld &world, const ExtractionRules &rules, World::Extraction &extraction, World::Cargo &cargo,
    const World::Ship &ship, const std::string &shipId)
{
	const std::uint64_t most =
	    Jettison::Math::DivideUp(rules.tuning.workers, rules.tuning.workersPerRobot);
	if (extraction.robots >= most)
		return Result::Closed;
	const auto lot = std::ranges::find(cargo.lots, rules.tuning.robotItem, &World::Lot::itemId);
	if (lot == cargo.lots.end())
		return Result::InsufficientStock;
	const std::uint64_t installed = std::min(lot->totes, most - extraction.robots);
	lot->totes -= installed;
	if (lot->totes == 0)
		cargo.lots.erase(lot);
	extraction.robots += installed;
	world.Events().Emit(
	    World::Activity{
	        .what = "extraction-robots",
	        .companyId = ship.companyId,
	        .shipId = shipId,
	        .placeId = ship.dockedAt,
	        .itemId = rules.tuning.robotItem,
	        .totes = installed});
	World::PayHandling(
	    world, rules.identities, rules.content, rules.identities.Require(Kind::Ship, shipId),
	    rules.tuning.robotItem, installed);
	return Result::Succeeded;
}


// Whether the project's region is another company's alone to exploit, the concession claimed from this
// one's (L30): it stands still, at no cost, until the term ends.
bool Barred(
    const entt::registry &registry, const ExtractionRules &rules, const World::Extraction &extraction)
{
	const World::Concession *pConcession =
	    ConcessionOf(registry, rules.identities.Require(Kind::Region, extraction.regionId));
	return pConcession && pConcession->Exclusive() && pConcession->companyId != extraction.companyId;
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
	if (extraction.companyId != record.companyId || extraction.phase == ExtractionPhase::Exhausted)
		return Result::Closed;
	if (Barred(registry, rules, extraction))
		return Result::NotAuthorised;
	if (record.dockedAt.empty())
		return Result::NotDocked;
	if (World::SettingOut(registry, ship))
		return Result::Travelling;
	if (!Serving(registry, rules, record.dockedAt, extraction.regionId))
		return Result::WrongVenue;

	World::Cargo &cargo = registry.get<World::Cargo>(ship);
	if (extraction.phase == ExtractionPhase::Working)
		return Installed(world, rules, extraction, cargo, record, deliver.shipId);
	World::Stock &stock = registry.get<World::Stock>(project);
	if (!Unload(
	        world, rules.identities, rules.content, rules.tuning.inputs, cargo, stock, record,
	        deliver.shipId, "extraction-goods"))
		return Result::InsufficientStock;

	// All in: consumed at once, and worked from this step.
	if (AllIn(stock, rules.tuning.inputs))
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


// Whether the project has its hour's labour (L87): extraction.workers less those its robots stand in
// for, hired from its region's people not yet hired this hour (by region, in hired), their wages paid
// from its company's account, the region's wage tax withheld for its treasury and the rest to its
// households. Short of people, or of the wages, it has none, and pays nothing.
bool Staffed(
    SimWorld &world, const ExtractionRules &rules, const World::Extraction &extraction,
    std::map<std::string, std::uint64_t, std::less<>> &hired)
{
	const Content::ExtractionTuning &tuning = rules.tuning;
	const std::uint64_t needed =
	    tuning.workers - std::min(tuning.workers, extraction.robots * tuning.workersPerRobot);
	if (needed == 0)
		return true;
	entt::registry &registry = world.Registry();
	const World::Region &region =
	    registry.get<const World::Region>(rules.identities.Require(Kind::Region, extraction.regionId));
	std::uint64_t &taken = hired[extraction.regionId];
	if (Jettison::Math::SaturatingCast<std::uint64_t>(region.population) - taken < needed)
		return false;

	// The content set holds the normal wages within the ledger; its minimum wage raises them (D-178).
	const std::int64_t wages = Jettison::Math::MulDiv(
	                               static_cast<std::int64_t>(needed) * tuning.wagePerWorkerHour,
	                               region.minimumWageBps, Core::kWholeBps, Jettison::Math::Round::Up)
	                               .value_or(Core::kMaxCredits);
	const std::int64_t tax =
	    Jettison::Math::MulDiv(wages, region.wageTaxBps, Core::kWholeBps, Jettison::Math::Round::Down)
	        .value_or(0);
	World::Account &paying = registry.get<World::Account>(
	    rules.identities.Require(Kind::CompanyAccount, extraction.companyId));
	World::Account &treasury = registry.get<World::Account>(
	    rules.identities.Require(Kind::PublicAccount, extraction.regionId));
	World::Account &households = registry.get<World::Account>(
	    rules.identities.Require(Kind::HouseholdAccount, extraction.regionId));
	if (paying.balance < wages || treasury.balance > Core::kMaxCredits - tax ||
	    households.balance > Core::kMaxCredits - (wages - tax))
		return false;
	paying.balance -= wages;
	treasury.balance += tax;
	households.balance += wages - tax;
	taken += needed;
	world.Events().Emit(
	    World::Activity{
	        .what = "extraction-wages",
	        .companyId = extraction.companyId,
	        .placeId = extraction.regionId,
	        .credits = -wages});
	return true;
}


// As many of the project's totes on the surface as the venue's shuttles still have room for this round
// and its company can pay for, sent up; the rest wait (L49).
void SendUp(SimWorld &world, const ExtractionRules &rules, World::Extraction &extraction)
{
	entt::registry &registry = world.Registry();
	World::Haulage &haulage =
	    registry.get<World::Haulage>(rules.identities.Require(Kind::Market, extraction.venueId));
	World::Account &account = registry.get<World::Account>(
	    rules.identities.Require(Kind::CompanyAccount, extraction.companyId));
	const int haulBps = World::HaulBps(
	    registry, rules.identities, rules.content, extraction.venueId, extraction.companyId);
	for (World::Lot &lot : extraction.surface)
	{
		const std::uint64_t room =
		    haulage.capacity - std::min(haulage.capacity, haulage.up + haulage.down);
		std::uint64_t sent = std::min(lot.totes, room);
		const auto charged = [&](std::uint64_t totes)
		{ return World::ChargeOf(World::BaseWorth(rules.content, lot.itemId, totes), haulBps); };
		if (const std::int64_t each = charged(1); charged(sent) > account.balance)
			sent = std::min(sent, static_cast<std::uint64_t>(account.balance / each));
		haulage.waiting += lot.totes - sent;
		if (sent == 0)
			continue;
		const std::int64_t charge = charged(sent);
		World::PayHaul(
		    world, rules.identities, rules.content, extraction.venueId, extraction.regionId, account,
		    charge, haulBps);
		haulage.up += sent;
		lot.totes -= sent;
		AddLot(extraction.transit, lot.itemId, sent);
		if (charge > 0)
			world.Events().Emit(
			    World::Activity{
			        .what = "haul",
			        .companyId = extraction.companyId,
			        .placeId = extraction.regionId,
			        .toId = extraction.venueId,
			        .itemId = lot.itemId,
			        .totes = sent,
			        .credits = -charge});
	}
	std::erase_if(extraction.surface, [](const World::Lot &lot) { return lot.totes == 0; });
}


// An hour of the project's work: its haul received, its surface sent, and, with its labour and unless
// it is idle or barred, its reserves taken from.
void Work(
    SimWorld &world, const ExtractionRules &rules, World::Extraction &extraction,
    std::map<std::string, std::uint64_t, std::less<>> &hired)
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
	SendUp(world, rules, extraction);

	World::Deposits &deposits =
	    registry.get<World::Deposits>(rules.identities.Require(Kind::Region, extraction.regionId));
	const bool reserved =
	    std::ranges::any_of(deposits.reserves, [](const World::Lot &lot) { return lot.totes > 0; });
	std::uint64_t room = reserved && !extraction.idle && !Barred(registry, rules, extraction) &&
	                             Staffed(world, rules, extraction, hired)
	                         ? rules.tuning.totesPerHour
	                         : 0;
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
	if (!reserved && extraction.surface.empty() && extraction.transit.empty())
	{
		extraction.phase = ExtractionPhase::Exhausted;
		world.Events().Emit(
		    World::Activity{
		        .what = "extraction-exhausted",
		        .companyId = extraction.companyId,
		        .placeId = extraction.regionId});
	}
}


// Whether the principal's company may settle the region: no one governs it, or it is their homeworld
// and no one lives there, as one founded on a generated world (L42).
bool Settleable(
    const entt::registry &registry, const ExtractionRules &rules, const World::Region &region,
    std::string_view principalId)
{
	return region.governorId.empty() ||
	       (region.population <= 0.0 &&
	        World::DirectorOf(registry, rules.identities, region) == principalId);
}


Result ColonyStarted(
    SimWorld &world, const ExtractionRules &rules, const Actor &actor, const StartColony &start)
{
	entt::registry &registry = world.Registry();
	const entt::entity region = rules.identities.Find(Kind::Region, start.regionId);
	const entt::entity company = rules.identities.Find(Kind::Company, start.companyId);
	if (region == entt::null || company == entt::null)
		return Result::UnknownTarget;
	if (registry.get<const World::Company>(company).principalId != actor.id)
		return Result::NotAuthorised;
	if (start.displayName.empty())
		return Result::MalformedPayload;
	const auto *pDeposits = registry.try_get<const World::Deposits>(region);
	if (!pDeposits || !pDeposits->frontier)
		return Result::Closed;
	if (!Settleable(registry, rules, registry.get<const World::Region>(region), actor.id))
		return Result::Governed;
	for (const auto [entity, colony] : registry.view<const World::Colony>().each())
		if (colony.regionId == start.regionId &&
		    (colony.phase == ColonyPhase::Gathering || colony.phase == ColonyPhase::Founded))
			return Result::AlreadyQueued;
	const Content::ColonyTuning &tuning = rules.content.tuning.colony;
	World::Account &account =
	    registry.get<World::Account>(rules.identities.Require(Kind::CompanyAccount, start.companyId));
	if (account.balance < tuning.deposit)
		return Result::InsufficientFunds;

	account.balance -= tuning.deposit;
	const std::string id = rules.identities.MustIssue(Kind::Colony);
	const entt::entity created = rules.identities.MustCreate(registry, Kind::Colony, id);
	registry.emplace<World::Colony>(
	    created, World::Colony{
	                 .companyId = start.companyId,
	                 .regionId = start.regionId,
	                 .displayName = start.displayName,
	                 .deposit = tuning.deposit,
	                 .deadline = world.Clock().Step() + rules.periods.daySteps * tuning.deadlineDays});
	registry.emplace<World::Stock>(created);
	world.Events().Emit(
	    World::Activity{
	        .what = "colony-start",
	        .companyId = start.companyId,
	        .placeId = start.regionId,
	        .credits = -tuning.deposit});
	return Result::Succeeded;
}


// Credits back to the company's account, as many as it can hold; those it took.
std::int64_t Refund(
    entt::registry &registry, const ExtractionRules &rules, const std::string &companyId,
    std::int64_t credits)
{
	World::Account &account =
	    registry.get<World::Account>(rules.identities.Require(Kind::CompanyAccount, companyId));
	const std::int64_t back = std::min(credits, Core::kMaxCredits - account.balance);
	account.balance += back;
	return back;
}


// Ends the colony's claim unfounded, abandoned or past its deadline (L110): its deposit less
// colony.chargeBps back to its company, the goods delivered to it to the company's stock where they
// were delivered, and the colony kept as lapsed, its region free to claim.
void Release(SimWorld &world, const ExtractionRules &rules, entt::entity entity, std::string_view what)
{
	entt::registry &registry = world.Registry();
	World::Colony &colony = registry.get<World::Colony>(entity);
	const std::int64_t charge = Jettison::Math::MulDiv(
	                                colony.deposit, rules.content.tuning.colony.chargeBps,
	                                Core::kWholeBps, Jettison::Math::Round::HalfUp)
	                                .value();
	const std::int64_t back = Refund(registry, rules, colony.companyId, colony.deposit - charge);
	World::Stock &owned =
	    registry.get<World::Stock>(rules.identities.Require(Kind::Company, colony.companyId));
	for (const World::Holding &holding : registry.get<const World::Stock>(entity).holdings)
		(void)AddTotes(owned, holding.venueId, holding.itemId, holding.available);
	registry.remove<World::Stock>(entity);
	colony.phase = ColonyPhase::Lapsed;
	colony.deposit = 0;
	colony.deadline = 0;
	world.Events().Emit(
	    World::Activity{
	        .what = what, .companyId = colony.companyId, .placeId = colony.regionId, .credits = back});
}


Result ColonyAbandoned(
    SimWorld &world, const ExtractionRules &rules, const Actor &actor, const AbandonColony &abandon)
{
	entt::registry &registry = world.Registry();
	const entt::entity entity = rules.identities.Find(Kind::Colony, abandon.colonyId);
	if (entity == entt::null)
		return Result::UnknownTarget;
	const World::Colony &colony = registry.get<const World::Colony>(entity);
	if (registry.get<const World::Company>(rules.identities.Require(Kind::Company, colony.companyId))
	        .principalId != actor.id)
		return Result::NotAuthorised;
	if (colony.phase != ColonyPhase::Gathering)
		return Result::Closed;
	Release(world, rules, entity, "colony-abandoned");
	return Result::Succeeded;
}


// The colony founded, its goods consumed: its founders arrive and a puppet government the sender
// directs, linked to its company, governs its region, but the sender's homeworld (L42), whose
// government governs on.
void Settle(SimWorld &world, const ExtractionRules &rules, const Actor &actor, entt::entity entity)
{
	entt::registry &registry = world.Registry();
	World::Colony &colony = registry.get<World::Colony>(entity);
	registry.remove<World::Stock>(entity);
	const entt::entity region = rules.identities.Require(Kind::Region, colony.regionId);
	World::Region &governed = registry.get<World::Region>(region);
	if (governed.governorId.empty())
	{
		governed.governorId = rules.identities.MustIssue(Kind::Organisation);
		const entt::entity polity =
		    rules.identities.MustCreate(registry, Kind::Organisation, governed.governorId);
		registry.emplace<World::Organisation>(
		    polity, Content::OrganisationKind::Polity, colony.displayName, actor.id);
		registry.emplace<World::Puppet>(polity, colony.companyId);
		registry.emplace_or_replace<World::Acquired>(region, colony.companyId, world.Clock().Step());
	}
	governed.population += rules.content.tuning.colony.founders;
	colony.people = rules.content.tuning.colony.founders;
	colony.phase = ColonyPhase::Founded;
	colony.unmet =
	    registry.get<const World::Pantry>(rules.identities.Require(Kind::Household, colony.regionId))
	        .unmet;
	const std::int64_t back = Refund(registry, rules, colony.companyId, colony.deposit);
	colony.deposit = 0;
	colony.deadline = 0;

	// The world keeps what a colony that failed there terraformed of it (L110).
	for (const auto [other, failed] : registry.view<const World::Colony>().each())
		if (failed.regionId == colony.regionId && failed.phase == ColonyPhase::Failed)
			colony.terraformedDays = std::max(colony.terraformedDays, failed.terraformedDays);
	world.Events().Emit(
	    World::Activity{
	        .what = "colony-founded",
	        .companyId = colony.companyId,
	        .placeId = colony.regionId,
	        .credits = back});
}


// Moves every good a need names, while no economy holds them (L13), or a stage of terraforming still
// to be done uses (L90), from the ship's cargo into the stock of the people of the colony's generated
// region, at the venue it is docked at, each an activity; whether any moved.
bool Provide(
    SimWorld &world, const ExtractionRules &rules, const World::Colony &colony, entt::entity ship,
    const std::string &shipId)
{
	entt::registry &registry = world.Registry();
	World::Cargo &cargo = registry.get<World::Cargo>(ship);
	World::Stock &stock =
	    registry.get<World::Stock>(rules.identities.Require(Kind::Household, colony.regionId));
	std::vector<Content::ItemTotes> goods;
	const auto take = [&](const std::string &itemId)
	{
		if (const auto lot = std::ranges::find(cargo.lots, itemId, &World::Lot::itemId);
		    lot != cargo.lots.end())
			goods.push_back({itemId, HeldTotes(stock, itemId) + lot->totes});
	};
	if (!InEconomy(rules, colony.regionId))
		for (const Content::NeedDefinition &need : rules.content.tuning.needs)
			for (const Content::ItemSelection &item : need.items)
				take(item.itemId);
	const std::vector<Content::TerraformStage> &stages = rules.content.tuning.colony.terraforming;
	for (std::size_t at = 0; at < stages.size(); ++at)
		if (Content::StageDone(stages, at, colony.terraformedDays) < 1.0)
			for (const Content::ItemTotes &input : stages[at].inputsPerDay)
				take(input.itemId);
	return Unload(
	    world, rules.identities, rules.content, goods, cargo, stock,
	    registry.get<const World::Ship>(ship), shipId, "colony-provisions");
}


Result ColonySupplied(
    SimWorld &world, const ExtractionRules &rules, const Actor &actor, const DeliverColony &deliver)
{
	entt::registry &registry = world.Registry();
	const entt::entity entity = rules.identities.Find(Kind::Colony, deliver.colonyId);
	const entt::entity ship = rules.identities.Find(Kind::Ship, deliver.shipId);
	if (entity == entt::null || ship == entt::null)
		return Result::UnknownTarget;
	if (!World::Owns(registry, rules.identities, actor.id, ship))
		return Result::NotAuthorised;
	const World::Ship &record = registry.get<const World::Ship>(ship);
	const World::Colony &colony = registry.get<const World::Colony>(entity);
	const bool founded = colony.phase == ColonyPhase::Founded;
	if (colony.companyId != record.companyId || colony.phase > ColonyPhase::Founded ||
	    (founded && InEconomy(rules, colony.regionId) &&
	     !OnGeneratedWorld(registry, rules, colony.regionId)))
		return Result::Closed;
	if (!founded &&
	    !Settleable(
	        registry, rules,
	        registry.get<const World::Region>(rules.identities.Require(Kind::Region, colony.regionId)),
	        actor.id))
		return Result::Governed;
	if (record.dockedAt.empty())
		return Result::NotDocked;
	if (World::SettingOut(registry, ship))
		return Result::Travelling;
	if (!Serving(registry, rules, record.dockedAt, colony.regionId))
		return Result::WrongVenue;
	if (founded)
		return Provide(world, rules, colony, ship, deliver.shipId) ? Result::Succeeded
		                                                           : Result::InsufficientStock;

	const std::vector<Content::ItemTotes> &inputs = rules.content.tuning.colony.inputs;
	World::Stock &stock = registry.get<World::Stock>(entity);
	if (!Unload(
	        world, rules.identities, rules.content, inputs, registry.get<World::Cargo>(ship), stock,
	        record, deliver.shipId, "colony-goods"))
		return Result::InsufficientStock;
	if (AllIn(stock, inputs))
		Settle(world, rules, actor, entity);
	return Result::Succeeded;
}


// A day of every need of the people from their households' stock and the totes they have opened, each
// need from its items in turn, whole totes opened as they are used, as an economy's households consume
// (L13), less what their world, as terraformed, gives them itself (L90); what a need goes without is
// added to its unmet total.
void LiveOn(
    World::Stock &stock, World::Pantry &pantry, const ExtractionRules &rules, double population,
    std::uint64_t terraformedDays)
{
	const std::vector<Content::TerraformStage> &stages = rules.content.tuning.colony.terraforming;
	bool met = true;
	for (const Content::NeedDefinition &need : rules.content.tuning.needs)
	{
		double left = need.perThousandPerDay * population / kPerThousand *
		              (1.0 - Content::Relieved(stages, need.needId, terraformedDays));
		for (const Content::ItemSelection &item : need.items)
		{
			// The content set holds every need's items to resolving.
			left = Trade::Eaten(
			    pantry, item.itemId,
			    Content::UnitsPerTote(*Content::FindItem(rules.content, item.itemId)), left,
			    [&] { return TakeTote(stock, item.itemId); });
		}
		if (left <= 0.0)
			continue;
		met = false;
		auto unmet = std::ranges::find(pantry.unmet, need.needId, &World::Unmet::needId);
		if (unmet == pantry.unmet.end())
			unmet = pantry.unmet.insert(
			    std::ranges::lower_bound(pantry.unmet, need.needId, {}, &World::Unmet::needId),
			    {need.needId, 0.0, 0.0});
		unmet->quantity += left;
	}
	if (!met)
		++pantry.shortIntervals;
}


// Whether the day went without more than colony.shortShare of any one need of its people's, since the
// unmet needs the colony had at the last day's end.
bool WentShort(
    const World::Pantry &pantry, const World::Colony &colony, const Content::TuningDefinition &tuning,
    double population)
{
	return std::ranges::any_of(
	    tuning.needs,
	    [&](const Content::NeedDefinition &need)
	    {
		    const auto total = [&](const std::vector<World::Unmet> &unmet)
		    {
			    const auto found = std::ranges::find(unmet, need.needId, &World::Unmet::needId);
			    return found == unmet.end() ? 0.0 : found->quantity;
		    };
		    const double called =
		        need.perThousandPerDay * population / kPerThousand *
		        (1.0 -
		         Content::Relieved(tuning.colony.terraforming, need.needId, colony.terraformedDays));
		    return total(pantry.unmet) - total(colony.unmet) > called * tuning.colony.shortShare;
	    });
}


// A day's work on the stage of terraforming the colony's world is at, from what its company delivered:
// done whole, or not at all for want of any of its goods.
void Terraform(
    SimWorld &world, const ExtractionRules &rules, World::Colony &colony, World::Stock &stock)
{
	const std::vector<Content::TerraformStage> &stages = rules.content.tuning.colony.terraforming;
	for (std::size_t at = 0; at < stages.size(); ++at)
	{
		if (Content::StageDone(stages, at, colony.terraformedDays) >= 1.0)
			continue;
		if (!AllIn(stock, stages[at].inputsPerDay))
			return;
		for (const Content::ItemTotes &input : stages[at].inputsPerDay)
			for (std::uint64_t tote = 0; tote < input.totes; ++tote)
				(void)TakeTote(stock, input.itemId);
		++colony.terraformedDays;
		if (Content::StageDone(stages, at, colony.terraformedDays) >= 1.0)
			world.Events().Emit(
			    World::Activity{
			        .what = "terraformed", .companyId = colony.companyId, .placeId = colony.regionId});
		return;
	}
}


// The colony failed (L110): its people gone, any who lived there before it staying, and its region
// ungoverned, free for any company to claim. Its polity is kept, governing nothing, as licences and
// fines may still name it. Its founder's homeworld (L42) is no puppet's: they govern it still.
void Fail(SimWorld &world, const ExtractionRules &rules, World::Colony &colony, World::Region &region)
{
	colony.phase = ColonyPhase::Failed;
	region.population = std::max(0.0, region.population - colony.people);
	if (world.Registry().all_of<World::Puppet>(
	        rules.identities.Require(Kind::Organisation, region.governorId)))
		region.governorId.clear();
	world.Events().Emit(
	    World::Activity{
	        .what = "colony-failed", .companyId = colony.companyId, .placeId = colony.regionId});
}


// A colony's claim lapses unfounded at its deadline (L110). As each day ends, each founded colony's
// people grow if its households went not short since the last (WentShort), faster on a world
// terraformed, and with a market to buy from, or no port by colony.portGraceDays after it was
// founded, it fails after colony.failDays short days in a row. A generated
// region's (L12) live on what their company delivered while no economy holds them, its port not yet
// built, and its world is terraformed from what it delivers (L90).
void Grow(SimWorld &world, const ExtractionRules &rules)
{
	entt::registry &registry = world.Registry();
	const std::uint64_t now = world.Clock().Step();
	const bool dayEnds = World::EndsPeriod(now, rules.periods.daySteps);
	const auto idOf = [&](entt::entity entity, const World::Colony &)
	{ return registry.get<const World::Identity>(entity).id; };
	for (const entt::entity entity : World::InIssuedOrder<World::Colony>(registry, Kind::Colony, idOf))
	{
		World::Colony &colony = registry.get<World::Colony>(entity);
		if (colony.phase == ColonyPhase::Gathering && now >= colony.deadline)
		{
			Release(world, rules, entity, "colony-lapsed");
			continue;
		}
		if (!dayEnds || colony.phase != ColonyPhase::Founded)
			continue;
		const entt::entity household = rules.identities.Require(Kind::Household, colony.regionId);
		World::Pantry &pantry = registry.get<World::Pantry>(household);
		World::Region &region =
		    registry.get<World::Region>(rules.identities.Require(Kind::Region, colony.regionId));
		if (!InEconomy(rules, colony.regionId))
			LiveOn(
			    registry.get<World::Stock>(household), pantry, rules, region.population,
			    colony.terraformedDays);
		const Content::ColonyTuning &tuning = rules.content.tuning.colony;
		double faster = 1.0;
		for (std::size_t at = 0; at < tuning.terraforming.size(); ++at)
			faster += tuning.terraforming[at].growth *
			          Content::StageDone(tuning.terraforming, at, colony.terraformedDays);
		const bool shortDay = WentShort(pantry, colony, rules.content.tuning, region.population);
		if (!shortDay)
		{
			region.population *= 1.0 + tuning.growthPerDay * faster;
			colony.people *= 1.0 + tuning.growthPerDay * faster;
		}
		colony.unmet = pantry.unmet;

		// Counted with a market to buy from: on a generated world, once its port is built, or once
		// colony.portGraceDays have passed with none, so a world is not held by never building it.
		const bool inEconomy = InEconomy(rules, colony.regionId);
		const bool counts = inEconomy || colony.portlessDays >= tuning.portGraceDays;
		if (!inEconomy)
			++colony.portlessDays;
		colony.shortDays = shortDay && counts ? colony.shortDays + 1 : 0;
		if (colony.shortDays >= tuning.failDays)
		{
			Fail(world, rules, colony, region);
			continue;
		}
		if (OnGeneratedWorld(registry, rules, colony.regionId))
			Terraform(world, rules, colony, registry.get<World::Stock>(household));
	}
}


// The day's last step, while any colony is founded, or a gathering colony's deadline, whichever is
// sooner; never with neither.
std::uint64_t GrowNext(const SimWorld &world, const ExtractionRules &rules)
{
	std::uint64_t next = std::numeric_limits<std::uint64_t>::max();
	for (const auto [entity, colony] : world.Registry().view<const World::Colony>().each())
		if (colony.phase == ColonyPhase::Founded)
			next = std::min(next, World::LastStepOf(world.Clock().Step(), rules.periods.daySteps));
		else if (colony.phase == ColonyPhase::Gathering)
			next = std::min(next, colony.deadline);
	return next;
}


// Whether the region's concession is one its debts may take (L30, D-204): exclusive still, and its
// holder's own player the one who directs the region's governor, so that a debtor loses its own and no
// one else does.
bool Forfeitable(
    const entt::registry &registry, const ExtractionRules &rules, entt::entity region,
    const World::Concession &concession)
{
	return concession.Exclusive() &&
	       World::DirectorOf(registry, rules.identities, registry.get<const World::Region>(region)) ==
	           registry
	               .get<const World::Company>(
	                   rules.identities.Require(Kind::Company, concession.companyId))
	               .principalId;
}


// Hands each concession its region's debts may take to the creditor with first claim, for the rest of
// its term, in the order they were granted.
void Claim(SimWorld &world, const ExtractionRules &rules)
{
	entt::registry &registry = world.Registry();
	const auto idOf = [](entt::entity, const World::Concession &concession) { return concession.id; };
	for (const entt::entity region :
	     World::InIssuedOrder<World::Concession>(registry, Kind::Concession, idOf))
	{
		World::Concession &concession = registry.get<World::Concession>(region);
		if (!Forfeitable(registry, rules, region, concession))
			continue;
		const World::CreditLine *pClaim = World::Claimant(
		    registry, rules.identities, region, rules.content.tuning.credit.claimPerPerson);
		if (!pClaim)
			continue;
		const std::string lost = std::exchange(concession.companyId, pClaim->companyId);
		++concession.revision;
		for (const auto &[what, companyId] :
		     {std::pair{"concession-lost", lost},
		      std::pair{"concession-claimed", concession.companyId}})
			world.Events().Emit(
			    World::Activity{.what = what, .companyId = companyId, .placeId = concession.regionId});
	}
}


void Advance(SimWorld &world, const ExtractionRules &rules)
{
	const std::uint64_t now = world.Clock().Step();
	if (!World::EndsPeriod(now, rules.periods.hourSteps))
		return;
	entt::registry &registry = world.Registry();
	const bool dayEnds = World::EndsPeriod(now, rules.periods.daySteps);
	if (dayEnds)
		Claim(world, rules);
	const auto idOf = [&](entt::entity entity, const World::Extraction &)
	{ return registry.get<const World::Identity>(entity).id; };
	std::map<std::string, std::uint64_t, std::less<>> hired;
	for (const entt::entity project :
	     World::InIssuedOrder<World::Extraction>(registry, Kind::Extraction, idOf))
	{
		World::Extraction &extraction = registry.get<World::Extraction>(project);
		if (extraction.phase != ExtractionPhase::Working)
			continue;
		Work(world, rules, extraction, hired);
		if (!dayEnds || extraction.phase != ExtractionPhase::Working)
			continue;

		// Barred, it is idle once its haul is in, and owes no upkeep.
		if (Barred(registry, rules, extraction))
		{
			extraction.idle = extraction.surface.empty() && extraction.transit.empty();
			continue;
		}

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


// The last step of the hour, while any project works, or of the day, while a concession is one its
// region's debts may take; never with neither.
std::uint64_t AdvanceNext(const SimWorld &world, const ExtractionRules &rules)
{
	const entt::registry &registry = world.Registry();
	for (const auto [entity, extraction] : registry.view<const World::Extraction>().each())
		if (extraction.phase == ExtractionPhase::Working)
			return World::LastStepOf(world.Clock().Step(), rules.periods.hourSteps);
	for (const auto [region, concession, borrowing] :
	     registry.view<const World::Concession, const World::Borrowing>().each())
		if (Forfeitable(registry, rules, region, concession))
			return World::LastStepOf(world.Clock().Step(), rules.periods.daySteps);
	return std::numeric_limits<std::uint64_t>::max();
}
} // namespace


bool PairServes(
    const entt::registry &registry, const World::Identities &identities, std::string_view venueId,
    std::string_view regionId)
{
	const std::string &planetId =
	    registry.get<const World::Region>(identities.Require(Kind::Region, std::string{regionId}))
	        .planetId;
	for (const auto [entity, expedition] : registry.view<const World::Expedition>().each())
	{
		const Space::GeneratedSystem *pGenerated =
		    Space::GeneratedOf(registry, Jettison::Sim::FrameId(expedition.targetSystemId));
		if (expedition.phase == World::ExpeditionPhase::Open && expedition.venueId == venueId &&
		    pGenerated && pGenerated->system.Find(planetId) >= 0)
			return true;
	}
	return false;
}


std::uint64_t RunningOf(const entt::registry &registry, const World::Identities &identities)
{
	const entt::entity clock = identities.Find(Kind::Clock, std::string{World::kRunningClockId});
	return clock == entt::null ? 0 : registry.get<const World::RunningClock>(clock).milliseconds;
}


bool Unload(
    SimWorld &world, const World::Identities &identities, const Content::ContentSet &content,
    const std::vector<Content::ItemTotes> &goods, World::Cargo &cargo, World::Stock &stock,
    const World::Ship &ship, const std::string &shipId, std::string_view what)
{
	const entt::entity carrier = identities.Require(Kind::Ship, shipId);
	bool delivered = false;
	for (const Content::ItemTotes &good : goods)
	{
		const auto lot = std::ranges::find(cargo.lots, good.itemId, &World::Lot::itemId);
		const std::uint64_t held = HeldTotes(stock, good.itemId);
		if (lot == cargo.lots.end() || held >= good.totes)
			continue;
		const std::uint64_t accepted =
		    AddTotes(stock, ship.dockedAt, good.itemId, std::min(lot->totes, good.totes - held));
		lot->totes -= accepted;
		if (lot->totes == 0)
			cargo.lots.erase(lot);
		delivered = true;
		world.Events().Emit(
		    World::Activity{
		        .what = what,
		        .companyId = ship.companyId,
		        .shipId = shipId,
		        .placeId = ship.dockedAt,
		        .itemId = good.itemId,
		        .totes = accepted});
		if (accepted > 0)
			World::PayHandling(world, identities, content, carrier, good.itemId, accepted);
	}
	return delivered;
}


bool AllIn(const World::Stock &stock, const std::vector<Content::ItemTotes> &goods)
{
	return std::ranges::all_of(
	    goods,
	    [&](const Content::ItemTotes &good) { return HeldTotes(stock, good.itemId) >= good.totes; });
}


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
	scope.reserve(pDeposits->reserves.size());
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
    const Content::ContentSet &content, Observed observed)
{
	auto rules = std::make_shared<ExtractionRules>(identities, content, content.tuning.extraction);
	rules->periods = World::PeriodsOf(world.FixedStep(), content.tuning.economy.intervalSeconds);
	requests.Register<ObserveRunning>(
	    std::string{kObserveRunning}, kVersion, Command::ActorKind::Administrator,
	    [&identities,
	     observed = std::move(observed)](SimWorld &target, const Actor &, const ObserveRunning &observe)
	    {
		    const Result result = Observe(target, identities, observe);
		    if (result == Result::Succeeded)
			    observed(target);
		    return result;
	    });
	requests.Register<StartExtraction>(
	    std::string{kStartExtraction}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const StartExtraction &start)
	    { return Started(target, *rules, actor, start); });
	requests.Register<DeliverExtraction>(
	    std::string{kDeliverExtraction}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const DeliverExtraction &deliver)
	    { return Delivered(target, *rules, actor, deliver); });
	requests.Register<StartColony>(
	    std::string{kStartColony}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const StartColony &start)
	    { return ColonyStarted(target, *rules, actor, start); });
	requests.Register<DeliverColony>(
	    std::string{kDeliverColony}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const DeliverColony &deliver)
	    { return ColonySupplied(target, *rules, actor, deliver); });
	requests.Register<AbandonColony>(
	    std::string{kAbandonColony}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const AbandonColony &abandon)
	    { return ColonyAbandoned(target, *rules, actor, abandon); });

	using Jettison::Ecs::Access;
	world.RegisterSystem(
	    {.name = std::string{kExtractionSystem},
	     .phase = Jettison::Ecs::TickPhase::Simulation,
	     .access =
	         Access::Of<
	             World::Extraction, World::Identity, World::Deposits, World::Stock, World::Account,
	             World::Region, World::Company, World::Organisation, World::Concession,
	             World::Borrowing, World::Broker, World::Fees, World::Haulage>()
	             .Writing<
	                 World::Extraction, World::Deposits, World::Stock, World::Account,
	                 World::Concession, World::Haulage, Jettison::Sim::EventQueue>(),
	     .after = {std::string{kPortSystem}},
	     .run = [rules, &world](entt::registry &, double) { Advance(world, *rules); },
	     .before = {std::string{kBerthSystem}}},
	    {.next = [rules](const SimWorld &target) { return AdvanceNext(target, *rules); }});
	world.RegisterSystem(
	    {.name = std::string{kColonySystem},
	     .phase = Jettison::Ecs::TickPhase::Simulation,
	     .access = Access::Of<
	                   World::Colony, World::Identity, World::Pantry, World::Region, World::Stock,
	                   World::Account, Space::GeneratedSystem>()
	                   .Writing<
	                       World::Colony, World::Pantry, World::Region, World::Stock, World::Account,
	                       Jettison::Sim::EventQueue>(),
	     .after = {std::string{kExtractionSystem}},
	     .run = [rules, &world](entt::registry &, double) { Grow(world, *rules); },
	     .before = {std::string{kBerthSystem}}},
	    {.next = [rules](const SimWorld &target) { return GrowNext(target, *rules); }});
}
} // namespace Manifest::Company
