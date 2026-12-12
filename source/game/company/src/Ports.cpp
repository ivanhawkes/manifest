#include "Ports.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <jettison/core/Assert.h>
#include <jettison/dock/Docks.h>
#include <jettison/ecs/Scheduler.h>
#include <jettison/math/Integer.h>
#include <jettison/physics/Components.h>
#include <jettison/sim/Order.h>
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
using World::Kind;
using World::PortPhase;


struct PortRules
{
	World::Identities &identities;
	Travel::Fleet &fleet;
	const Content::ContentSet &content;
	const Content::PortTuning &tuning;

	// The scenario's port sites, in its order.
	std::vector<const Content::VenueDefinition *> sites{};
	std::uint64_t deadlineSteps{0};
	std::uint64_t workSteps{0};
};


// The port site of the ID, or null for a venue that is none.
const Content::VenueDefinition *SiteOf(const PortRules &rules, std::string_view venueId)
{
	const Content::VenueDefinition *pVenue = Content::FindVenue(rules.content, venueId);
	return pVenue && !pVenue->site.empty() ? pVenue : nullptr;
}


// Closes the site's construction unbuilt, abandoned or past its deadline: the credits held less the
// share of its work done back to its company, the goods it was delivered to the company's stock where
// they were delivered, and the site open again.
void Close(SimWorld &world, const PortRules &rules, entt::entity market, std::string_view what)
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
		            construction.reserved, done, static_cast<std::int64_t>(rules.workSteps),
		            Jettison::Math::Round::Down)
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


// The port built: the credits held spent, its operator its company's organisation, its terms open to
// all at no premium, and its station made unless it is there.
void Build(
    SimWorld &world, const PortRules &rules, const Content::VenueDefinition &site, entt::entity market)
{
	entt::registry &registry = world.Registry();
	World::Construction &construction = registry.get<World::Construction>(market);
	construction.phase = PortPhase::Built;
	construction.reserved = 0;
	const std::string companyId = construction.companyId;

	// Made as it started, if its principal directed none.
	const entt::entity runBy = CorporationOf(
	    registry, registry.get<const World::Company>(rules.identities.Require(Kind::Company, companyId))
	                  .principalId);
	JETTISON_VERIFY(runBy != entt::null);
	registry.get<World::Broker>(rules.identities.Require(Kind::Broker, site.venueId)).operatorId =
	    registry.get<const World::Identity>(runBy).id;

	// Set once, a change from none (L04), so a quote of the site's open terms is stale.
	constexpr std::uint32_t kBuiltRevision = 1;
	registry.emplace_or_replace<World::Terms>(market, kBuiltRevision, 0, std::vector<std::string>{});
	if (rules.fleet.StationOf(registry, site.venueId) == entt::null)
		(void)Travel::OpenStation(world, rules.fleet, site);
	world.Events().Emit(
	    World::Activity{.what = "port-built", .companyId = companyId, .placeId = site.venueId});
	GrantConcession(world, rules.identities, site.site, companyId);
}


void Advance(SimWorld &world, const PortRules &rules)
{
	entt::registry &registry = world.Registry();
	const std::uint64_t now = world.Clock().Step();
	for (const Content::VenueDefinition *pSite : rules.sites)
	{
		const entt::entity market = rules.identities.Require(Kind::Market, pSite->venueId);
		auto *pConstruction = registry.try_get<World::Construction>(market);
		if (!pConstruction || pConstruction->phase == PortPhase::Built)
			continue;
		if (now >= pConstruction->deadline)
		{
			Close(world, rules, market, "port-expired");
			continue;
		}
		if (pConstruction->phase == PortPhase::Gathering &&
		    std::ranges::all_of(
		        rules.tuning.inputs,
		        [&](const Content::ItemTotes &input)
		        {
			        return HeldTotes(registry.get<const World::Stock>(market), input.itemId) >=
			               input.totes;
		        }))
		{
			registry.remove<World::Stock>(market);
			pConstruction->phase = PortPhase::Working;
			pConstruction->begun = now;
		}
		if (pConstruction->phase == PortPhase::Working && now - pConstruction->begun >= rules.workSteps)
			Build(world, rules, *pSite, market);
	}
}


// The first step the ports' system has to run in: a construction's deadline, or the step its work is
// done, whichever is sooner; never with none under way. Goods are delivered only by command, in whose
// step it runs.
std::uint64_t AdvanceNext(const SimWorld &world, const PortRules &rules)
{
	std::uint64_t next = std::numeric_limits<std::uint64_t>::max();
	for (const auto [market, construction] : world.Registry().view<const World::Construction>().each())
	{
		if (construction.phase == PortPhase::Built)
			continue;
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
	const entt::entity market = rules.identities.Require(Kind::Market, start.venueId);
	if (registry.all_of<World::Construction>(market))
		return Result::SiteTaken;
	World::Account &account =
	    registry.get<World::Account>(rules.identities.Require(Kind::CompanyAccount, start.companyId));
	const std::int64_t cost = rules.tuning.cost;
	if (account.balance < cost)
		return Result::InsufficientFunds;

	const std::int64_t charge =
	    MulDiv(cost, rules.tuning.mobilisationBps, Core::kWholeBps, Jettison::Math::Round::HalfUp)
	        .value();
	const std::uint64_t now = world.Clock().Step();
	const World::Company &owner = registry.get<const World::Company>(company);
	if (CorporationOf(registry, owner.principalId) == entt::null)
		registry.emplace<World::Organisation>(
		    rules.identities.MustCreate(
		        registry, Kind::Organisation, rules.identities.MustIssue(Kind::Organisation)),
		    Content::OrganisationKind::Corporation, owner.displayName, owner.principalId);
	account.balance -= cost;
	registry.emplace<World::Construction>(
	    market, start.companyId, PortPhase::Gathering, now, now + rules.deadlineSteps, 0,
	    cost - charge);
	registry.emplace<World::Stock>(market);
	world.Events().Emit(
	    World::Activity{
	        .what = "port-start",
	        .companyId = start.companyId,
	        .placeId = start.venueId,
	        .credits = -cost});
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
	const Content::VenueDefinition *pAt = Content::FindVenue(rules.content, record.dockedAt);
	if (!pAt || !pAt->site.empty() ||
	    std::ranges::find(pAt->regions, pSite->site, &Content::RegionSelection::regionId) ==
	        pAt->regions.end())
		return Result::WrongVenue;

	World::Cargo &cargo = registry.get<World::Cargo>(ship);
	World::Stock &stock = registry.get<World::Stock>(market);
	bool delivered = false;
	for (const Content::ItemTotes &input : rules.tuning.inputs)
	{
		const auto lot = std::ranges::find(cargo.lots, input.itemId, &World::Lot::itemId);
		const std::uint64_t held = HeldTotes(stock, input.itemId);
		if (lot == cargo.lots.end() || held >= input.totes)
			continue;
		const std::uint64_t accepted = std::min(lot->totes, input.totes - held);
		(void)AddTotes(stock, record.dockedAt, input.itemId, accepted);
		lot->totes -= accepted;
		if (lot->totes == 0)
			cargo.lots.erase(lot);
		delivered = true;
		world.Events().Emit(
		    World::Activity{
		        .what = "port-goods",
		        .companyId = record.companyId,
		        .shipId = deliver.shipId,
		        .placeId = record.dockedAt,
		        .itemId = input.itemId,
		        .totes = accepted});
	}
	return delivered ? Result::Succeeded : Result::InsufficientStock;
}


Result Abandoned(
    SimWorld &world, const PortRules &rules, const Actor &actor, const AbandonPort &abandon)
{
	entt::registry &registry = world.Registry();
	if (!SiteOf(rules, abandon.venueId))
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
	Close(world, rules, market, "port-abandoned");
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
	auto rules = std::make_shared<PortRules>(identities, fleet, content, content.tuning.ports);
	for (const Content::VenueDefinition &venue : Content::SelectedScenario(content).venues)
		if (!venue.site.empty())
			rules->sites.push_back(&venue);
	const std::uint64_t daySteps =
	    World::PeriodsOf(world.FixedStep(), content.tuning.economy.intervalSeconds).daySteps;
	rules->deadlineSteps = daySteps * content.tuning.ports.deadlineDays;
	rules->workSteps = daySteps * content.tuning.ports.workDays;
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

	using Jettison::Ecs::Access;
	world.RegisterSystem(
	    {.name = std::string{kPortSystem},
	     .phase = Jettison::Ecs::TickPhase::Simulation,
	     // What building a port writes: its operator and terms, its station on its rails, and its
	     // region's concession.
	     .access =
	         Access::Of<
	             World::Construction, World::Stock, World::Company, World::Organisation,
	             World::Identity, World::Account, World::Broker, World::Region, World::Deposits,
	             World::RunningClock>()
	             .Writing<
	                 World::Construction, World::Stock, World::Account, World::Broker, World::Terms,
	                 World::Concession, Jettison::Dock::Platform, Jettison::Dock::Berth,
	                 Jettison::Physics::Body, Jettison::Physics::OnRails, Jettison::Physics::LocalFrame,
	                 Jettison::Sim::Transform, Jettison::Sim::InFrame>(),
	     .after = {std::string{kPricingSystem}},
	     .run = [rules, &world](entt::registry &, double) { Advance(world, *rules); },
	     .before = {std::string{kBerthSystem}}},
	    {.next = [rules](const SimWorld &target) { return AdvanceNext(target, *rules); }});
}
} // namespace Manifest::Company
