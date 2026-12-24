#include "Ports.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include <jettison/core/Assert.h>
#include <jettison/dock/Docks.h>
#include <jettison/ecs/Scheduler.h>
#include <jettison/math/Integer.h>
#include <jettison/physics/Components.h>
#include <jettison/sim/Order.h>
#include <jettison/sim/SimWorld.h>
#include <jettison/sim/Snapshot.h>

#include <manifest/company/Company.h>
#include <manifest/space/StarSystem.h>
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
using World::Kind;
using World::PortPhase;


struct PortRules
{
	World::Identities &identities;
	Travel::Fleet &fleet;
	const Content::ContentSet &content;
	const Content::PortTuning &tuning;
	const Command::Requests &requests;
	std::uint64_t deadlineSteps{0};
	std::uint64_t workSteps{0};

	// The tuning's project that builds a region's public port, if it has one, and its operation's
	// windows (L85).
	std::string portProjectId{};
	std::uint64_t daySteps{0};
	std::uint64_t bidSteps{0};
	std::uint64_t termSteps{0};
};


// The port site of the ID, or null for a venue that is none.
const Content::VenueDefinition *SiteOf(const PortRules &rules, std::string_view venueId)
{
	const Content::VenueDefinition *pVenue = Content::FindVenue(rules.content, venueId);
	return pVenue && !pVenue->site.empty() ? pVenue : nullptr;
}


// Whether the site is in a system the world generated (L12), where a port is a colony's (L90).
bool OnGenerated(const entt::registry &registry, const Content::VenueDefinition &site)
{
	return Space::GeneratedOf(registry, Jettison::Sim::FrameId(site.systemId)) != nullptr;
}


// What a port on the generated site puts up for its region's treasury, by its kind of world (L33).
std::int64_t TreasuryOf(
    const entt::registry &registry, const PortRules &rules, const Content::VenueDefinition &site)
{
	const Content::ColonyWorld *pWorld = Content::FindWorld(
	    rules.content.tuning.colony,
	    registry.get<const World::Deposits>(rules.identities.Require(Kind::Region, site.site)).kind);
	return pWorld == nullptr ? 0 : pWorld->treasury;
}


// The working capital a port on the site holds beside its cost, for its colony's market and treasury
// (L90, D-184).
std::int64_t CapitalOf(
    const entt::registry &registry, const PortRules &rules, const Content::VenueDefinition &site)
{
	return OnGenerated(registry, site)
	           ? rules.content.tuning.colony.capital.Total() + TreasuryOf(registry, rules, site)
	           : 0;
}


// Whether the company's colony stands on the region.
bool Colonised(
    const entt::registry &registry, const std::string &regionId, const std::string &companyId)
{
	for (const auto [entity, colony] : registry.view<const World::Colony>().each())
		if (colony.regionId == regionId && colony.companyId == companyId &&
		    colony.phase == World::ColonyPhase::Founded)
			return true;
	return false;
}


// Closes the site's construction unbuilt, abandoned or past its deadline: the credits held less the
// share of its work done back to its company, its working capital whole, the goods it was delivered to
// the company's stock where they were delivered, and the site open again.
void Close(
    SimWorld &world, const PortRules &rules, const Content::VenueDefinition &site, entt::entity market,
    std::string_view what)
{
	using Jettison::Math::MulDiv;
	entt::registry &registry = world.Registry();
	const World::Construction construction = registry.get<const World::Construction>(market);
	JETTISON_VERIFY(construction.phase != PortPhase::Built);
	std::int64_t back = construction.reserved;
	if (construction.phase == PortPhase::Working)
	{
		const auto done = static_cast<std::int64_t>(
		    std::min(world.Clock().Step() - construction.begun, rules.workSteps));
		back -= MulDiv(
		            construction.reserved - CapitalOf(registry, rules, site), done,
		            static_cast<std::int64_t>(rules.workSteps), Jettison::Math::Round::Down)
		            .value();
	}
	World::Account &account = registry.get<World::Account>(
	    rules.identities.Require(Kind::CompanyAccount, construction.companyId));
	back = std::min(back, Core::kMaxCredits - account.balance);
	account.balance += back;
	if (const auto *pDelivered = registry.try_get<const World::Stock>(market))
	{
		World::Stock &owned =
		    registry.get<World::Stock>(rules.identities.Require(Kind::Company, construction.companyId));
		for (const World::Holding &holding : pDelivered->holdings)
			(void)AddTotes(owned, holding.venueId, holding.itemId, holding.available);
	}
	registry.remove<World::Construction, World::Stock>(market);
	world.Events().Emit(
	    World::Activity{
	        .what = what,
	        .companyId = construction.companyId,
	        .placeId = registry.get<const World::Identity>(market).id,
	        .credits = back});
}


// The Corporation the principal directs, or null for none.
entt::entity CorporationOf(const entt::registry &registry, const std::string &principalId)
{
	for (const auto [entity, organisation] : registry.view<const World::Organisation>().each())
		if (organisation.kind == Content::OrganisationKind::Corporation &&
		    organisation.principalId == principalId)
			return entity;
	return entt::null;
}


// The Corporation the company's principal directs, made where they direct none, named for the company,
// its ID issued: its ID.
std::string CorporationFor(
    entt::registry &registry, const PortRules &rules, const std::string &companyId)
{
	const World::Company owner =
	    registry.get<const World::Company>(rules.identities.Require(Kind::Company, companyId));
	if (const entt::entity runBy = CorporationOf(registry, owner.principalId); runBy != entt::null)
		return registry.get<const World::Identity>(runBy).id;
	std::string made = rules.identities.MustIssue(Kind::Organisation);
	registry.emplace<World::Organisation>(
	    rules.identities.MustCreate(registry, Kind::Organisation, made),
	    Content::OrganisationKind::Corporation, owner.displayName, owner.principalId);
	return made;
}


// The port run by the organisation from now, on booking terms that deny no one and add no premium: a
// change from those before (L04), so a quote of them is stale.
void Hand(
    entt::registry &registry, const PortRules &rules, const Content::VenueDefinition &site,
    entt::entity market, const std::string &operatorId)
{
	registry.get<World::Broker>(rules.identities.Require(Kind::Broker, site.venueId)).operatorId =
	    operatorId;
	const World::Terms was = World::TermsOf(
	    registry, rules.identities, site.venueId, rules.content.tuning.bookings.priorityBps);
	registry.emplace_or_replace<World::Terms>(market, was.revision + 1, 0, std::vector<std::string>{});
}


// Pays into the account what was the world's already, so only a broken invariant overflows it.
void Credit(World::Account &account, std::int64_t credits)
{
	JETTISON_VERIFY(credits <= Core::kMaxCredits - account.balance);
	account.balance += credits;
}


// The colony's working capital paid in as its port is built (D-184): to its region's employer, its
// households, shared among the classes as a region's opening funds are, the market's broker, and its
// treasury.
void Invest(entt::registry &registry, const PortRules &rules, const Content::VenueDefinition &site)
{
	const Content::CapitalTuning &capital = rules.content.tuning.colony.capital;
	const auto pay = [&](Kind kind, const std::string &id, std::int64_t credits)
	{ Credit(registry.get<World::Account>(rules.identities.Require(kind, id)), credits); };
	pay(Kind::EmployerAccount, site.site, capital.employer);
	pay(Kind::HouseholdAccount, site.site, capital.households);
	pay(Kind::BrokerAccount, site.venueId, capital.broker);
	pay(Kind::PublicAccount, site.site, TreasuryOf(registry, rules, site));
	std::vector<World::ClassHome> &classes =
	    registry.get<World::Pantry>(rules.identities.Require(Kind::Household, site.site)).classes;
	const std::vector<Content::PopulationClass> &people = rules.content.tuning.classes;
	JETTISON_VERIFY(classes.size() == people.size());
	for (std::size_t at = 0; at < classes.size(); ++at)
		classes[at].funds += people[at].wealth * static_cast<double>(capital.households);
}


// The port built: the credits held spent, a colony's working capital paid in, its operator its
// company's organisation, its terms open to all at no premium, and its station made unless it is there.
// A colony's port's market opens as the content grows after it (Advance).
void Build(
    SimWorld &world, const PortRules &rules, const Content::VenueDefinition &site, entt::entity market)
{
	entt::registry &registry = world.Registry();
	World::Construction &construction = registry.get<World::Construction>(market);
	construction.phase = PortPhase::Built;
	construction.reserved = 0;
	const std::string companyId = construction.companyId;
	const std::uint64_t started = construction.started;
	if (OnGenerated(registry, site))
		Invest(registry, rules, site);

	Hand(registry, rules, site, market, construction.operatorId);
	if (rules.fleet.StationOf(registry, site.venueId) == entt::null)
		(void)Travel::OpenStation(world, rules.fleet, site);
	world.Events().Emit(
	    World::Activity{.what = "port-built", .companyId = companyId, .placeId = site.venueId});

	// A creditor with first claim takes the grant, but not one who began to lend as the port was built.
	const World::CreditLine *pClaim = World::Claimant(
	    registry, rules.identities, rules.identities.Require(Kind::Region, site.site),
	    rules.content.tuning.credit.claimPerPerson);
	GrantConcession(
	    world, rules.identities, site.site,
	    pClaim && pClaim->since < started ? pClaim->companyId : companyId);
}


// The region's public port project, or null where it has none or the tuning builds no port (L85).
const World::Project *PortProject(
    const entt::registry &registry, const PortRules &rules, const std::string &regionId)
{
	if (rules.portProjectId.empty())
		return nullptr;
	const entt::entity project =
	    rules.identities.Find(Kind::Project, World::ProjectId(regionId, rules.portProjectId));
	return project == entt::null ? nullptr : &registry.get<const World::Project>(project);
}


// Whether the region's public port project is done and its port not yet built.
bool Unbuilt(
    const entt::registry &registry, const PortRules &rules, const Content::VenueDefinition &site)
{
	const World::Project *pPublic = PortProject(registry, rules, site.site);
	return pPublic && pPublic->phase == World::ProjectPhase::Done &&
	       !registry.all_of<World::Operation>(rules.identities.Require(Kind::Market, site.venueId));
}


// The region's public port built by its project (L85): its station made unless it is there, run by the
// region's government on open terms until its operation is tendered.
void BuildPublic(
    SimWorld &world, const PortRules &rules, const Content::VenueDefinition &site, entt::entity market)
{
	entt::registry &registry = world.Registry();
	Hand(
	    registry, rules, site, market,
	    registry.get<const World::Region>(rules.identities.Require(Kind::Region, site.site))
	        .governorId);
	registry.emplace<World::Operation>(market);
	if (rules.fleet.StationOf(registry, site.venueId) == entt::null)
		(void)Travel::OpenStation(world, rules.fleet, site);
	world.Events().Emit(
	    World::Activity{.what = "port-built", .companyId = {}, .placeId = site.venueId});
}


// The operator's contract ended, at its term or in default (L85): its security back to it, less in
// default the share of the term left, rounded down, forfeit to the region (D-042); and the port run by
// the region's government again until it is tendered.
void End(
    SimWorld &world, const PortRules &rules, const Content::VenueDefinition &site, entt::entity market,
    bool defaulted)
{
	using Jettison::Math::MulDiv;
	entt::registry &registry = world.Registry();
	const World::Operation ended = std::exchange(registry.get<World::Operation>(market), {});
	const std::uint64_t now = world.Clock().Step();
	const std::int64_t forfeit =
	    defaulted
	        ? MulDiv(
	              ended.security,
	              static_cast<std::int64_t>(ended.termEnd - std::min(now, ended.termEnd)),
	              static_cast<std::int64_t>(ended.termEnd - ended.awarded), Jettison::Math::Round::Down)
	              .value()
	        : 0;
	Credit(
	    registry.get<World::Account>(rules.identities.Require(Kind::PublicAccount, site.site)),
	    forfeit);
	Credit(
	    registry.get<World::Account>(rules.identities.Require(Kind::CompanyAccount, ended.companyId)),
	    ended.security - forfeit);
	Hand(
	    registry, rules, site, market,
	    registry.get<const World::Region>(rules.identities.Require(Kind::Region, site.site))
	        .governorId);
	world.Events().Emit(
	    World::Activity{
	        .what = defaulted ? "operation-defaulted" : "operation-ended",
	        .companyId = ended.companyId,
	        .placeId = site.venueId,
	        .credits = ended.security - forfeit});
}


// The operation's tender closed (L85): to the highest share, then the earliest accepted, then the
// company's ID, whose company can fund the security, moved from its account into the operation, its
// Corporation running the port for the term; with none it is tendered again. Its bids are dropped.
void Award(
    SimWorld &world, const PortRules &rules, const Content::VenueDefinition &site, entt::entity market)
{
	entt::registry &registry = world.Registry();
	const std::uint64_t now = world.Clock().Step();
	World::Operation &operation = registry.get<World::Operation>(market);
	std::vector<World::OperatingBid> bids = std::exchange(operation.bids, {});
	std::ranges::sort(
	    bids, {}, [](const World::OperatingBid &bid)
	    { return std::tuple{-bid.shareBps, bid.step, bid.order, bid.companyId}; });
	const std::int64_t security = rules.tuning.operation.security;
	const auto won = std::ranges::find_if(
	    bids,
	    [&](const World::OperatingBid &bid)
	    {
		    return registry
		               .get<const World::Account>(
		                   rules.identities.Require(Kind::CompanyAccount, bid.companyId))
		               .balance >= security;
	    });
	if (won == bids.end())
	{
		operation.bidClose = now + rules.bidSteps;
		return;
	}
	registry.get<World::Account>(rules.identities.Require(Kind::CompanyAccount, won->companyId))
	    .balance -= security;
	operation = {
	    .bidClose = 0,
	    .bids = {},
	    .companyId = won->companyId,
	    .shareBps = won->shareBps,
	    .security = security,
	    .awarded = now,
	    .termEnd = now + rules.termSteps,
	    .due = 0};
	Hand(registry, rules, site, market, won->operatorId);
	world.Events().Emit(
	    World::Activity{
	        .what = "operation-awarded",
	        .companyId = won->companyId,
	        .placeId = site.venueId,
	        .credits = -security});
}


// What the port's till may have to give back this hour: the docking fees of booked ships whose first
// hour there is not charged yet, which a breach found then refunds whole (D-158).
std::int64_t Refundable(const entt::registry &registry, std::string_view venueId)
{
	std::int64_t credits = 0;
	for (const auto [ship, booking] : registry.view<const World::Booking>().each())
		if (booking.venueId == venueId && booking.state == World::BookingState::Visit &&
		    booking.lifeSupport && booking.served == 0)
			credits = Jettison::Math::SaturatingAdd(credits, booking.taken);
	return credits;
}


// What the venue's account took, emptied into whoever collects it, all but what it may have to give
// back.
std::int64_t Takings(entt::registry &registry, const PortRules &rules, const std::string &venueId)
{
	World::Account &till =
	    registry.get<World::Account>(rules.identities.Require(Kind::VenueAccount, venueId));
	const std::int64_t takings = till.balance - std::min(till.balance, Refundable(registry, venueId));
	till.balance -= takings;
	return takings;
}


// A company's port's day ended: its takings are its company's (L115), whoever governs its region.
void Collect(
    SimWorld &world, const PortRules &rules, const std::string &venueId, const std::string &companyId)
{
	entt::registry &registry = world.Registry();
	const std::int64_t takings = Takings(registry, rules, venueId);
	if (takings == 0)
		return;
	Credit(
	    registry.get<World::Account>(rules.identities.Require(Kind::CompanyAccount, companyId)),
	    takings);
	world.Events().Emit(
	    World::Activity{
	        .what = "port-takings", .companyId = companyId, .placeId = venueId, .credits = takings});
}


// A public port's day ended (L85): its operator pays the region the share it owes of the day before, or
// is in default; a term that ends now ends; the day's takings in its venue's account go to its
// operator, which owes the region its share of them, or to the region; and its operation's tender
// opens, or closes.
void Operate(
    SimWorld &world, const PortRules &rules, const Content::VenueDefinition &site, entt::entity market)
{
	entt::registry &registry = world.Registry();
	const std::uint64_t now = world.Clock().Step();
	World::Account &treasury =
	    registry.get<World::Account>(rules.identities.Require(Kind::PublicAccount, site.site));
	World::Operation &operation = registry.get<World::Operation>(market);
	const auto operatorAccount = [&]() -> World::Account &
	{
		return registry.get<World::Account>(
		    rules.identities.Require(Kind::CompanyAccount, operation.companyId));
	};
	if (!operation.companyId.empty())
	{
		World::Account &account = operatorAccount();
		if (account.balance < operation.due)
			End(world, rules, site, market, true);
		else if (operation.due > 0)
		{
			account.balance -= operation.due;
			Credit(treasury, operation.due);
			world.Events().Emit(
			    World::Activity{
			        .what = "operation-share",
			        .companyId = operation.companyId,
			        .placeId = site.venueId,
			        .credits = -operation.due});
			operation.due = 0;
		}
	}
	if (!operation.companyId.empty() && now >= operation.termEnd)
		End(world, rules, site, market, false);

	const std::int64_t takings = Takings(registry, rules, site.venueId);
	if (!operation.companyId.empty())
	{
		Credit(operatorAccount(), takings);
		operation.due = Jettison::Math::MulDiv(
		                    takings, std::int64_t{operation.shareBps}, Core::kWholeBps,
		                    Jettison::Math::Round::HalfUp)
		                    .value();
		if (takings > 0)
			world.Events().Emit(
			    World::Activity{
			        .what = "operation-takings",
			        .companyId = operation.companyId,
			        .placeId = site.venueId,
			        .credits = takings});
		return;
	}
	Credit(treasury, takings);
	if (operation.bidClose == 0)
		operation.bidClose = now + rules.bidSteps;
	else if (now >= operation.bidClose)
		Award(world, rules, site, market);
}


void Advance(SimWorld &world, const PortRules &rules)
{
	entt::registry &registry = world.Registry();
	const std::uint64_t now = world.Clock().Step();
	const bool dayEnds = World::EndsPeriod(now, rules.daySteps);
	bool opened = false;
	for (const Content::VenueDefinition &site : Content::SelectedScenario(rules.content).venues)
	{
		if (site.site.empty())
			continue;
		const entt::entity market = rules.identities.Require(Kind::Market, site.venueId);
		if (registry.all_of<World::Operation>(market))
		{
			if (dayEnds)
				Operate(world, rules, site, market);
			continue;
		}
		auto *pConstruction = registry.try_get<World::Construction>(market);
		if (!pConstruction)
		{
			if (Unbuilt(registry, rules, site))
				BuildPublic(world, rules, site, market);
			continue;
		}
		if (pConstruction->phase == PortPhase::Built)
		{
			if (dayEnds)
				Collect(world, rules, site.venueId, pConstruction->companyId);
			continue;
		}
		if (now >= pConstruction->deadline)
		{
			Close(world, rules, site, market, "port-expired");
			continue;
		}
		if (pConstruction->phase == PortPhase::Gathering &&
		    AllIn(registry.get<const World::Stock>(market), rules.tuning.inputs))
		{
			registry.remove<World::Stock>(market);
			pConstruction->phase = PortPhase::Working;
			pConstruction->begun = now;
		}
		if (pConstruction->phase == PortPhase::Working && now - pConstruction->begun >= rules.workSteps)
		{
			opened = opened || OnGenerated(registry, site);
			Build(world, rules, site, market);
		}
	}

	// A colony's port built opens its market (L90): the content grows once nothing holds its lists.
	if (opened)
		rules.identities.Grow(registry);
}


// The first step the ports' system has to run in: a construction's deadline, the step its work is done
// or, once built, the day's last, whichever is soonest; never with none. Goods are delivered only by
// command, in whose step it runs.
std::uint64_t AdvanceNext(const SimWorld &world, const PortRules &rules)
{
	const entt::registry &registry = world.Registry();
	const std::uint64_t now = world.Clock().Step();
	std::uint64_t next = std::numeric_limits<std::uint64_t>::max();
	for (const Content::VenueDefinition &site : Content::SelectedScenario(rules.content).venues)
	{
		if (site.site.empty())
			continue;
		if (registry.all_of<World::Operation>(rules.identities.Require(Kind::Market, site.venueId)))
			next = std::min(next, World::LastStepOf(now, rules.daySteps));
		else if (Unbuilt(registry, rules, site))
			return now;
	}
	for (const auto [market, construction] : world.Registry().view<const World::Construction>().each())
	{
		if (construction.phase == PortPhase::Built)
		{
			next = std::min(next, World::LastStepOf(now, rules.daySteps));
			continue;
		}
		next = std::min(next, construction.deadline);
		if (construction.phase == PortPhase::Working)
			next = std::min(next, construction.begun + rules.workSteps);
	}
	return next;
}


Result Started(SimWorld &world, const PortRules &rules, const Actor &actor, const StartPort &start)
{
	using Jettison::Math::MulDiv;
	entt::registry &registry = world.Registry();
	const Content::VenueDefinition *pSite = SiteOf(rules, start.venueId);
	const entt::entity company = rules.identities.Find(Kind::Company, start.companyId);
	if (!pSite || company == entt::null)
		return Result::UnknownTarget;
	if (registry.get<const World::Company>(company).principalId != actor.id)
		return Result::NotAuthorised;

	// None governs it, the AI does or the sender does (D-016): another player's region is protected.
	const std::optional<std::string_view> director = World::DirectorOf(
	    registry, rules.identities,
	    registry.get<const World::Region>(rules.identities.Require(Kind::Region, pSite->site)));
	if (director && !director->empty() && *director != actor.id)
		return Result::NotAuthorised;
	if (OnGenerated(registry, *pSite) && !Colonised(registry, pSite->site, start.companyId))
		return Result::Closed;
	const entt::entity market = rules.identities.Require(Kind::Market, start.venueId);

	// Its region's public port, queued or built, holds it too (L85).
	const World::Project *pPublic = PortProject(registry, rules, pSite->site);
	if (registry.all_of<World::Construction>(market) ||
	    (pPublic && pPublic->phase != World::ProjectPhase::Cancelled))
		return Result::SiteTaken;
	World::Account &account =
	    registry.get<World::Account>(rules.identities.Require(Kind::CompanyAccount, start.companyId));
	const std::int64_t cost = rules.tuning.cost;
	const std::int64_t capital = CapitalOf(registry, rules, *pSite);
	if (account.balance < cost + capital)
		return Result::InsufficientFunds;

	const std::int64_t charge =
	    MulDiv(cost, rules.tuning.mobilisationBps, Core::kWholeBps, Jettison::Math::Round::HalfUp)
	        .value();
	const std::uint64_t now = world.Clock().Step();
	account.balance -= cost + capital;
	registry.emplace<World::Construction>(
	    market, start.companyId, CorporationFor(registry, rules, start.companyId), PortPhase::Gathering,
	    now, now + rules.deadlineSteps, 0, cost - charge + capital);
	registry.emplace<World::Stock>(market);
	world.Events().Emit(
	    World::Activity{
	        .what = "port-start",
	        .companyId = start.companyId,
	        .placeId = start.venueId,
	        .credits = -(cost + capital)});
	return Result::Succeeded;
}


Result Delivered(
    SimWorld &world, const PortRules &rules, const Actor &actor, const DeliverPort &deliver)
{
	entt::registry &registry = world.Registry();
	const Content::VenueDefinition *pSite = SiteOf(rules, deliver.venueId);
	const entt::entity ship = rules.identities.Find(Kind::Ship, deliver.shipId);
	if (!pSite || ship == entt::null)
		return Result::UnknownTarget;
	if (!World::Owns(registry, rules.identities, actor.id, ship))
		return Result::NotAuthorised;
	const World::Ship &record = registry.get<const World::Ship>(ship);
	const entt::entity market = rules.identities.Require(Kind::Market, deliver.venueId);
	const auto *pConstruction = registry.try_get<const World::Construction>(market);
	if (!pConstruction || pConstruction->companyId != record.companyId ||
	    pConstruction->phase != PortPhase::Gathering)
		return Result::Closed;
	if (record.dockedAt.empty())
		return Result::NotDocked;
	if (World::SettingOut(registry, ship))
		return Result::Travelling;
	const Content::VenueDefinition *pAt = Content::FindVenue(rules.content, record.dockedAt);
	const bool serves =
	    pAt && pAt->site.empty() &&
	    std::ranges::find(pAt->regions, pSite->site, &Content::RegionSelection::regionId) !=
	        pAt->regions.end();
	if (!serves && !PairServes(registry, rules.identities, record.dockedAt, pSite->site))
		return Result::WrongVenue;

	return Unload(
	           world, rules.identities, rules.content, rules.tuning.inputs,
	           registry.get<World::Cargo>(ship), registry.get<World::Stock>(market), record,
	           deliver.shipId, "port-goods")
	           ? Result::Succeeded
	           : Result::InsufficientStock;
}


Result Abandoned(
    SimWorld &world, const PortRules &rules, const Actor &actor, const AbandonPort &abandon)
{
	entt::registry &registry = world.Registry();
	const Content::VenueDefinition *pSite = SiteOf(rules, abandon.venueId);
	if (!pSite)
		return Result::UnknownTarget;
	const entt::entity market = rules.identities.Require(Kind::Market, abandon.venueId);
	const auto *pConstruction = registry.try_get<const World::Construction>(market);
	if (!pConstruction)
		return Result::UnknownTarget;
	if (registry
	        .get<const World::Company>(
	            rules.identities.Require(Kind::Company, pConstruction->companyId))
	        .principalId != actor.id)
		return Result::NotAuthorised;
	if (pConstruction->phase == PortPhase::Built)
		return Result::Closed;
	Close(world, rules, *pSite, market, "port-abandoned");
	return Result::Succeeded;
}


Result OperationBid(
    SimWorld &world, const PortRules &rules, const Actor &actor, const BidOperation &bid)
{
	entt::registry &registry = world.Registry();
	const entt::entity company = rules.identities.Find(Kind::Company, bid.companyId);
	if (!SiteOf(rules, bid.venueId) || company == entt::null)
		return Result::UnknownTarget;
	if (registry.get<const World::Company>(company).principalId != actor.id)
		return Result::NotAuthorised;
	auto *pOperation =
	    registry.try_get<World::Operation>(rules.identities.Require(Kind::Market, bid.venueId));
	const std::uint64_t now = world.Clock().Step();
	if (!pOperation || pOperation->bidClose == 0 || now >= pOperation->bidClose)
		return Result::Closed;
	if (bid.shareBps < 1 || bid.shareBps > Core::kWholeBps)
		return Result::InvalidPrice;
	const auto at =
	    std::ranges::lower_bound(pOperation->bids, bid.companyId, {}, &World::OperatingBid::companyId);
	const bool replaces = at != pOperation->bids.end() && at->companyId == bid.companyId;
	if (!replaces && pOperation->bids.size() >= rules.content.tuning.procurement.maxBids)
		return Result::LimitReached;
	const World::OperatingBid accepted{
	    bid.companyId, CorporationFor(registry, rules, bid.companyId), static_cast<int>(bid.shareBps),
	    now, rules.requests.RunningOrder()};
	if (replaces)
		*at = accepted;
	else
		pOperation->bids.insert(at, accepted);
	return Result::Succeeded;
}
} // namespace


std::uint64_t AddTotes(
    World::Stock &stock, const std::string &venueId, const std::string &itemId, std::uint64_t totes)
{
	const World::HoldingKey key{venueId, itemId};
	const auto holding = std::ranges::lower_bound(stock.holdings, key, {}, World::KeyOf);
	if (holding != stock.holdings.end() && World::KeyOf(*holding) == key)
	{
		const std::uint64_t added =
		    std::min(totes, Core::kMaxWarehouseTotes - holding->available - holding->reserved);
		holding->available += added;
		return added;
	}
	const std::uint64_t added = std::min(totes, Core::kMaxWarehouseTotes);
	if (added > 0)
		stock.holdings.insert(holding, {venueId, itemId, added, 0});
	return added;
}


std::uint64_t HeldTotes(const World::Stock &stock, std::string_view itemId)
{
	std::uint64_t held = 0;
	for (const World::Holding &holding : stock.holdings)
		held += holding.itemId == itemId ? holding.available : 0;
	return held;
}


void RegisterPorts(
    SimWorld &world, Command::Requests &requests, World::Identities &identities, Travel::Fleet &fleet,
    const Content::ContentSet &content)
{
	auto rules =
	    std::make_shared<PortRules>(identities, fleet, content, content.tuning.ports, requests);
	const std::uint64_t daySteps =
	    World::PeriodsOf(world.FixedStep(), content.tuning.economy.intervalSeconds).daySteps;
	rules->deadlineSteps = daySteps * content.tuning.ports.deadlineDays;
	rules->workSteps = daySteps * content.tuning.ports.workDays;
	rules->daySteps = daySteps;
	rules->bidSteps = daySteps * content.tuning.ports.operation.bidDays;
	rules->termSteps = daySteps * content.tuning.ports.operation.termDays;
	for (const Content::ProjectDefinition &project : content.tuning.projects)
		if (project.buildsPort)
			rules->portProjectId = project.projectId;
	requests.Register<StartPort>(
	    std::string{kStartPort}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const StartPort &start)
	    { return Started(target, *rules, actor, start); });
	requests.Register<DeliverPort>(
	    std::string{kDeliverPort}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const DeliverPort &deliver)
	    { return Delivered(target, *rules, actor, deliver); });
	requests.Register<AbandonPort>(
	    std::string{kAbandonPort}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const AbandonPort &abandon)
	    { return Abandoned(target, *rules, actor, abandon); });
	requests.Register<BidOperation>(
	    std::string{kBidOperation}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const BidOperation &bid)
	    { return OperationBid(target, *rules, actor, bid); });

	world.RegisterSystem(
	    {.name = std::string{kPortSystem},
	     .phase = Jettison::Ecs::TickPhase::Simulation,
	     // Nothing declared (Ecs::Access): a colony's port built grows the world's content
	     // (Identities::Grow), which every system reads.
	     .access = {},
	     .after = {std::string{kPricingSystem}, std::string{Travel::kDamageSystem}},
	     .run = [rules, &world](entt::registry &, double) { Advance(world, *rules); },
	     .before = {std::string{kBerthSystem}}},
	    {.next = [rules](const SimWorld &target) { return AdvanceNext(target, *rules); }});
}
} // namespace Manifest::Company
