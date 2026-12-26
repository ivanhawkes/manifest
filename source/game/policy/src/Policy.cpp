#include <manifest/policy/Policy.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <functional>
#include <initializer_list>
#include <limits>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <glm/geometric.hpp>

#include <jettison/core/Assert.h>
#include <jettison/dock/Docks.h>
#include <jettison/ecs/Scheduler.h>
#include <jettison/math/Integer.h>
#include <jettison/math/Random.h>
#include <jettison/physics/Components.h>
#include <jettison/reflect/Reflect.h>
#include <jettison/sim/Controller.h>
#include <jettison/sim/Order.h>
#include <jettison/sim/Snapshot.h>
#include <jettison/spatial/FrameIndices.h>
#include <jettison/time/FixedStep.h>
#include <manifest/space/Cruise.h>

#include <manifest/company/Company.h>
#include <manifest/config/SimulationConfig.h>
#include <manifest/procurement/Procurement.h>
#include <manifest/trade/Credit.h>
#include <manifest/trade/Trade.h>
#include <manifest/travel/Customs.h>
#include <manifest/travel/Travel.h>
#include <manifest/types/Decimal.h>
#include <manifest/types/Units.h>
#include <manifest/world/Customs.h>
#include <manifest/world/FromContent.h>
#include <manifest/world/Haulage.h>
#include <manifest/world/LifeSupport.h>
#include <manifest/world/Markets.h>
#include <manifest/world/Passengers.h>
#include <manifest/world/Periods.h>
#include <manifest/world/State.h>
#include <manifest/world/World.h>

namespace Manifest::Policy
{
namespace
{
using Command::Actor;
using Command::Result;
using Jettison::Math::MulDiv;
using Jettison::Math::Round;
using Jettison::Math::SaturatingAdd;
using Jettison::Math::SaturatingCast;
using Jettison::Sim::SimWorld;
using Jettison::Time::kSecondsPerDay;
using World::Kind;
using World::Phase;


// The fuel a leg is estimated to leave in its tanks at the least, a gram, so that Travel::Burned's
// rounding up of its own sums never refuses a thrust chosen as the most the tanks allow.
constexpr double kFuelMarginKilograms = 0.001;

// The least pellets a drive that lights at all burns: Travel::Burned rounds up to the gram.
constexpr double kLeastBurnKilograms = 1.0 / Core::kGramsPerKilogram;

// What a leg's estimated burn is multiplied by to be held against its tanks: the course travel settles
// is to the step and goes round what the estimate does not. A best guess, past all but the slowest
// burns between a planet's own stations.
constexpr double kEstimatedFuelShare = 1.01;

// A job's decisions in one step: choosing leads at once to buying where its ship is docked, or to
// selling, and a blocked job's retry to choosing.
constexpr int kMaxDecisions = 4;


// What the system runs on, worked out once from the content.
struct Rules
{
	Command::Requests &requests;
	World::Identities &identities;
	const Content::ContentSet &content;

	// The scenario's venues and items, in its order, each item with the count of its units a tote holds
	// and a tote's tonnes, packed, litres and worth at its base price.
	struct Item
	{
		std::string itemId;
		double unitsPerTote{0.0};
		double tonnesPerTote{0.0};
		std::uint64_t litresPerTote{0};
		double worthPerTote{0.0};
	};
	std::vector<std::string> venues;

	// The most ships on policies making for one good at each venue at once.
	std::vector<std::uint64_t> haulers;
	std::vector<Item> items;
	int feeBps{0};
	std::uint64_t turnSteps{0};
	std::uint64_t daySteps{0};

	// How long arrears stand before their ship's cargo is seized, in steps.
	std::uint64_t graceSteps{0};

	// How long a job stays blocked with a lot before it cuts its losses (autopilot.cutLossHours), in
	// steps.
	std::uint64_t cutLossSteps{0};

	// What a job waits after docking and before choosing again, and from a tender's publication before
	// it bids on it, in steps, and the share of a lot it buys: a player's (autopilot.players) and the
	// world's own traders' (autopilot.world).
	struct Handicap
	{
		std::uint64_t dockedSteps{0};
		std::uint64_t choosingSteps{0};
		std::uint64_t biddingSteps{0};
		double lotShare{1.0};
	};

	Handicap players;
	Handicap world;

	// How long a ship on a standing route waits after a round of it with nothing traded, in steps.
	std::uint64_t routeIdleSteps{0};

	// Scouting's (autopilot.scouting), in steps: how long a job has found no trade before it scouts,
	// how old a report is old, and how long a market scouted is left alone.
	std::uint64_t scoutIdleSteps{0};
	std::uint64_t oldReportSteps{0};
	std::uint64_t scoutAgainSteps{0};

	// What the policies' scripts are asked through (L39); null where none are loaded.
	std::shared_ptr<TradeScripts> pScripts{};
};


Result Sets(SimWorld &world, const World::Identities &identities, const Actor &actor, const Set &set)
{
	entt::registry &registry = world.Registry();
	const entt::entity ship = identities.Find(Kind::Ship, set.shipId);
	if (ship == entt::null)
		return Result::UnknownTarget;
	if (!World::Owns(registry, identities, actor.id, ship))
		return Result::NotAuthorised;
	if (set.targetProfit < 0 || set.lossAllowance < 0 || set.influence < 0 ||
	    set.thrustBps > World::kFullThrustBps)
		return Result::InvalidQuantity;
	const entt::entity principal = identities.Find(Kind::Principal, actor.id);
	registry.emplace_or_replace<World::Policy>(
	    ship, set.enabled, set.targetProfit, set.lossAllowance, set.thrustBps, set.contracts,
	    set.leastMarginBps, set.influence,
	    principal != entt::null && registry.get<const World::Principal>(principal).npc, set.scouting,
	    set.script);
	if (!registry.all_of<World::Job>(ship))
		registry.emplace<World::Job>(ship);
	return Result::Succeeded;
}


Result SetsRoute(
    SimWorld &world, const World::Identities &identities, const Content::ContentSet &content,
    const Actor &actor, const SetRoute &set)
{
	entt::registry &registry = world.Registry();
	const entt::entity ship = identities.Find(Kind::Ship, set.shipId);
	if (ship == entt::null)
		return Result::UnknownTarget;
	if (!World::Owns(registry, identities, actor.id, ship))
		return Result::NotAuthorised;
	auto *pJob = registry.try_get<World::Job>(ship);
	const auto *pWas = registry.try_get<const World::StandingRoute>(ship);

	// Whatever held a ship on its route is weighed again at once.
	const auto reconsider = [&]
	{
		if (pWas && pJob && pJob->phase == Phase::Blocked)
			pJob->retry = world.Clock().Step();
	};
	if (set.stops.empty())
	{
		reconsider();
		registry.remove<World::StandingRoute>(ship);
		return Result::Succeeded;
	}
	const std::vector<Content::ItemSelection> &items = Content::SelectedScenario(content).items;
	for (const World::RouteStop &stop : set.stops)
	{
		const Core::ItemNode *pItem = Content::FindItem(content, stop.itemId);
		if (Travel::StationOf(registry, content, stop.venueId) == entt::null || pItem == nullptr ||
		    pItem->licensed ||
		    std::ranges::find(items, stop.itemId, &Content::ItemSelection::itemId) == items.end())
			return Result::UnknownTarget;
		if (stop.price <= 0)
			return Result::InvalidPrice;
	}
	World::StandingRoute route{set.stops};
	if (World::Broken(route))
		return Result::InvalidQuantity;

	reconsider();
	if (pWas)
	{
		// At the same stations, whatever else has changed, the ship goes on to the stop it was making
		// for.
		if (std::ranges::equal(
		        pWas->stops, set.stops, {}, &World::RouteStop::venueId, &World::RouteStop::venueId))
			route.next = pWas->next;
	}
	else if (pJob)
	{
		// Its trade is dropped, what it has aboard the company's as any cargo, and a pause or a journey
		// under way still waited for.
		const std::uint64_t waitUntil = pJob->waitUntil;
		*pJob = World::Job{};
		pJob->waitUntil = waitUntil;
		if (const auto *pJourney = registry.try_get<const World::Journey>(ship);
		    pJourney && !pJourney->Ended())
		{
			pJob->phase = Phase::ToStop;
			pJob->destinationId = pJourney->venueId;
		}
	}
	registry.emplace_or_replace<World::StandingRoute>(ship, std::move(route));
	return Result::Succeeded;
}


Result Retired(SimWorld &world, const World::Identities &identities, const Retire &retire)
{
	entt::registry &registry = world.Registry();
	const entt::entity principal = identities.Find(Kind::Principal, retire.principalId);
	if (principal == entt::null)
		return Result::UnknownTarget;
	World::Principal &state = registry.get<World::Principal>(principal);
	if (state.npc)
		return Result::Succeeded;
	state.npc = true;
	std::uint64_t npcs = 0;
	for (const auto [entity, each] : registry.view<const World::Principal>().each())
		npcs += each.npc ? 1 : 0;
	std::vector<entt::entity> ships;
	for (const auto [entity, ship] : registry.view<const World::Ship>().each())
		if (registry.get<const World::Company>(identities.Require(Kind::Company, ship.companyId))
		        .principalId == retire.principalId)
			ships.push_back(entity);
	Jettison::Sim::SortByEntity(ships);
	const Actor owner{Command::ActorKind::Principal, retire.principalId};
	for (const entt::entity ship : ships)
	{
		const Result enabled = Sets(
		    world, identities, owner,
		    Set{registry.get<const World::Identity>(ship).id, true, 0, 0, 0, true, BotMarginBps(npcs)});
		JETTISON_VERIFY(enabled == Result::Succeeded);
		registry.remove<World::StandingRoute>(ship);
	}
	for (auto [entity, organisation] : registry.view<World::Organisation>().each())
		if (organisation.principalId == retire.principalId)
			organisation.principalId.clear();
	return Result::Succeeded;
}


// The venue's docking fee as posted now for the ship's fee class (D-100).
std::int64_t DockingFee(
    const entt::registry &registry, const World::Identities &identities,
    const Content::ContentSet &content, const World::Ship &ship, std::string_view venueId)
{
	const World::ClassFees *pFees = World::Find(
	    registry.get<const World::Fees>(identities.Require(Kind::Market, std::string{venueId})),
	    Content::FeeClass(content, ship.hullId));
	JETTISON_VERIFY(pFees != nullptr);
	return pFees->docking;
}


const World::Line *LineOf(
    const World::Markets &markets, std::string_view venueId, std::string_view itemId)
{
	const World::Report *pReport = markets.Find(venueId);
	if (!pReport)
		return nullptr;
	const auto line = std::ranges::find(pReport->lines, itemId, &World::Line::itemId);
	return line == pReport->lines.end() ? nullptr : &*line;
}


// The company's last price for the item (World::Paid), raw microcredits per its unit; 0 for a good
// it never bought (D-100).
std::int64_t LastPaid(
    const entt::registry &registry, const World::Identities &identities, const std::string &companyId,
    std::string_view itemId)
{
	const auto *pPaid =
	    registry.try_get<const World::Paid>(identities.Require(Kind::Company, companyId));
	const World::PaidPrice *pPrice = pPaid ? World::Find(*pPaid, itemId) : nullptr;
	return pPrice ? pPrice->price : 0;
}


// What the quantities come to at their prices, raw microcredits per unit, in whole credits rounded up.
std::int64_t Worth(std::initializer_list<std::pair<double, std::int64_t>> amounts)
{
	double micro = 0.0;
	for (const auto &[quantity, price] : amounts)
		micro += quantity * static_cast<double>(price);
	const double credits = std::ceil(micro / static_cast<double>(Core::Decimal::kScale));
	return SaturatingCast<std::int64_t>(credits);
}


// What burnt fuel is worth, reaction mass at its price a kilogram and the drive's pellets at theirs a
// unit.
std::int64_t FuelWorth(
    const Content::ContentSet &content, const Content::DriveDefinition &drive,
    const World::Fuel &burned, std::int64_t massPrice, std::int64_t pelletPrice)
{
	return Worth(
	    {{burned.reactionMass, massPrice},
	     {burned.pellets / Content::KilogramsPerUnit(Content::PelletItem(content, drive)),
	      pelletPrice}});
}


// What the life support is worth at the company's last prices for its goods: the oxygen in
// kilograms, its unit, and the cartridges' occupant-days, a cartridge for each cartridgeOccupantDays.
std::int64_t Upkeep(
    const entt::registry &registry, const World::Identities &identities,
    const Content::ContentSet &content, const std::string &companyId, double oxygenKilograms,
    double cartridgeDays)
{
	const Content::LifeSupportTuning &tuning = content.tuning.lifeSupport;
	return Worth(
	    {{oxygenKilograms, LastPaid(registry, identities, companyId, tuning.oxygenItemId)},
	     {cartridgeDays / tuning.cartridgeOccupantDays,
	      LastPaid(registry, identities, companyId, tuning.cartridgeItemId)}});
}


// A cruise of a route (Travel::Hop): the venue it leaves, empty from space or a stargate, its metres,
// what is paid for it, the docking fee of the venue it flies to and the tolls of the lanes its journey
// takes, whether a trade's lot is aboard, its system and the bodies it flies between, and the seconds
// on the lane it leads into. One no lanes lead to its venue for is not reachable. One overridden lights
// its drive within its radius, its fine with its fee.
struct Leg
{
	std::string fromId;
	double metres{0.0};
	std::int64_t fee{0};
	bool laden{false};
	std::string fromBody;
	std::string toId;
	const Manifest::Space::StarSystem *pSystem{nullptr};
	double laneSeconds{0.0};
	bool reachable{true};
	bool overridden{false};

	// Whether the ship docks at its end: a journey's last.
	bool docks{false};

	// Where it leaves from now, in its system.
	glm::dvec3 left{0.0};
};


// The legs from where the ship is to the destination, by the source
// where there is one and the ship is not docked there; none docked at the destination. With a fine, the
// first journey of them is an override fined it, not reachable to another system.
std::vector<Leg> Legs(
    const entt::registry &registry, const World::Identities &identities,
    const Content::ContentSet &content, entt::entity ship, std::string_view sourceId,
    std::string_view destinationId, std::optional<std::int64_t> fine = {})
{
	const World::Ship &record = registry.get<const World::Ship>(ship);
	std::vector<Leg> legs;

	// The journey's cruises from a place in a system, its fees and tolls with the first.
	const auto fly = [&](std::uint64_t system, const glm::dvec3 &from, std::string_view fromId,
	                     std::string_view body, std::string_view toId, bool laden)
	{
		const bool overrides = legs.empty() && fine;
		const std::int64_t fee = SaturatingAdd(
		    DockingFee(registry, identities, content, record, toId), overrides ? *fine : 0);
		const std::optional<Travel::Itinerary> way =
		    Travel::Plan(registry, content, system, from, body, toId, overrides, ship);
		if (!way || (overrides && !way->jumps.empty()))
		{
			legs.push_back(
			    {std::string{fromId}, 0.0, fee, laden, std::string{body}, std::string{toId}});
			legs.back().reachable = false;
			legs.back().docks = true;
			return;
		}
		for (std::size_t hop = 0; hop < way->hops.size(); ++hop)
		{
			const Travel::Hop &each = way->hops[hop];
			legs.push_back(
			    {hop == 0 ? std::string{fromId} : std::string{}, each.metres, hop == 0 ? fee : 0, laden,
			     each.from, each.to, each.pSystem});
			legs.back().left = each.left;
			if (hop < way->jumps.size())
				legs.back().laneSeconds = way->jumps[hop].transitSeconds;
		}
		legs.back().docks = true;
		Leg &first = legs[legs.size() - way->hops.size()];
		first.overridden = overrides;
		for (const Content::Jump &jump : way->jumps)
			first.fee = SaturatingAdd(first.fee, jump.toll);
	};

	// Where the ship is, its pad's place while docked, as Travel::Travel measures a leg from.
	const glm::dvec3 here = registry.get<const Jettison::Sim::Transform>(ship).position;
	const bool atSource = sourceId.empty() || record.dockedAt == sourceId;
	if (atSource && record.dockedAt == destinationId)
		return {};
	const auto *pInFrame = registry.try_get<const Jettison::Sim::InFrame>(ship);
	const auto *pFrame = registry.try_get<const Jettison::Physics::LocalFrame>(ship);
	const std::uint64_t system = pInFrame ? pInFrame->frame : Jettison::Sim::kNoFrame;
	const std::string body = pFrame ? pFrame->body : record.dockedAt;
	if (atSource)
	{
		fly(system, here, record.dockedAt, body, destinationId, true);
		return legs;
	}
	fly(system, here, record.dockedAt, body, sourceId, false);
	const entt::entity source = Travel::StationOf(registry, content, sourceId);
	JETTISON_VERIFY(source != entt::null);
	fly(registry.get<const Jettison::Sim::InFrame>(source).frame,
	    registry.get<const Jettison::Sim::Transform>(source).position, sourceId, sourceId,
	    destinationId, true);
	return legs;
}


// The totes of pellets the ship's next refuel loads to fill its magazine, which a policy keeps room in
// the hold for; none for a ship that does not refuel.
std::uint64_t RefuelTotes(
    const entt::registry &registry, const World::Identities &identities,
    const Content::ContentSet &content, entt::entity ship)
{
	const World::Ship &record = registry.get<const World::Ship>(ship);
	const auto *pRefuel = registry.try_get<const World::Refuel>(ship);
	const Content::DriveDefinition *pClass = Content::DriveOf(content, record.hullId);
	const std::optional<World::Fuel> tanks =
	    identities.FuelTanks(record, registry.try_get<const World::Systems>(ship));
	const auto *pFuel = registry.try_get<const World::Fuel>(ship);
	if ((pRefuel && !pRefuel->enabled) || !pClass || !tanks || !pFuel)
		return 0;
	const Core::ItemNode &item = Content::PelletItem(content, *pClass);
	const double kilogramsPerUnit = Content::KilogramsPerUnit(item);
	return Company::PelletTotes(
	    content.tuning.fuel, tanks->pellets, pFuel->pellets,
	    World::Aboard(
	        registry.get<const World::Cargo>(ship), item.itemId, Content::UnitsPerTote(item)) *
	        kilogramsPerUnit,
	    Content::UnitsPerTote(item) * kilogramsPerUnit);
}


// The cruises a job's decision has estimated (Travel::Estimated), which nothing it weighs changes: by
// the leg's ends, where it leaves the first from, its thrust, and whether it lights within its radius.
using Cruises = std::map<
    std::tuple<std::string, std::string, double, double, double, std::uint32_t, bool>,
    std::optional<Manifest::Space::CruiseEstimate>>;


// Whether the ship's own air lasts the route's seconds (Route::airLasts).
bool AirLasts(
    const entt::registry &registry, const World::Identities &identities,
    const Content::ContentSet &content, entt::entity ship, const World::Markets &markets,
    const std::vector<Leg> &legs, double seconds)
{
	const double days = World::AirOf(registry, content, ship).Days();
	const double needed = seconds / kSecondsPerDay;
	const World::Ship &record = registry.get<const World::Ship>(ship);
	if (legs.empty() || needed + kAirReserveDays <= days)
		return true;
	if (record.dockedAt.empty())
		return needed <= days;
	const auto sells = [&](const std::string &itemId)
	{
		const std::string &venueId = legs.back().toId;
		const World::Line *pLine =
		    Trade::MayBuy(registry, identities, content, record.companyId, venueId, itemId)
		        ? LineOf(markets, venueId, itemId)
		        : nullptr;
		return pLine && !pLine->asks.empty();
	};
	return needed + kAirMarginDays <= days && sells(content.tuning.lifeSupport.oxygenItemId) &&
	       sells(content.tuning.lifeSupport.cartridgeItemId);
}


// The route's legs flown at the thrust, as EstimateRoute is. lotTonnes is the mass of a lot not yet
// bought; a lot already aboard is counted by Travel::TonnesAboard, so callers pass 0 for it. For a
// caller with no use for a route its tanks cannot fly, not whole, it stops at the first leg they
// cannot, its other fields then unset or short. Not pelletsBought, its magazine is flown as it is.
Route Priced(
    const entt::registry &registry, const World::Identities &identities,
    const Content::ContentSet &content, entt::entity ship, const World::Markets &markets, double now,
    const std::vector<Leg> &legs, std::uint32_t thrustBps, double lotTonnes, Cruises &cruises,
    bool whole = true, bool pelletsBought = true)
{
	const World::Ship &record = registry.get<const World::Ship>(ship);
	const Content::FuelTuning &tuning = content.tuning.fuel;
	const Content::LifeSupportTuning &lifeSupport = content.tuning.lifeSupport;
	const Content::ShipClassSpec *pHull = Content::FindHull(content, record.hullId);
	const int occupants = pHull == nullptr ? 0 : pHull->occupants.value_or(0);
	const auto *pSystems = registry.try_get<const World::Systems>(ship);
	const double drawShare = pSystems ? World::DrawShare(content, pSystems->fitted) : 1.0;

	// The drive as Travel::Travel flies it: the authored one, on a profile at the thrust where the
	// ship's drive has one.
	const auto authored = content.drives.find(Content::RegistryName(record.hullId));
	const auto *pDrive = registry.try_get<const Manifest::Space::CruiseDrive>(ship);
	std::optional<Manifest::Space::CruiseDrive> flown;
	if (authored != content.drives.end())
		flown = authored->second;
	else if (pDrive)
		flown = *pDrive;
	const Content::DriveDefinition *pClass = Content::DriveOf(content, record.hullId);
	const bool burns = flown && pDrive && pDrive->profile && pClass;
	if (burns)
		flown->profile = Travel::Profile(
		    flown->profile ? *flown->profile : *pDrive->profile, thrustBps, Travel::kMilliGPerG);

	const auto *pFuel = registry.try_get<const World::Fuel>(ship);
	const World::Fuel current = pFuel ? *pFuel : World::Fuel{};
	const std::optional<World::Fuel> tanks =
	    identities.FuelTanks(record, registry.try_get<const World::Systems>(ship));
	const double dry = Travel::TonnesAboard(registry, identities, content, ship) -
	                   (current.reactionMass + current.pellets) / Core::kKilogramsPerTonne;
	const auto *pRefuel = registry.try_get<const World::Refuel>(ship);
	const bool refuels = !pRefuel || pRefuel->enabled;

	// What refuelling where reaction mass is sold leaves in the tanks: whole totes up to their room, as
	// Company's refuel buys it.
	const Core::ItemNode *pMassItem = Content::FindItem(content, tuning.reactionMassItemId);
	const double massPerTote = pMassItem == nullptr ? 0.0 : Content::UnitsPerTote(*pMassItem);
	const auto refuelled = [&](double held)
	{
		return massPerTote > 0.0 && tanks
		           ? held + std::max(0.0, std::floor((tanks->reactionMass - held) / massPerTote)) *
		                        massPerTote
		           : held;
	};

	// What a refuel has for the magazine, in kilograms: the pellets aboard, and the totes the hold has
	// room for, each of so many.
	double pelletKilogramsPerUnit = 1.0;
	double pelletsAboard = 0.0;
	double pelletKilogramsPerTote = 0.0;
	double holdRoom = 0.0;
	if (burns)
	{
		const Core::ItemNode &pelletItem = Content::PelletItem(content, *pClass);
		pelletKilogramsPerUnit = Content::KilogramsPerUnit(pelletItem);
		pelletsAboard = World::Aboard(
		                    registry.get<const World::Cargo>(ship), pelletItem.itemId,
		                    Content::UnitsPerTote(pelletItem)) *
		                pelletKilogramsPerUnit;
		pelletKilogramsPerTote = Content::UnitsPerTote(pelletItem) * pelletKilogramsPerUnit;
		holdRoom = static_cast<double>(identities.Room(registry, ship, pelletItem.itemId));
	}

	Route route;
	World::Fuel left = current;
	for (const Leg &leg : legs)
	{
		if (!whole && !route.fuelled)
			return route;
		route.fuelled = route.fuelled && leg.reachable;

		// Each leg's crossings, its ends' as travel works them out.
		// shortcut: round the bodies its ends orbit alone and with no keepout checked
		// (Travel::Estimated), not as travel settles it (Space::SettleCruise), which takes a pulse
		// drive some ten times as long, too dear for every trade a job weighs; refine when an estimate
		// is seen to choose a journey travel then refuses or burns past kEstimatedFuelShare.
		if (flown && pClass && leg.pSystem)
		{
			const Travel::Exclusion exclusion =
			    leg.overridden ? Travel::Exclusion{}
			                   : Travel::ExclusionOf(
			                         registry, content, *leg.pSystem, *pClass, leg.fromBody, leg.toId);
			flown->departureClearance = exclusion.departureClearance;
			flown->arrivalClearance = exclusion.arrivalClearance;
		}

		// Each fuel the venue the leg leaves sells, where the ship refuels, at its ask, its tanks
		// filled by whole totes; at the last price paid with what is left in them where not.
		const auto sold = [&](const std::string &itemId) -> const World::Line *
		{
			const World::Line *pLine =
			    refuels && !leg.fromId.empty() &&
			            Trade::MayBuy(
			                registry, identities, content, record.companyId, leg.fromId, itemId)
			        ? LineOf(markets, leg.fromId, itemId)
			        : nullptr;
			return pLine && !pLine->asks.empty() ? pLine : nullptr;
		};
		const World::Line *pMass = sold(tuning.reactionMassItemId);
		const World::Line *pPellets = burns && pelletsBought ? sold(pClass->pelletItemId) : nullptr;

		// A venue selling pellets fills the magazine from the pellets aboard and the totes its room
		// needs past them, as far as the hold has room, as Company's refuel buys them; what the
		// magazine has no room for stays in the hold, and its mass with it.
		// shortcut: the hold's room and the pellets aboard are the ship's as it is now, for every leg;
		// refine when a route of several refuels is seen estimated past what its hold can take.
		double bought = 0.0;
		if (pPellets && tanks && pelletKilogramsPerTote > 0.0)
			bought =
			    std::min(
			        static_cast<double>(Company::PelletTotes(
			            tuning, tanks->pellets, left.pellets, pelletsAboard, pelletKilogramsPerTote)),
			        holdRoom) *
			    pelletKilogramsPerTote;
		const World::Fuel start{
		    pMass && tanks ? refuelled(left.reactionMass) : left.reactionMass,
		    pPellets && tanks ? std::min(tanks->pellets, left.pellets + pelletsAboard + bought)
		                      : left.pellets};
		const auto covers = [](double held, double kilograms)
		{ return (kilograms * kEstimatedFuelShare) + kFuelMarginKilograms <= held; };

		// Tanks that cover no burn at all need no cruise estimated to say so: a ship flown at the most
		// thrust its tanks could lands all but dry, and looks for a trade every turn it stays so. A leg
		// with a clearance at both ends may be all crossing and burn nothing.
		const bool lights =
		    burns && !(flown->departureClearance > 0.0 && flown->arrivalClearance > 0.0);
		if (!whole && burns && !covers(start.pellets, lights ? kLeastBurnKilograms : 0.0))
		{
			route.fuelled = false;
			return route;
		}

		static const std::optional<Manifest::Space::CruiseEstimate> kNone;
		const auto estimated = [&]() -> const std::optional<Manifest::Space::CruiseEstimate> &
		{
			const auto [found, added] = cruises.try_emplace(
			    {leg.fromBody, leg.toId, leg.left.x, leg.left.y, leg.left.z, thrustBps,
			     leg.overridden});
			if (added)
				found->second = Travel::Estimated(
				    registry, {leg.pSystem, leg.fromBody, leg.toId, leg.metres, leg.left}, *flown, now);
			return found->second;
		};
		const std::optional<Manifest::Space::CruiseEstimate> &cruise = burns ? estimated() : kNone;
		const double cruising = cruise  ? cruise->seconds
		                        : flown ? Manifest::Space::CruiseSeconds(*flown, leg.metres)
		                                : 0.0;
		const double seconds = cruising + leg.laneSeconds;
		route.seconds += seconds + tuning.legAllowanceSeconds;
		const double occupantDays = occupants * seconds / kSecondsPerDay * drawShare;
		route.charges = SaturatingAdd(
		    route.charges,
		    SaturatingAdd(
		        leg.fee, Upkeep(
		                     registry, identities, content, record.companyId,
		                     occupantDays * lifeSupport.oxygenKilogramsPerOccupantDay, occupantDays)));
		if (!cruise)
		{
			route.fuelled = route.fuelled && !burns;
			continue;
		}

		const World::Fuel burned = Travel::Burned(
		    *pClass, cruise->pushes,
		    dry + (start.reactionMass + left.pellets + bought) / Core::kKilogramsPerTonne +
		        (leg.laden ? lotTonnes : 0.0),
		    pelletKilogramsPerUnit);
		route.fuelled = route.fuelled &&
		                (!pClass->exhaustKms || covers(start.reactionMass, burned.reactionMass)) &&
		                covers(start.pellets, burned.pellets);
		left = {
		    std::max(0.0, start.reactionMass - burned.reactionMass),
		    std::max(0.0, start.pellets - burned.pellets)};
		const auto price = [&](const World::Line *pLine, const std::string &itemId)
		{ return pLine ? pLine->Ask() : LastPaid(registry, identities, record.companyId, itemId); };
		route.charges = SaturatingAdd(
		    route.charges, FuelWorth(
		                       content, *pClass, burned, price(pMass, tuning.reactionMassItemId),
		                       price(pPellets, pClass->pelletItemId)));
	}
	route.airLasts = AirLasts(registry, identities, content, ship, markets, legs, route.seconds);
	return route;
}


// What a fill of the units at the price nets a seller, or costs a buyer, by one fill's rules.
std::optional<std::int64_t> Proceeds(std::int64_t price, double units, int feeBps)
{
	const std::optional<std::int64_t> gross = Trade::Cost(price, units, false);
	const std::optional<std::int64_t> fee = gross ? Trade::Fee(*gross, feeBps) : std::nullopt;
	return fee ? std::optional{*gross - *fee} : std::nullopt;
}


std::optional<std::int64_t> Outlay(std::int64_t price, double units, int feeBps)
{
	const std::optional<std::int64_t> gross = Trade::Cost(price, units, false);
	const std::optional<std::int64_t> fee = gross ? Trade::Fee(*gross, feeBps) : std::nullopt;
	if (!fee || *gross > Core::kMaxCredits - *fee)
		return std::nullopt;
	return *gross + *fee;
}


// One ship's job, with what its decisions read and send.
struct Context
{
	SimWorld &world;
	const Rules &rules;
	entt::entity ship;
	std::string shipId;
	Actor owner;

	// Its blockage before this step's retry, so that blocking again for the same reason keeps the step
	// it first blocked at.
	World::Blockage was{World::Blockage::None};
	std::uint64_t wasSince{0};
	mutable std::optional<World::Markets> markets{};
	mutable Cruises cruises{};


	entt::registry &Registry() const
	{
		return world.Registry();
	}


	World::Job &Job() const
	{
		return Registry().get<World::Job>(ship);
	}


	const World::Policy &Policy() const
	{
		return Registry().get<const World::Policy>(ship);
	}


	// What holds the job back: the world's own traders' handicap or a player's (L76).
	const Rules::Handicap &Handicap() const
	{
		return Policy().worldTrader ? rules.world : rules.players;
	}


	// The thrust the job's legs fly: its policy's own, or the one chosen with its trade.
	std::uint32_t Thrust() const
	{
		return Policy().thrustBps != 0 ? Policy().thrustBps : Job().thrustBps;
	}


	// What the route from where the ship is comes to at the thrust, with that many tonnes of lot, its
	// seconds with the job's wait at each docking (L76).
	Route Priced(
	    const std::vector<Leg> &legs, std::uint32_t thrustBps, double lotTonnes, bool whole = true,
	    bool pelletsBought = true) const
	{
		Route route = ::Manifest::Policy::Priced(
		    Registry(), rules.identities, rules.content, ship, Markets(), world.Clock().Now(), legs,
		    thrustBps, lotTonnes, cruises, whole, pelletsBought);
		route.seconds += static_cast<double>(std::ranges::count_if(legs, &Leg::docks)) *
		                 static_cast<double>(Handicap().dockedSteps) * world.FixedStep();
		return route;
	}


	std::vector<Leg> Legs(
	    std::string_view sourceId, std::string_view destinationId,
	    std::optional<std::int64_t> fine = {}) const
	{
		return ::Manifest::Policy::Legs(
		    Registry(), rules.identities, rules.content, ship, sourceId, destinationId, fine);
	}


	const World::Ship &Record() const
	{
		return Registry().get<const World::Ship>(ship);
	}


	// What its owner knows of the markets, as they stand when the job first looks this step.
	const World::Markets &Markets() const
	{
		if (!markets)
			markets = World::MarketsFor(Registry(), rules.identities, owner.id, world.Clock().Step());
		return *markets;
	}


	std::int64_t Balance() const
	{
		return Registry()
		    .get<const World::Account>(
		        rules.identities.Require(Kind::CompanyAccount, Record().companyId))
		    .balance;
	}


	// The company's totes of the item available at the venue.
	std::uint64_t Available(const std::string &venueId, const std::string &itemId) const
	{
		const World::Stock &stock = Registry().get<const World::Stock>(
		    rules.identities.Require(Kind::Company, Record().companyId));
		const World::Holding *pHolding = World::Find(stock.holdings, venueId, itemId);
		return pHolding == nullptr ? 0 : pHolding->available;
	}


	// The hold's room for a cargo in litres, less what the magazine's next refuel needs.
	std::uint64_t FreeLitres() const
	{
		const std::uint64_t free = rules.identities.FreeLitres(Registry(), ship);
		return free - std::min(
		                  free, RefuelTotes(Registry(), rules.identities, rules.content, ship) *
		                            Core::kLitresPerTote);
	}


	// The totes of the item, or its cases, that room is.
	std::uint64_t FreeHold(const std::string &itemId) const
	{
		return FreeLitres() / rules.identities.LitresPerTote(itemId);
	}


	// Whether the job is waiting where a player would stop to think (World::Job's waitUntil).
	bool Waiting() const
	{
		return world.Clock().Step() < Job().waitUntil;
	}


	// The job paused for so many steps from now, if any.
	void Pause(std::uint64_t steps) const
	{
		if (steps != 0)
			Job().waitUntil = world.Clock().Step() + steps;
	}


	// The burn a journey asks: 1 g, or the drive's sustained acceleration below it.
	std::uint32_t MilliG() const
	{
		const auto authored = rules.content.drives.find(Content::RegistryName(Record().hullId));
		const auto *pDrive = Registry().try_get<const Manifest::Space::CruiseDrive>(ship);
		const std::optional<Jettison::Transit::MotionProfile> mode =
		    authored != rules.content.drives.end() && authored->second.profile
		        ? authored->second.profile
		        : (pDrive ? pDrive->profile : std::nullopt);
		return mode ? std::min(Travel::kMilliGPerG, Travel::MostMilliG(*mode)) : Travel::kMilliGPerG;
	}


	// Whether the ship would dock at the venue with nothing aboard that is contraband there (L120), as
	// a policy never does; and where it is docked it is past the search.
	bool Lawful(const std::string &venueId) const
	{
		return Record().dockedAt == venueId ||
		       Travel::ContrabandAboard(
		           Registry(), rules.identities, rules.content, ship, venueId, world.Clock().Step())
		           .Empty();
	}


	// Whether the good is banned at the venue: no policy buys or sells one there.
	bool Banned(const std::string &venueId, const std::string &itemId) const
	{
		const Content::VenueDefinition *pVenue = Content::FindVenue(rules.content, venueId);
		return pVenue != nullptr && World::Banned(Registry(), rules.identities, *pVenue, itemId);
	}


	// Whether a pad of the venue takes the ship's hull (Content::PadFits), and the venue admits its
	// company (World::Admits).
	bool Welcomes(const std::string &venueId) const
	{
		return Content::PadFits(rules.content, venueId, Record().hullId) &&
		       World::Admits(Registry(), rules.identities, rules.content, venueId, ship);
	}


	// Whether a job may fly there: it routes round a private port that denies it (L04), and one where
	// something aboard is contraband.
	bool Fits(const std::string &venueId) const
	{
		return Welcomes(venueId) && Lawful(venueId);
	}


	// Whether policies trade the item: the scenario's, needing no licence.
	bool Trades(const std::string &itemId) const
	{
		return std::ranges::find(rules.items, itemId, &Rules::Item::itemId) != rules.items.end();
	}


	const Rules::Item &Item(const std::string &itemId) const
	{
		const auto item = std::ranges::find(rules.items, itemId, &Rules::Item::itemId);
		JETTISON_VERIFY(item != rules.items.end());
		return *item;
	}


	// What the venue's warehouse charges its company to take or give the totes of the item (L49).
	std::int64_t Handling(
	    const std::string &venueId, const std::string &itemId, std::uint64_t totes) const
	{
		return World::ChargeOf(
		    Item(itemId).worthPerTote * static_cast<double>(totes),
		    World::HandlingBps(Registry(), rules.identities, venueId, Record().companyId));
	}


	double UnitsPerTote(const std::string &itemId) const
	{
		return Item(itemId).unitsPerTote;
	}


	template <typename T>
	Result Act(std::string_view command, std::uint32_t version, const T &payload) const
	{
		return rules.requests.Act(world, owner, command, version, payload);
	}


	// Cancels what is left of the orders the job placed at the venue, the world's own (request 0).
	void CancelRest(const std::string &venueId, const std::string &itemId) const
	{
		std::vector<std::string> rest;
		for (const auto [entity, identity, order] :
		     Registry().view<const World::Identity, const World::Order>().each())
			if (order.ownerKind == Kind::Company && order.ownerId == Record().companyId &&
			    order.venueId == venueId && order.itemId == itemId && order.request == 0)
				rest.push_back(identity.id);
		for (const std::string &orderId : rest)
			JETTISON_VERIFY(
			    Act(Trade::kCancel, Trade::kVersion, Trade::Cancel{orderId}) == Result::Succeeded);
	}


	// Blocks the job until the steps from now are over, or with none given the next economic turn.
	void Block(World::Blockage blockage, std::uint64_t steps = 0) const
	{
		World::Job &job = Job();
		const std::uint64_t now = world.Clock().Step();
		job.phase = Phase::Blocked;
		job.blockedSince = blockage == was ? wasSince : now;
		job.blockage = blockage;

		// A turn's last step, after the brokers' requote; never this one.
		const std::uint64_t after = now + std::max<std::uint64_t>(steps, 1);
		job.retry = World::LastStepOf(after, rules.turnSteps);
	}


	// Whether the rest of the job's route earns more an hour with its next journey, the legs' first,
	// an override than as the legs fly it (D-140), the job estimated to make so much flying those: its
	// tanks can fly it, the account can pay its charges, the fine among them, and it still makes the
	// target, which its sale is held to.
	bool Overriding(
	    const std::vector<Leg> &legs, const std::vector<Leg> &lit, std::int64_t estimate) const
	{
		const Route crossing = Priced(legs, Thrust(), 0.0);
		const Route overriding = Priced(lit, Thrust(), 0.0);
		const auto *pArrears = Registry().try_get<const World::Arrears>(ship);
		const std::int64_t left = SaturatingAdd(estimate, crossing.charges - overriding.charges);
		return overriding.fuelled &&
		       Balance() >= SaturatingAdd(overriding.charges, pArrears ? pArrears->owed : 0) &&
		       left > Policy().targetProfit &&
		       static_cast<double>(left) * crossing.seconds >
		           static_cast<double>(estimate) * overriding.seconds;
	}


	// Starts the ship's journey to the venue, an override where that earns more of a job estimated to
	// make so much (Overriding), its docking fee, tolls and fine charges of the lot aboard; blocked
	// when the journey is refused, the ship's air would not last the way (D-209), or something aboard
	// is contraband there.
	void Go(const std::string &venueId, Phase phase, std::int64_t estimate) const
	{
		// To its source, the rest of the route goes on to its destination, unless that is the same.
		const std::string via =
		    phase == Phase::ToSource && Job().destinationId != venueId ? venueId : std::string{};
		const std::string to = via.empty() ? venueId : Job().destinationId;
		std::vector<Leg> legs = Legs(via, to);
		if (!Lawful(venueId) || !Priced(legs, Thrust(), 0.0).airLasts)
			return Block(World::Blockage::Refused);
		const auto sent = [&](bool override)
		{
			return Act(Travel::kTravel, Travel::kVersion,
			           Travel::Travel{shipId, venueId, Thrust(), MilliG(), override}) ==
			       Result::Succeeded;
		};
		bool overridden = false;
		if (const std::optional<std::int64_t> fine =
		        Travel::OverrideFine(world, rules.identities, rules.content, ship, venueId))
			if (std::vector<Leg> lit = Legs(via, to, fine);
			    Overriding(legs, lit, estimate) && sent(true))
			{
				overridden = true;
				legs = std::move(lit);
			}
		if (!overridden && !sent(false))
			return Block(World::Blockage::Refused);
		// Refuelling as it left can have opened the lot's last tote for the magazine (LeaveLot), so a
		// job with no lot left chooses again once the journey it started ends.
		World::Job &job = Job();
		if (phase == Phase::ToDestination && job.totes == 0)
			return;
		std::int64_t fees = 0;
		for (const Leg &leg : legs)
			fees = SaturatingAdd(fees, job.totes > 0 ? leg.fee : 0);
		job.charges = SaturatingAdd(job.charges, fees);
		job.phase = phase;
	}
};


// A trade a job may make: its item, from the source to the destination, the totes, what it is
// estimated to make after charges, the limit its buy walks the asks to, and the thrust it flies.
struct Deal
{
	std::string itemId;
	std::string sourceId;
	std::string destinationId;
	std::uint64_t totes{0};
	std::int64_t estimate{0};
	std::int64_t limit{0};
	std::uint32_t thrustBps{World::kFullThrustBps};

	// What the totes are estimated to cost.
	std::int64_t cost{0};
};


// The least share of its cost the policy lets a trade make (D-135).
double LeastMargin(const Context &context)
{
	return context.Policy().leastMarginBps / static_cast<double>(Core::kWholeBps);
}


// Whether the trade makes more than the policy's target, and the margin, a share, of what it costs.
bool Makes(const Context &context, const Deal &trade, double margin)
{
	return trade.estimate > context.Policy().targetProfit &&
	       static_cast<double>(trade.estimate) >= margin * static_cast<double>(trade.cost);
}


// A route's charges with that many totes of the lot aboard, none where its tanks cannot fly it or its
// air does not last it.
using ChargesOf = std::function<std::optional<std::int64_t>(std::uint64_t totes)>;


std::uint64_t Totes(const std::vector<World::Level> &side)
{
	std::uint64_t totes = 0;
	for (const World::Level &level : side)
		totes += level.totes;
	return totes;
}


// What a side's levels, best first, come to for the totes, each level estimated as one fill: a buy's
// outlay or a sale's proceeds, and the price the last tote fills at. None past the levels' totes or
// for an amount the ledger cannot hold.
struct Walked
{
	std::int64_t total{0};
	std::int64_t limit{0};
};


std::optional<Walked> Walk(
    const std::vector<World::Level> &side, std::uint64_t totes, double units, int feeBps, bool buying)
{
	Walked walked;
	for (const World::Level &level : side)
	{
		if (totes == 0)
			break;
		const std::uint64_t taken = std::min(totes, level.totes);
		const double traded = units * static_cast<double>(taken);
		const std::optional<std::int64_t> each =
		    buying ? Outlay(level.price, traded, feeBps) : Proceeds(level.price, traded, feeBps);
		if (!each || *each > Core::kMaxCredits - walked.total)
			return std::nullopt;
		walked.total += *each;
		walked.limit = level.price;
		totes -= taken;
	}
	return totes == 0 ? std::optional{walked} : std::nullopt;
}


// The most from 1 to the highest at which it holds, by halving, so it must hold of every count below
// one it holds of, as fuel, cost and escrow do; none where it does not hold of 1.
template <typename Count>
std::optional<Count> Most(Count highest, const std::function<bool(Count)> &holds)
{
	if (highest < 1 || !holds(1))
		return std::nullopt;
	Count low = 1;
	Count high = highest;
	while (low < high)
	{
		const Count middle = low + ((high - low + 1) / 2);
		if (holds(middle))
			low = middle;
		else
			high = middle - 1;
	}
	return low;
}


// The thrust the ship flies the legs at with so many tonnes of lot: its policy's own, or full, or the
// most below it the tanks can fly. None where they cannot.
std::optional<std::uint32_t> ThrustFor(
    const Context &context, const std::vector<Leg> &legs, double tonnes)
{
	const auto fuelled = [&](std::uint32_t bps)
	{ return context.Priced(legs, bps, tonnes, false).fuelled; };
	const std::uint32_t fixed = context.Policy().thrustBps;
	const std::uint32_t most = fixed != 0 ? fixed : World::kFullThrustBps;
	if (fuelled(most))
		return most;
	return fixed != 0 ? std::nullopt : Most<std::uint32_t>(World::kFullThrustBps, fuelled);
}


// What a buy order of the totes at the limit holds in escrow (Trade::PerTote).
std::optional<std::int64_t> Escrow(std::int64_t limit, std::uint64_t totes, double units, int feeBps)
{
	const std::optional<std::int64_t> perTote = Trade::PerTote(limit, units, feeBps);
	if (!perTote || *perTote < 0 ||
	    (*perTote > 0 && totes > static_cast<std::uint64_t>(Core::kMaxCredits / *perTote)))
		return std::nullopt;
	return *perTote * static_cast<std::int64_t>(totes);
}


// The trade between a source's asks and a destination's bids, walking both (D-102): of the totes both
// sides hold, the hold's free totes and what the account covers after the charges with them aboard at
// the deepest ask's escrow, the count estimated to make the most, the fewest of equals, then
// its handicap's lotShare of it, rounded up. None for no totes, or none the tanks can fly.
std::optional<Deal> Estimate(
    const Context &context, const std::string &itemId, const World::Line &ask, const World::Line &bid,
    const ChargesOf &chargesOf, std::int64_t balance, std::uint64_t free)
{
	const std::optional<std::int64_t> unladen = chargesOf(0);
	if (!unladen || balance <= *unladen)
		return std::nullopt;
	const double units = context.UnitsPerTote(itemId);
	const int feeBps = context.rules.feeBps;
	std::uint64_t most = std::min({Totes(ask.asks), Totes(bid.bids), free});
	if (most > 0 && !chargesOf(most))
		most =
		    Most<std::uint64_t>(most, [&](std::uint64_t totes) { return chargesOf(totes).has_value(); })
		        .value_or(0);

	// Each tote further fills at a worse price on both sides, so the best count is at a level's edge
	// or a cap: what the hold, either side or the funds at a level's escrow allow, the lot's fuel
	// rising with its mass.
	std::vector<std::uint64_t> counts{free};
	std::uint64_t asked = 0;
	for (const World::Level &level : ask.asks)
	{
		counts.push_back(asked += level.totes);
		const std::optional<std::int64_t> perTote = Trade::PerTote(level.price, units, feeBps);
		if (!perTote || *perTote <= 0)
			continue;
		const auto covered = [&](std::int64_t charges)
		{ return static_cast<std::uint64_t>((balance - charges) / *perTote); };
		const std::uint64_t cap = covered(*unladen);
		counts.push_back(cap);
		if (const std::optional<std::int64_t> laden = chargesOf(std::min(cap, most));
		    laden && balance > *laden)
			counts.push_back(covered(*laden));
	}
	std::uint64_t bidden = 0;
	for (const World::Level &level : bid.bids)
		counts.push_back(bidden += level.totes);

	const auto deal = [&](std::uint64_t totes) -> std::optional<Deal>
	{
		const std::optional<std::int64_t> charges = totes > 0 ? chargesOf(totes) : std::nullopt;
		const std::optional<Walked> buy =
		    charges && balance > *charges ? Walk(ask.asks, totes, units, feeBps, true) : std::nullopt;
		const std::optional<Walked> sale =
		    buy ? Walk(bid.bids, totes, units, feeBps, false) : std::nullopt;
		const std::optional<std::int64_t> perTote =
		    sale ? Trade::PerTote(buy->limit, units, feeBps) : std::nullopt;
		if (!perTote || *perTote <= 0 ||
		    totes > static_cast<std::uint64_t>((balance - *charges) / *perTote))
			return std::nullopt;
		return Deal{itemId,
		            {},
		            {},
		            totes,
		            sale->total - buy->total - *charges,
		            buy->limit,
		            World::kFullThrustBps,
		            buy->total};
	};
	std::optional<Deal> best;
	for (const std::uint64_t count : counts)
	{
		const std::optional<Deal> each = deal(std::min(count, most));
		if (each && (!best || each->estimate > best->estimate ||
		             (each->estimate == best->estimate && each->totes < best->totes)))
			best = each;
	}

	// Less than the most that pays, as a player seldom buys exactly that (L76).
	const double share = context.Handicap().lotShare;
	if (best && share < 1.0)
		best = deal(static_cast<std::uint64_t>(std::ceil(static_cast<double>(best->totes) * share)));
	return best;
}


// What a sale must recover of the lot: its cost, its charges and the target, less the allowance it has
// left, and the whole without the allowance. Cutting its losses, nothing but the way there.
std::pair<std::int64_t, std::int64_t> Floor(const World::Job &job, const World::Policy &policy)
{
	const std::int64_t whole = SaturatingAdd(SaturatingAdd(job.cost, job.charges), policy.targetProfit);
	const std::int64_t left = std::max<std::int64_t>(0, policy.lossAllowance - job.allowanceSpent);
	const std::int64_t least = whole - left;
	return {job.cutLosses ? std::min<std::int64_t>(least, 0) : least, whole};
}


// What rounding can take of a fill, in half credits: a credit and a half, as SellLimit allows for.
constexpr std::int64_t kRoundingHalvesPerFill = 3;


// The limit a sale of the lot walks the bids to (D-102): the lowest bid level the sale can reach with
// what it sells to there recovering its share of the least, and never above the uniform limit at
// which every tote does. None where that is none.
std::optional<std::int64_t> WalkLimit(
    const World::Line *pBid, std::int64_t least, std::uint64_t totes, double units, int feeBps)
{
	std::optional<std::int64_t> limit = SellLimit(least, totes, units, feeBps);
	if (!limit || !pBid)
		return limit;
	std::uint64_t sold = 0;
	std::int64_t proceeds = 0;
	for (const World::Level &level : pBid->bids)
	{
		if (sold == totes)
			break;
		const std::uint64_t taken = std::min(totes - sold, level.totes);
		const std::optional<std::int64_t> each =
		    Proceeds(level.price, units * static_cast<double>(taken), feeBps);
		if (!each || *each > Core::kMaxCredits - proceeds)
			break;
		sold += taken;
		proceeds += *each;
		const auto fills = static_cast<std::int64_t>(std::min<std::uint64_t>(sold, Trade::kMaxFills));

		// In half credits, past the credits' range when the least is near its limit.
		if (level.price < *limit && 2 * static_cast<__int128>(proceeds) -
		                                    static_cast<__int128>(kRoundingHalvesPerFill) * fills >=
		                                2 * static_cast<__int128>(World::Share(least, sold, totes)))
			limit = level.price;
	}
	return limit;
}


// The item's bids at each of the venues, in their order, as a lot bought now should find them, none for
// a venue with no report of it (L76): what ships bought of it elsewhere over the reports' window is on
// its way, autopilot.volumeWeight of it, shared among the venues by how far each bids over the lowest
// ask, and has filled their best bids first.
std::vector<std::optional<World::Line>> ExpectedBids(const Context &context, const std::string &itemId)
{
	const std::vector<std::string> &venues = context.rules.venues;
	std::vector<const World::Line *> lines;
	lines.reserve(venues.size());
	std::uint64_t bought = 0;
	std::int64_t lowest = std::numeric_limits<std::int64_t>::max();
	for (const std::string &venueId : venues)
	{
		const World::Line *pLine = lines.emplace_back(LineOf(context.Markets(), venueId, itemId));
		if (!pLine)
			continue;
		bought += pLine->bought;
		if (!pLine->asks.empty())
			lowest = std::min(lowest, pLine->Ask());
	}
	const auto over = [lowest](const World::Line *pLine)
	{ return pLine && pLine->Bid() > lowest ? static_cast<double>(pLine->Bid() - lowest) : 0.0; };
	double whole = 0.0;
	for (const World::Line *pLine : lines)
		whole += over(pLine);

	std::vector<std::optional<World::Line>> expected(venues.size());
	for (std::size_t venue = 0; venue < venues.size(); ++venue)
	{
		const World::Line *pLine = lines[venue];
		if (!pLine)
			continue;
		std::vector<World::Level> &bids = expected[venue].emplace().bids;
		double arriving = whole > 0.0
		                      ? context.rules.content.tuning.autopilot.volumeWeight *
		                            static_cast<double>(bought - pLine->bought) * over(pLine) / whole
		                      : 0.0;
		for (const World::Level &level : pLine->bids)
		{
			const auto totes = static_cast<double>(level.totes);
			const double filled = std::floor(std::min(arriving, totes));
			arriving -= filled;
			if (filled < totes)
				bids.push_back({level.price, level.totes - static_cast<std::uint64_t>(filled)});
		}
	}
	return expected;
}


// A trade weighed at its best thrust: what it makes a second, and the seconds its route takes.
struct Weighed
{
	Deal deal;
	double rate{0.0};
	double seconds{0.0};
};


// The trade chosen, if any, and whether the policy's script failed on some it was asked about.
struct Choice
{
	std::optional<Deal> trade;
	bool scriptFailed{false};
};


// The most trades a script is asked about at once, those that make the most an hour: what bounds a
// step's work, each ship's script asked about each.
constexpr std::size_t kMostScored = 32;


// The value's share of the whole as a script is told it (TradeFacts).
std::uint32_t FactOf(double value, double whole)
{
	return whole > 0.0 ? static_cast<std::uint32_t>(
	                         std::clamp(value / whole, 0.0, 1.0) * static_cast<double>(kFullScore))
	                   : 0;
}


// Of the trades the job would draw one from, the one its policy's script scores highest (L39), none
// where it scores all 0: of equals the one that makes the most an hour, then the scenario's first.
Choice ChooseByScript(const Context &context, std::vector<Weighed> offered)
{
	std::ranges::stable_sort(offered, std::greater{}, &Weighed::rate);
	offered.erase(
	    offered.begin() + static_cast<std::ptrdiff_t>(std::min(offered.size(), kMostScored)),
	    offered.end());
	double mostProfit = 0.0;
	for (const Weighed &weighed : offered)
		mostProfit = std::max(mostProfit, static_cast<double>(weighed.deal.estimate));
	const double longSeconds = kLongDays * kSecondsPerDay;
	const auto age = [&](const std::string &venueId)
	{
		const std::uint64_t steps =
		    context.world.Clock().Step() - context.Markets().Find(venueId)->observed;
		return FactOf(static_cast<double>(steps) * context.world.FixedStep(), longSeconds);
	};
	const std::shared_ptr<TradeScripts> &pScripts = context.rules.pScripts;
	Choice choice;
	std::uint32_t best = 0;
	for (const Weighed &weighed : offered)
	{
		const Deal &deal = weighed.deal;
		const auto estimate = static_cast<double>(deal.estimate);
		const std::uint64_t litres = deal.totes * context.Item(deal.itemId).litresPerTote;
		const TradeFacts facts{
		    .rate = FactOf(weighed.rate, offered.front().rate),
		    .profit = FactOf(estimate, mostProfit),
		    .margin = FactOf(estimate, static_cast<double>(deal.cost)),
		    .load = FactOf(static_cast<double>(litres), static_cast<double>(context.FreeLitres())),
		    .duration = FactOf(weighed.seconds, longSeconds),
		    .sourceAge = age(deal.sourceId),
		    .destinationAge = age(deal.destinationId)};
		const std::optional<std::uint32_t> score =
		    pScripts ? pScripts->Score(context.Policy().script, facts) : std::nullopt;
		choice.scriptFailed |= !score;
		if (score.value_or(0) > best)
		{
			best = *score;
			choice.trade = deal;
		}
	}
	return choice;
}


// The best trade from the owner's reports above the target, into the bids it expects (ExpectedBids), of
// those making the first of autopilot.margins of their cost, else the next, else of the policy's own
// least (D-135): the most an hour, its estimate over its route's seconds, at the policy's thrust or,
// choosing, at the best of each of fuel.thrustSharesBps and the most the tanks can fly below one they
// cannot; then a source the ship is docked at, then the scenario's order of source, item, destination
// and thrust. With autopilot.goodTradeShare below 1, any trade making that share of the most an hour,
// drawn by the step and the ship: ships reading the same reports would otherwise all make for the same
// few totes (L76). A policy with a script has that choose among the same trades instead
// (ChooseByScript). A good as many ships on policies are already making for as its venue's
// haulersPerGood, or as it has totes, is left to them, but by a ship docked there.
Choice ChooseTrade(const Context &context)
{
	const World::Markets &reports = context.Markets();
	const World::Ship &record = context.Record();
	const std::int64_t balance = context.Balance();
	const std::uint64_t freeLitres = context.FreeLitres();
	const std::vector<std::string> &venues = context.rules.venues;
	const std::uint32_t fixed = context.Policy().thrustBps;
	const std::vector<std::uint32_t> listed =
	    fixed != 0 ? std::vector{fixed} : context.rules.content.tuning.fuel.thrustSharesBps;

	std::vector<bool> fits(venues.size());
	for (std::size_t venue = 0; venue < venues.size(); ++venue)
		fits[venue] = context.Fits(venues[venue]);

	// The venues the ship's tanks reach at some thrust a trade is weighed at, before a route on from
	// them is priced: every trade's first journey is to its source or, docked there, its destination.
	std::vector<bool> reached(venues.size());
	for (std::size_t venue = 0; venue < venues.size(); ++venue)
		if (fits[venue] && venues[venue] != record.dockedAt)
		{
			const std::vector<Leg> legs = context.Legs({}, venues[venue]);
			const auto fuelled = [&](std::uint32_t thrustBps)
			{ return context.Priced(legs, thrustBps, 0.0, false).fuelled; };
			reached[venue] = std::ranges::any_of(listed, fuelled) || (fixed == 0 && fuelled(1));
		}
	if (std::ranges::find(reached, true) == reached.end())
		return {};
	std::vector<std::vector<std::string>> bans(venues.size());
	for (std::size_t venue = 0; venue < venues.size(); ++venue)
		if (const Content::VenueDefinition *pVenue =
		        Content::FindVenue(context.rules.content, venues[venue]))
			bans[venue] = World::BannedAt(context.Registry(), context.rules.identities, *pVenue);
	const auto banned = [&bans](std::size_t venue, const std::string &itemId)
	{ return std::ranges::binary_search(bans[venue], itemId); };

	// A route between two venues with a pad the hull fits, its least seconds, at the most thrust, and
	// what it costs whatever the burn, its fees and tolls.
	struct Way
	{
		std::vector<Leg> legs;
		double seconds{0.0};
		std::int64_t fees{0};
	};
	std::map<std::pair<std::size_t, std::size_t>, Way> ways;
	const auto wayOf = [&](std::size_t source, std::size_t destination) -> const Way &
	{
		const auto [at, added] = ways.try_emplace({source, destination});
		if (added)
		{
			Way &way = at->second;
			way.legs = context.Legs(venues[source], venues[destination]);
			way.seconds =
			    context.Priced(way.legs, fixed != 0 ? fixed : World::kFullThrustBps, 0.0).seconds;
			for (const Leg &leg : way.legs)
				way.fees = SaturatingAdd(way.fees, leg.fee);
		}
		return at->second;
	};

	// A trade that might make something, in the scenario's order, and more an hour than it can make:
	// the best prices for all the totes there are and the account covers, over the least seconds.
	struct Candidate
	{
		std::size_t source{0};
		std::size_t destination{0};
		const Rules::Item *pItem{nullptr};
		const World::Line *pAsk{nullptr};
		const World::Line *pBid{nullptr};
		const Way *pWay{nullptr};
		double most{0.0};
	};

	// The ships already making for each good, by its venue and item.
	std::map<std::pair<std::string_view, std::string_view>, std::uint64_t> making;
	for (const auto &[ship, policy, job] :
	     context.Registry().view<const World::Policy, const World::Job>().each())
		if (ship != context.ship && policy.enabled && job.phase == Phase::ToSource)
			++making[{job.sourceId, job.itemId}];

	// Each item's, in the scenario's order.
	std::vector<std::vector<std::optional<World::Line>>> bids;
	bids.reserve(context.rules.items.size());
	for (const Rules::Item &item : context.rules.items)
		bids.push_back(ExpectedBids(context, item.itemId));

	// Past what rounding each fill to a credit can add.
	constexpr double kRounding = 16.0;
	std::vector<Candidate> candidates;
	for (std::size_t source = 0; source < venues.size(); ++source)
		for (std::size_t index = 0; index < context.rules.items.size(); ++index)
		{
			const Rules::Item &item = context.rules.items[index];
			const World::Line *pAsk = LineOf(reports, venues[source], item.itemId);
			if (!pAsk || pAsk->asks.empty() || !fits[source] || banned(source, item.itemId))
				continue;
			if (const auto others = making.find({venues[source], item.itemId});
			    others != making.end() && record.dockedAt != venues[source] &&
			    others->second >= std::min(context.rules.haulers[source], Totes(pAsk->asks)))
				continue;
			const std::uint64_t free = freeLitres / item.litresPerTote;
			const double units = context.UnitsPerTote(item.itemId);
			const double cost =
			    static_cast<double>(pAsk->Ask()) * units / static_cast<double>(Core::Decimal::kScale);
			for (std::size_t destination = 0; destination < venues.size(); ++destination)
			{
				const std::optional<World::Line> &expected = bids[index][destination];
				const World::Line *pBid = expected ? &*expected : nullptr;

				// No charge is below 0, so a bid no higher than the ask makes nothing.
				if (destination == source || !pBid || pBid->Bid() <= pAsk->Ask() ||
				    !fits[destination] || banned(destination, item.itemId) ||
				    !reached[venues[source] == record.dockedAt ? destination : source])
					continue;
				const auto totes =
				    static_cast<double>(std::min({Totes(pAsk->asks), Totes(pBid->bids), free}));
				const double covered = std::floor(static_cast<double>(balance) / cost) + 1.0;
				const double gain =
				    std::min(totes, covered) * (static_cast<double>(pBid->Bid() - pAsk->Ask()) * units /
				                                static_cast<double>(Core::Decimal::kScale));
				if (gain + kRounding <= static_cast<double>(context.Policy().targetProfit))
					continue;
				const Way &way = wayOf(source, destination);
				const double profit = gain + kRounding - static_cast<double>(way.fees);
				if (profit > static_cast<double>(context.Policy().targetProfit))
					candidates.push_back(
					    {source, destination, &item, pAsk, pBid, &way, profit / way.seconds});
			}
		}

	// A candidate's trade at its best thrust, the first listed of two alike.
	const auto weigh = [&](const Candidate &candidate, double margin)
	{
		std::optional<Weighed> best;
		const Rules::Item &item = *candidate.pItem;
		const std::uint64_t free = freeLitres / item.litresPerTote;
		const std::string &sourceId = venues[candidate.source];
		const std::string &destinationId = venues[candidate.destination];
		const auto priced = [&](std::uint32_t thrustBps, std::uint64_t totes)
		{
			return context.Priced(
			    candidate.pWay->legs, thrustBps, static_cast<double>(totes) * item.tonnesPerTote,
			    false);
		};
		std::vector<std::uint32_t> thrusts = listed;
		const std::uint64_t most =
		    std::min({Totes(candidate.pAsk->asks), Totes(candidate.pBid->bids), free});
		if (fixed == 0 &&
		    std::ranges::any_of(listed, [&](std::uint32_t bps) { return !priced(bps, most).fuelled; }))
			if (const std::optional<std::uint32_t> thrust = Most<std::uint32_t>(
			        World::kFullThrustBps,
			        [&](std::uint32_t bps) { return priced(bps, most).fuelled; });
			    thrust && std::ranges::find(thrusts, *thrust) == thrusts.end())
				thrusts.push_back(*thrust);
		for (const std::uint32_t thrustBps : thrusts)
		{
			const ChargesOf chargesOf = [&](std::uint64_t totes)
			{
				const Route route = priced(thrustBps, totes);
				return route.fuelled && route.airLasts
				           ? std::optional{SaturatingAdd(
				                 route.charges,
				                 context.Handling(sourceId, item.itemId, totes) +
				                     context.Handling(destinationId, item.itemId, totes))}
				           : std::nullopt;
			};
			std::optional<Deal> trade = Estimate(
			    context, item.itemId, *candidate.pAsk, *candidate.pBid, chargesOf, balance, free);
			if (!trade || !Makes(context, *trade, margin))
				continue;
			const double seconds = priced(thrustBps, 0).seconds;
			const double rate = static_cast<double>(trade->estimate) / seconds;
			if (best && rate <= best->rate)
				continue;
			trade->sourceId = sourceId;
			trade->destinationId = destinationId;
			trade->thrustBps = thrustBps;
			best = Weighed{*std::move(trade), rate, seconds};
		}
		return best;
	};

	// Those making the margin of their cost: the likeliest weighed first, for a rate to beat, then
	// every one that could make the good share of it in the scenario's order, so the choice is the one
	// weighing them all makes: a small share of them. No charge is below 0, so none makes more of its
	// cost than its best bid is over its best ask.
	const double share = context.rules.content.tuning.autopilot.goodTradeShare;
	const auto goodAt = [&](double margin)
	{
		std::vector<const Candidate *> could;
		for (const Candidate &candidate : candidates)
			if (static_cast<double>(candidate.pBid->Bid() - candidate.pAsk->Ask()) >=
			    margin * static_cast<double>(candidate.pAsk->Ask()))
				could.push_back(&candidate);
		std::vector<const Candidate *> likeliest = could;
		std::ranges::stable_sort(likeliest, std::greater{}, &Candidate::most);
		double bestRate = 0.0;
		for (auto at = likeliest.begin(); at != likeliest.end() && bestRate == 0.0; ++at)
			if (const std::optional<Weighed> weighed = weigh(**at, margin))
				bestRate = weighed->rate;
		std::vector<Weighed> good;
		for (const Candidate *pCandidate : could)
			if (bestRate > 0.0 && pCandidate->most >= share * bestRate)
				if (std::optional<Weighed> weighed = weigh(*pCandidate, margin))
				{
					bestRate = std::max(bestRate, weighed->rate);
					good.push_back(*std::move(weighed));
				}
		std::erase_if(good, [&](const Weighed &weighed) { return weighed.rate < share * bestRate; });
		return good;
	};
	std::vector<Weighed> good;
	const double least = LeastMargin(context);
	for (const double margin : context.rules.content.tuning.autopilot.margins)
		if (good.empty() && margin > least)
			good = goodAt(margin);
	if (good.empty())
		good = goodAt(least);
	if (good.empty())
		return {};
	if (!context.Policy().script.empty())
		return ChooseByScript(context, std::move(good));
	if (share < 1.0)
	{
		auto random = Jettison::Math::Random::FromKeys(
		    context.world.Clock().Step(), entt::to_integral(context.ship));
		const auto last = static_cast<std::int32_t>(good.size()) - 1;
		return {std::move(good[static_cast<std::size_t>(random.Range(0, last))].deal)};
	}
	const auto docked = std::ranges::find_if(
	    good, [&](const Weighed &weighed) { return weighed.deal.sourceId == record.dockedAt; });
	return {std::move((docked == good.end() ? good.begin() : docked)->deal)};
}


// A venue to sell the lot aboard at, and what that is estimated to make of all the lot cost.
struct Sale
{
	std::string venueId;
	std::int64_t estimate{0};
};


// Where the lot aboard sells best from the owner's reports: a bid at least the lot's sell limit there,
// its docking fee in the floor, the most an hour net of the fee, a trip no shorter than a leg's
// allowance, then the venue the ship is docked at, then the scenario's order.
std::optional<Sale> ChooseDestination(const Context &context)
{
	const World::Job &job = context.Job();
	const World::Ship &record = context.Record();
	const double units = context.UnitsPerTote(job.itemId);
	std::optional<Sale> best;
	double bestRate = 0.0;
	for (const std::string &venueId : context.rules.venues)
	{
		const World::Line *pBid = LineOf(context.Markets(), venueId, job.itemId);
		if (!pBid || pBid->bids.empty() || !context.Fits(venueId))
			continue;
		const Route route = context.Priced(context.Legs({}, venueId), context.Thrust(), 0.0, false);
		if (!route.fuelled || !route.airLasts)
			continue;
		const std::int64_t charges =
		    SaturatingAdd(route.charges, context.Handling(venueId, job.itemId, job.totes));
		const std::optional<std::int64_t> limit = WalkLimit(
		    pBid, SaturatingAdd(Floor(job, context.Policy()).first, charges), job.totes, units,
		    context.rules.feeBps);
		if (!limit || pBid->Bid() < *limit)
			continue;

		// The bids at the limit or above, as far as the lot goes.
		std::uint64_t sellable = 0;
		for (const World::Level &level : pBid->bids)
			sellable += level.price >= *limit ? level.totes : 0;
		const std::optional<Walked> sale =
		    Walk(pBid->bids, std::min(sellable, job.totes), units, context.rules.feeBps, false);
		if (!sale)
			continue;
		const double rate =
		    static_cast<double>(sale->total - charges) /
		    std::max(route.seconds, context.rules.content.tuning.fuel.legAllowanceSeconds);
		if (best && (rate < bestRate || (rate == bestRate && (record.dockedAt != venueId ||
		                                                      record.dockedAt == best->venueId))))
			continue;
		best =
		    Sale{venueId, SaturatingAdd(sale->total - charges, -SaturatingAdd(job.cost, job.charges))};
		bestRate = rate;
	}
	return best;
}


// The job's tender while it is its company's contract, awarded and its delivery still open; none
// otherwise.
const World::Tender *Contracted(const Context &context)
{
	const entt::entity entity = context.rules.identities.Find(Kind::Tender, context.Job().tenderId);
	const auto *pTender =
	    entity == entt::null ? nullptr : context.Registry().try_get<const World::Tender>(entity);
	if (pTender == nullptr || pTender->state != World::TenderState::Awarded ||
	    pTender->companyId != context.Record().companyId ||
	    context.world.Clock().Step() >= pTender->deliveryClose)
		return nullptr;
	return pTender;
}


// The least-cost way to supply a tender: the source its totes are bought at, what they and the route
// cost, what the account must hold for it, the totes' escrow being more than they cost, the route's
// thrust and its seconds.
struct Supply
{
	std::string sourceId;
	std::int64_t spent{0};
	std::int64_t needed{0};
	std::uint32_t thrustBps{World::kFullThrustBps};
	double seconds{0.0};
};


// The source of the owner's reports whose asks hold the totes, walked, at the least with the charges of
// the route from where the ship is through it to the venue, fuelled with them aboard, at the policy's
// thrust or else full, or the most below it the tanks can fly, and no longer than the seconds, of those
// that will do; the first in the scenario's order of those alike. None for an item no policy trades.
std::optional<Supply> SupplyOf(
    const Context &context, const World::Tender &tender, std::uint64_t totes, double seconds,
    const std::function<bool(const Supply &)> &willDo)
{
	if (!context.Fits(tender.venueId) ||
	    std::ranges::find(context.rules.items, tender.itemId, &Rules::Item::itemId) ==
	        context.rules.items.end())
		return std::nullopt;
	const Rules::Item &item = context.Item(tender.itemId);
	std::optional<Supply> best;
	for (const std::string &sourceId : context.rules.venues)
	{
		const World::Line *pAsk = context.Fits(sourceId) && !context.Banned(sourceId, tender.itemId)
		                              ? LineOf(context.Markets(), sourceId, tender.itemId)
		                              : nullptr;
		const std::optional<Walked> buy =
		    pAsk ? Walk(pAsk->asks, totes, item.unitsPerTote, context.rules.feeBps, true)
		         : std::nullopt;
		if (!buy || (best && buy->total >= best->spent))
			continue;

		const std::optional<std::int64_t> escrow =
		    Escrow(buy->limit, totes, item.unitsPerTote, context.rules.feeBps);
		if (!escrow)
			continue;

		// Bought at the venue itself, the one leg is there from where the ship is, without them.
		const double tonnes =
		    sourceId == tender.venueId ? 0.0 : static_cast<double>(totes) * item.tonnesPerTote;
		const std::vector<Leg> legs = sourceId == tender.venueId
		                                  ? context.Legs({}, tender.venueId)
		                                  : context.Legs(sourceId, tender.venueId);
		const std::optional<std::uint32_t> thrust = ThrustFor(context, legs, tonnes);
		if (!thrust)
			continue;
		const Route route = context.Priced(legs, *thrust, tonnes);
		const std::int64_t charges = SaturatingAdd(
		    route.charges, context.Handling(sourceId, tender.itemId, totes) +
		                       context.Handling(tender.venueId, tender.itemId, totes));
		const std::int64_t spent = SaturatingAdd(buy->total, charges);
		if (!route.airLasts || route.seconds > seconds || (best && spent >= best->spent))
			continue;
		const Supply each{sourceId, spent, SaturatingAdd(*escrow, charges), *thrust, route.seconds};
		if (willDo(each))
			best = each;
	}
	return best;
}


// The seconds from now to the step.
double SecondsTo(const Context &context, std::uint64_t step)
{
	const std::uint64_t now = context.world.Clock().Step();
	return static_cast<double>(step - std::min(step, now)) * context.world.FixedStep();
}


// Bids on a tender (D-101), the company's bids and contracts together fewer than its ships: one of the
// open tenders before their bid close, none its company has bid on, whose totes the hold takes and
// whose supply (SupplyOf) fits its delivery window, since a contract it could not deliver would
// default. Its total is the supply's cost and the profit, the target or a credit above the best trade's
// estimate, whichever is more, at most the budget, the account holding what it spends and its bond. The
// most budget left beyond the total, then the tender's ID; with autopilot.goodTradeShare below 1, any
// of them, drawn as a trade is, so that ships do not all bid on the one (L76). The job goes on trading
// meanwhile.
void BidOnTender(const Context &context, const std::optional<Deal> &trade)
{
	const entt::registry &registry = context.Registry();
	const std::string &companyId = context.Record().companyId;
	const std::uint64_t now = context.world.Clock().Step();
	std::size_t committed = 0;
	for (const auto [entity, bid] : registry.view<const World::Bid>().each())
		committed += bid.companyId == companyId ? 1 : 0;
	for (const auto [entity, tender] : registry.view<const World::Tender>().each())
		committed +=
		    tender.state == World::TenderState::Awarded && tender.companyId == companyId ? 1 : 0;
	std::size_t ships = 0;
	for (const auto [entity, ship] : registry.view<const World::Ship>().each())
		ships += ship.companyId == companyId ? 1 : 0;
	if (committed >= ships)
		return;

	struct Offer
	{
		std::string tenderId;
		std::int64_t total{0};
		std::int64_t headroom{0};
		std::int64_t influence{0};
	};
	std::vector<Offer> offers;
	const std::int64_t balance = context.Balance();
	const std::uint64_t freeLitres = context.FreeLitres();
	const std::int64_t profit =
	    std::max(context.Policy().targetProfit, trade ? SaturatingAdd(trade->estimate, 1) : 0);
	for (const auto [entity, identity, tender] :
	     registry.view<const World::Identity, const World::Tender>().each())
	{
		if (tender.state != World::TenderState::Open || now >= tender.bidClose ||
		    tender.totes > freeLitres / context.rules.identities.LitresPerTote(tender.itemId) ||
		    now < tender.published + context.Handicap().biddingSteps ||
		    context.rules.identities.Find(Kind::Bid, World::BidId(identity.id, companyId)) !=
		        entt::null)
			continue;

		// Only a government that can be swayed is paid (L02): an AI's with some corruption.
		const World::Region &region = registry.get<const World::Region>(
		    context.rules.identities.Require(Kind::Region, tender.regionId));
		const std::optional<std::string_view> director =
		    World::DirectorOf(registry, context.rules.identities, region);
		const std::int64_t influence =
		    director && director->empty() && region.corruption > 0.0 ? context.Policy().influence : 0;
		const std::optional<Supply> supply = SupplyOf(
		    context, tender, tender.totes, static_cast<double>(tender.deliveryDays) * kSecondsPerDay,
		    [&](const Supply &each)
		    {
			    const std::int64_t total = SaturatingAdd(each.spent, profit);
			    const std::int64_t bond =
			        Procurement::BondOf(context.rules.content.tuning.procurement, total);
			    return total <= tender.budget &&
			           SaturatingAdd(SaturatingAdd(each.needed, bond), influence) <= balance;
		    });
		if (!supply)
			continue;
		const std::int64_t total = SaturatingAdd(supply->spent, profit);
		offers.push_back({identity.id, total, tender.budget - total, influence});
	}
	if (offers.empty())
		return;
	std::ranges::sort(
	    offers, [](const Offer &left, const Offer &right)
	    { return std::tie(right.headroom, left.tenderId) < std::tie(left.headroom, right.tenderId); });
	std::size_t chosen = 0;
	if (context.rules.content.tuning.autopilot.goodTradeShare < 1.0)
	{
		auto random = Jettison::Math::Random::FromKeys(now, entt::to_integral(context.ship));
		chosen =
		    static_cast<std::size_t>(random.Range(0, static_cast<std::int32_t>(offers.size()) - 1));
	}
	(void)context.Act(
	    Procurement::kBid, Procurement::kVersion,
	    Procurement::Bid{
	        offers[chosen].tenderId, companyId, offers[chosen].total, 0, offers[chosen].influence});
}


// The job given a contract its company has won and no other ship of its works, the first by tender ID
// it can supply what is still owed of, as far as the hold goes, in time and within its account. Whether
// there was one.
bool TakeContract(const Context &context)
{
	const entt::registry &registry = context.Registry();
	const std::string &companyId = context.Record().companyId;
	std::vector<std::pair<std::string, const World::Tender *>> won;
	for (const auto [entity, identity, tender] :
	     registry.view<const World::Identity, const World::Tender>().each())
		if (tender.state == World::TenderState::Awarded && tender.companyId == companyId)
			won.emplace_back(identity.id, &tender);
	std::ranges::sort(won);
	for (const auto &[tenderId, pTender] : won)
	{
		bool worked = false;
		for (const auto [ship, job] : registry.view<const World::Job>().each())
			worked = worked || job.tenderId == tenderId;
		const std::uint64_t totes =
		    std::min(pTender->totes - pTender->delivered, context.FreeHold(pTender->itemId));
		if (worked || totes == 0)
			continue;
		const auto supplied = [&](std::uint64_t count, std::int64_t credits)
		{
			return SupplyOf(
			    context, *pTender, count, SecondsTo(context, pTender->deliveryClose),
			    [credits](const Supply &each) { return each.needed <= credits; });
		};
		std::optional<Supply> supply = supplied(totes, context.Balance());

		// Short of the escrow of them all, it buys what it can, and the rest with what that is paid.
		if (!supply && supplied(totes, Core::kMaxCredits))
			if (const std::optional<std::uint64_t> batch = Most<std::uint64_t>(
			        totes, [&](std::uint64_t count)
			        { return supplied(count, context.Balance()).has_value(); }))
				supply = supplied(*batch, context.Balance());
		if (!supply)
			continue;
		World::Job &job = context.Job();
		job.tenderId = tenderId;
		job.itemId = pTender->itemId;
		job.sourceId = supply->sourceId;
		job.destinationId = pTender->venueId;
		job.estimate = pTender->price - World::Owed(*pTender) - supply->spent;
		job.thrustBps = supply->thrustBps;
		return true;
	}
	return false;
}


// A decision of a choosing job with a contract: with its lot aboard, to its tender's venue to
// deliver, and without, to its source to buy what is still owed. A tender no longer its contract
// leaves the job a trade's, its lot aboard to sell. Whether it had a contract to work, and whether the
// job can go on at once.
std::pair<bool, bool> ChooseContract(const Context &context)
{
	World::Job &job = context.Job();
	if (job.tenderId.empty())
		return {false, false};
	if (Contracted(context) == nullptr)
	{
		job.tenderId.clear();
		return {false, false};
	}
	const std::string &docked = context.Record().dockedAt;
	const bool laden = job.totes > 0;
	const std::string &target = laden ? job.destinationId : job.sourceId;
	if (docked == target)
	{
		job.phase = laden ? Phase::Selling : Phase::Buying;
		return {true, true};
	}
	context.Go(target, laden ? Phase::ToDestination : Phase::ToSource, job.estimate);
	return {true, false};
}


// So many totes of the item bought where the ship is docked, at no more than the limit, the rest
// cancelled, and loaded. How many were bought.
std::uint64_t BuyAboard(
    const Context &context, const std::string &itemId, std::uint64_t totes, std::int64_t limit)
{
	const std::string venueId = context.Record().dockedAt;
	const std::uint64_t held = context.Available(venueId, itemId);
	(void)context.Act(
	    Trade::kPlace, Trade::kVersion, Trade::Place{venueId, itemId, World::Side::Buy, totes, limit});
	context.CancelRest(venueId, itemId);
	const std::uint64_t bought = context.Available(venueId, itemId) - held;
	if (bought > 0)
		(void)context.Act(
		    Company::kLoad, Company::kVersion, Company::Move{context.shipId, venueId, itemId, bought});

	// What it has just bought is off the asks its next trade is chosen from.
	context.markets.reset();
	return bought;
}


// Units of the item aboard the ship, what they lack bought at its venue's asks and loaded, as far as
// the venue, the hold and the account go.
void StockUp(const Context &context, const std::string &itemId, double units)
{
	const entt::registry &registry = context.Registry();
	const World::Ship &record = context.Record();
	const std::string venueId = record.dockedAt;
	const Core::ItemNode *pItem = Content::FindItem(context.rules.content, itemId);
	JETTISON_VERIFY(pItem != nullptr);
	const double perTote = Content::UnitsPerTote(*pItem);
	const double lacking =
	    units - World::Aboard(registry.get<const World::Cargo>(context.ship), itemId, perTote);
	const World::Line *pLine = Trade::MayBuy(
	                               registry, context.rules.identities, context.rules.content,
	                               record.companyId, venueId, itemId)
	                               ? LineOf(context.Markets(), venueId, itemId)
	                               : nullptr;
	if (!(lacking > 0.0) || !pLine)
		return;
	const std::uint64_t totes = std::min(
	    {static_cast<std::uint64_t>(std::ceil(lacking / perTote)), context.FreeHold(itemId),
	     Totes(pLine->asks)});
	const std::optional<Walked> buy = Walk(pLine->asks, totes, perTote, context.rules.feeBps, true);
	const std::optional<std::int64_t> escrow =
	    buy ? Escrow(buy->limit, totes, perTote, context.rules.feeBps) : std::nullopt;
	if (totes == 0 || !escrow || *escrow > context.Balance())
		return;
	(void)BuyAboard(context, itemId, totes, buy->limit);
}


// A docked ship's own air made good before its job chooses (D-209), through its owner's own commands
// (D-094): its tanks refilled once under kRestockShare of what they hold, and each cartridge under it
// replaced, from what is aboard and the venue's asks. Where the venue sells none, or its company cannot
// pay, it goes on with what it has, on trips that lasts (Route::airLasts).
void Restock(const Context &context)
{
	const entt::registry &registry = context.Registry();
	const Content::ContentSet &content = context.rules.content;
	const Content::LifeSupportTuning &tuning = content.tuning.lifeSupport;
	const World::Ship &record = context.Record();
	const auto *pLifeSupport = registry.try_get<const World::LifeSupport>(context.ship);
	const Content::ShipClassSpec *pHull = Content::FindHull(content, record.hullId);
	if (record.dockedAt.empty() || !pLifeSupport || !pHull || pHull->occupants.value_or(0) == 0)
		return;
	const auto *pSystems = registry.try_get<const World::Systems>(context.ship);
	const std::vector<double> tanks = World::OxygenTanks(
	    content, *pHull,
	    pSystems ? std::span<const World::Fitting>{pSystems->fitted}
	             : std::span<const World::Fitting>{});
	const double most = std::accumulate(tanks.begin(), tanks.end(), 0.0);
	const double oxygen = std::accumulate(pLifeSupport->tanks.begin(), pLifeSupport->tanks.end(), 0.0);
	const Company::Service service{context.shipId};
	if (oxygen < most * kRestockShare)
	{
		StockUp(context, tuning.oxygenItemId, most - oxygen);
		(void)context.Act(Company::kRefill, Company::kVersion, service);
	}
	const auto worn = std::ranges::count_if(
	    pLifeSupport->cartridges,
	    [&](double left) { return left < tuning.cartridgeOccupantDays * kRestockShare; });
	if (worn == 0)
		return;
	StockUp(context, tuning.cartridgeItemId, static_cast<double>(worn));
	for (std::ptrdiff_t each = 0; each < worn; ++each)
		if (context.Act(Company::kReplace, Company::kVersion, service) != Result::Succeeded)
			return;
}


// Why the ship may not go to the station of a route's stop, None where it may or is there: it is gone,
// or does not take the ship (NoWay), or something aboard is contraband there.
World::Blockage Barred(const Context &context, const std::string &venueId)
{
	if (context.Record().dockedAt == venueId)
		return World::Blockage::None;
	if (Travel::StationOf(context.Registry(), context.rules.content, venueId) == entt::null ||
	    !context.Welcomes(venueId))
		return World::Blockage::NoWay;
	return context.Lawful(venueId) ? World::Blockage::None : World::Blockage::Contraband;
}


// The way from where the ship is by the route's stop and on from there, to the next stop elsewhere it
// may go to, else back to where it is docked; to the stop alone with nowhere to go on to.
std::vector<Leg> WayOn(const Context &context, const World::StandingRoute &route, std::size_t at)
{
	const std::string &here = route.stops[at].venueId;
	for (std::size_t on = 1; on < route.stops.size(); ++on)
	{
		const std::string &venueId = route.stops[(at + on) % route.stops.size()].venueId;
		if (venueId == here || Barred(context, venueId) != World::Blockage::None)
			continue;
		std::vector<Leg> legs = context.Legs(here, venueId);
		if (std::ranges::all_of(legs, &Leg::reachable))
			return legs;
	}
	const std::string &docked = context.Record().dockedAt;
	return docked.empty() || docked == here ? context.Legs({}, here) : context.Legs(here, docked);
}


// Sets out for the route's next stop at a thrust its tanks can also fly on from there at, with what it
// buys there aboard, so that a stop that sells no fuel does not strand it; from space, where it must
// go somewhere, the stop alone will do. Why it cannot, None once it has set out or its journey was
// refused and the job is blocked.
World::Blockage FlyTo(const Context &context, const World::StandingRoute &route)
{
	const std::string venueId = route.stops[route.next].venueId;
	const std::vector<Leg> way = context.Legs({}, venueId);
	if (!std::ranges::all_of(way, &Leg::reachable))
		return World::Blockage::NoWay;
	double tonnes = 0.0;
	for (std::size_t at = route.next; at < route.stops.size() && route.stops[at].venueId == venueId;
	     ++at)
		if (const World::RouteStop &stop = route.stops[at];
		    stop.side == World::Side::Buy && context.Trades(stop.itemId))
			tonnes += static_cast<double>(std::min(stop.totes, context.FreeHold(stop.itemId))) *
			          context.Item(stop.itemId).tonnesPerTote;
	const std::optional<std::uint32_t> thrust =
	    context.Record().dockedAt.empty()
	        ? ThrustFor(context, way, 0.0)
	        : ThrustFor(context, WayOn(context, route, route.next), tonnes);
	if (!thrust)
		return World::Blockage::NoFuel;
	const Route there = context.Priced(way, *thrust, 0.0);
	if (!there.airLasts)
		return World::Blockage::NoAir;
	const auto *pArrears = context.Registry().try_get<const World::Arrears>(context.ship);
	if (context.Balance() < SaturatingAdd(there.charges, pArrears ? pArrears->owed : 0))
		return World::Blockage::NoFunds;
	World::Job &job = context.Job();
	job.destinationId = venueId;
	job.thrustBps = *thrust;
	context.Go(venueId, Phase::ToStop, 0);
	return World::Blockage::None;
}


// The totes of the item aboard, sealed.
std::uint64_t TotesAboard(const Context &context, const std::string &itemId)
{
	const World::Cargo &cargo = context.Registry().get<const World::Cargo>(context.ship);
	const auto lot = std::ranges::find(cargo.lots, itemId, &World::Lot::itemId);
	return lot == cargo.lots.end() ? 0 : lot->totes;
}


// The totes a side of a book holds at the price or better.
std::uint64_t TotesWithin(const std::vector<World::Level> &levels, World::Side side, std::int64_t price)
{
	std::uint64_t totes = 0;
	for (const World::Level &level : levels)
		if (side == World::Side::Buy ? level.price <= price : level.price >= price)
			totes += level.totes;
	return totes;
}


// Docked at a stop that buys, its handicap's lotShare of what is asked at the stop's price or less, up
// to the totes it wants aboard, the hold's room and what the account covers with the way on kept back.
// None of a good the route sells only where the ship may not take it. Whether any was bought.
bool BuyAtStop(const Context &context, const World::StandingRoute &route)
{
	const World::RouteStop stop = route.stops[route.next];
	const auto sells = [&](const World::RouteStop &each)
	{ return each.side == World::Side::Sell && each.itemId == stop.itemId; };
	if (!context.Trades(stop.itemId) || context.Banned(stop.venueId, stop.itemId) ||
	    (std::ranges::any_of(route.stops, sells) &&
	     std::ranges::none_of(
	         route.stops,
	         [&](const World::RouteStop &each)
	         {
		         return sells(each) && !context.Banned(each.venueId, each.itemId) &&
		                Barred(context, each.venueId) != World::Blockage::NoWay;
	         })))
		return false;
	const World::Line *pLine = LineOf(context.Markets(), stop.venueId, stop.itemId);
	const auto offered = static_cast<std::uint64_t>(std::ceil(
	    static_cast<double>(pLine ? TotesWithin(pLine->asks, stop.side, stop.price) : 0) *
	    context.Handicap().lotShare));
	const std::uint64_t aboard = TotesAboard(context, stop.itemId);
	const std::uint64_t most =
	    std::min({offered, stop.totes - std::min(stop.totes, aboard), context.FreeHold(stop.itemId)});
	if (most == 0)
		return false;

	const Rules::Item &item = context.Item(stop.itemId);
	const std::vector<Leg> on = WayOn(context, route, route.next);
	const auto walked = [&](std::uint64_t totes)
	{ return Walk(pLine->asks, totes, item.unitsPerTote, context.rules.feeBps, true); };
	const std::optional<std::uint64_t> totes = Most<std::uint64_t>(
	    most,
	    [&](std::uint64_t count)
	    {
		    const std::optional<Walked> buy = walked(count);
		    const std::optional<std::int64_t> escrow =
		        buy ? Escrow(buy->limit, count, item.unitsPerTote, context.rules.feeBps) : std::nullopt;
		    const double tonnes = static_cast<double>(count) * item.tonnesPerTote;
		    const std::optional<std::uint32_t> thrust =
		        escrow ? ThrustFor(context, on, tonnes) : std::nullopt;
		    return thrust && SaturatingAdd(
		                         *escrow, context.Priced(on, *thrust, tonnes).charges +
		                                      context.Handling(stop.venueId, stop.itemId, count)) <=
		                         context.Balance();
	    });
	return totes && BuyAboard(context, stop.itemId, *totes, walked(*totes)->limit) > 0;
}


// Docked at a stop that sells, what of the good aboard the bids at the stop's price or more take, the
// rest kept aboard. Whether any was sold; the job is blocked where the station would not store it.
bool SellAtStop(const Context &context, const World::RouteStop &stop)
{
	const World::Line *pLine = LineOf(context.Markets(), stop.venueId, stop.itemId);
	const std::uint64_t totes = std::min(
	    pLine ? TotesWithin(pLine->bids, stop.side, stop.price) : 0, TotesAboard(context, stop.itemId));
	if (totes == 0 || context.Banned(stop.venueId, stop.itemId))
		return false;
	const auto move = [&](std::string_view command, std::uint64_t count)
	{
		return context.Act(
		           command, Company::kVersion,
		           Company::Move{context.shipId, stop.venueId, stop.itemId, count}) ==
		       Result::Succeeded;
	};
	if (!move(Company::kUnload, totes))
	{
		context.Block(World::Blockage::Refused);
		return false;
	}
	const std::uint64_t held = context.Available(stop.venueId, stop.itemId);
	(void)context.Act(
	    Trade::kPlace, Trade::kVersion,
	    Trade::Place{stop.venueId, stop.itemId, World::Side::Sell, totes, stop.price});
	context.CancelRest(stop.venueId, stop.itemId);
	context.markets.reset();
	const std::uint64_t sold = held - context.Available(stop.venueId, stop.itemId);
	if (sold < totes && !move(Company::kLoad, totes - sold))
		context.Block(World::Blockage::Refused);
	return sold > 0;
}


// The route's next stop, this one having traded or not.
void PassStop(World::StandingRoute &route, bool traded)
{
	route.next = static_cast<std::uint32_t>((route.next + 1) % route.stops.size());
	route.idle = traded ? 0 : route.idle + 1;
}


// A decision of a ship on a standing route (docs/policies.md, "Standing routes"): the trade of the stop
// it is at, or the way to the next. A stop it may not go to, or with nothing to trade at its price, is
// passed; after a whole round of those the ship waits where it is, saying why. A leg it cannot fly
// keeps it at its pad until it can, and in space makes it try the next. Whether it can go on at once.
bool FollowRoute(const Context &context)
{
	World::StandingRoute &route = context.Registry().get<World::StandingRoute>(context.ship);
	const World::RouteStop stop = route.stops[route.next];
	const bool docked = !context.Record().dockedAt.empty();
	if (route.idle >= route.stops.size())
	{
		World::Blockage why = World::Blockage::NoTrade;
		for (const World::RouteStop &each : route.stops)
			if (why == World::Blockage::NoTrade &&
			    Barred(context, each.venueId) != World::Blockage::None)
				why = Barred(context, each.venueId);
		route.idle = 0;
		context.Block(why, docked ? context.rules.routeIdleSteps : 0);
		return false;
	}
	if (Barred(context, stop.venueId) != World::Blockage::None)
	{
		PassStop(route, false);
		return true;
	}
	if (context.Record().dockedAt != stop.venueId)
	{
		if (docked)
			Restock(context);
		const World::Blockage kept = FlyTo(context, route);
		if (kept == World::Blockage::None)
			return false;
		if (docked && kept != World::Blockage::NoWay)
		{
			context.Block(kept);
			return false;
		}
		PassStop(route, false);
		return true;
	}
	const bool selling = stop.side == World::Side::Sell;
	const bool traded = selling ? SellAtStop(context, stop) : BuyAtStop(context, route);
	if (context.Job().phase == Phase::Blocked)
		return false;
	PassStop(route, traded);
	if (selling && traded)
		context.Pause(context.Handicap().choosingSteps);
	return true;
}


// The market a docked ship that finds no trade goes to see (docs/policies.md, "Scouting"): of those its
// owner has no report of, or else an old one of, that it may go to, the nearest whose trip there and
// back its tanks and air can fly, with no fuel or air counted on there but what a report of it shows,
// and that costs no more than autopilot.scouting.costShare of its company's account. None its company
// has scouted lately, so no two of its ships make for one. Sets out for it, if there is one.
bool Scout(const Context &context)
{
	entt::registry &registry = context.Registry();
	const Content::ScoutingTuning &tuning = context.rules.content.tuning.autopilot.scouting;
	const std::uint64_t now = context.world.Clock().Step();
	const std::string home = context.Record().dockedAt;
	if (home.empty())
		return false;
	const entt::entity company =
	    context.rules.identities.Require(Kind::Company, context.Record().companyId);
	World::Scouted scouted;
	if (const auto *pScouted = registry.try_get<const World::Scouted>(company))
		scouted = *pScouted;
	std::erase_if(
	    scouted.venues, [&](const World::ScoutedVenue &each)
	    { return now - std::min(now, each.step) >= context.rules.scoutAgainSteps; });

	struct Trip
	{
		std::string venueId;
		bool known{false};
		double seconds{0.0};
		std::uint32_t thrustBps{0};
	};
	std::optional<Trip> best;
	for (const std::string &venueId : context.rules.venues)
	{
		const World::Report *pReport = context.Markets().Find(venueId);
		if (venueId == home || (pReport && now - pReport->observed < context.rules.oldReportSteps) ||
		    std::ranges::binary_search(scouted.venues, venueId, {}, &World::ScoutedVenue::venueId) ||
		    !context.Fits(venueId))
			continue;
		const std::vector<Leg> legs = context.Legs(venueId, home);
		const std::optional<std::uint32_t> thrust = ThrustFor(context, legs, 0.0);
		if (!thrust)
			continue;
		const Route round = context.Priced(legs, *thrust, 0.0);
		const Trip trip{
		    venueId, pReport != nullptr,
		    context.Priced(context.Legs({}, venueId), *thrust, 0.0).seconds, *thrust};
		if (round.airLasts && trip.seconds <= tuning.mostDays * kSecondsPerDay &&
		    static_cast<double>(round.charges) <=
		        tuning.costShare * static_cast<double>(context.Balance()) &&
		    (!best || std::tie(trip.known, trip.seconds) < std::tie(best->known, best->seconds)))
			best = trip;
	}
	if (!best)
		return false;
	World::Job &job = context.Job();
	job.destinationId = best->venueId;
	job.thrustBps = best->thrustBps;
	context.Go(best->venueId, Phase::Scouting, 0);
	if (job.phase != Phase::Scouting)
		return true;
	scouted.venues.insert(
	    std::ranges::lower_bound(scouted.venues, best->venueId, {}, &World::ScoutedVenue::venueId),
	    {best->venueId, now});
	registry.emplace_or_replace<World::Scouted>(company, std::move(scouted));
	return true;
}


// A decision of a choosing job: its contract's next leg, or with a lot aboard a destination for it, and
// the journey or the trading it leads to; with neither and its policy's contracts on, a contract its
// company has won (TakeContract); then a trade, a bid placed on a tender as it goes (BidOnTender).
// Whether the job can go on at once.
bool Choose(const Context &context)
{
	if (context.Registry().all_of<World::StandingRoute>(context.ship))
		return FollowRoute(context);
	World::Job &job = context.Job();
	const std::string &docked = context.Record().dockedAt;
	if (job.totes == 0)
		Restock(context);
	if (const auto [contracted, goesOn] = ChooseContract(context); contracted)
		return goesOn;
	if (job.totes > 0)
	{
		const std::optional<Sale> destination = ChooseDestination(context);
		if (!destination)
		{
			context.Block(World::Blockage::NoTrade);
			return false;
		}
		job.destinationId = destination->venueId;
		if (docked == job.destinationId)
		{
			job.phase = Phase::Selling;
			return true;
		}
		context.Go(job.destinationId, Phase::ToDestination, destination->estimate);
		return false;
	}
	if (context.Policy().contracts && TakeContract(context))
		return ChooseContract(context).second;
	const auto [trade, scriptFailed] = ChooseTrade(context);
	if (context.Policy().contracts)
		BidOnTender(context, trade);
	if (!trade && scriptFailed)
	{
		context.Block(World::Blockage::ScriptFailed);
		return false;
	}
	if (!trade)
	{
		const bool idle =
		    context.was == World::Blockage::NoTrade &&
		    context.world.Clock().Step() - context.wasSince >= context.rules.scoutIdleSteps;
		if (!context.Policy().scouting || !idle || !Scout(context))
			context.Block(World::Blockage::NoTrade);
		return false;
	}
	job.itemId = trade->itemId;
	job.sourceId = trade->sourceId;
	job.destinationId = trade->destinationId;
	job.estimate = trade->estimate;
	job.thrustBps = trade->thrustBps;
	if (docked == job.sourceId)
	{
		job.phase = Phase::Buying;
		return true;
	}
	context.Go(job.sourceId, Phase::ToSource, trade->estimate);
	return false;
}


// Docked at the source: the trade estimated again on the live asks and the bids expected, and if it is
// still above the target, with none better where it has grown thin, a buy walking them to its limit
// whose rest is cancelled, everything bought loaded, and the journey on.
void Buy(const Context &context)
{
	World::Job &job = context.Job();
	const World::Markets &reports = context.Markets();
	const World::Line *pAsk = LineOf(reports, job.sourceId, job.itemId);
	const std::vector<std::string> &venues = context.rules.venues;
	const auto destination = std::ranges::find(venues, job.destinationId);
	const std::optional<World::Line> bid =
	    destination == venues.end()
	        ? std::nullopt
	        : ExpectedBids(context, job.itemId)[static_cast<std::size_t>(destination - venues.begin())];
	const std::vector<Leg> legs = context.Legs(job.sourceId, job.destinationId);
	const double tonnesPerTote = context.Item(job.itemId).tonnesPerTote;
	const std::uint32_t thrustBps = context.Thrust();
	const ChargesOf chargesOf = [&](std::uint64_t totes)
	{
		const Route route =
		    context.Priced(legs, thrustBps, static_cast<double>(totes) * tonnesPerTote, false);
		return route.fuelled && route.airLasts
		           ? std::optional{SaturatingAdd(
		                 route.charges, context.Handling(job.sourceId, job.itemId, totes) +
		                                    context.Handling(job.destinationId, job.itemId, totes))}
		           : std::nullopt;
	};
	const std::int64_t before = context.Balance();
	const std::optional<Deal> trade = pAsk && bid ? Estimate(
	                                                    context, job.itemId, *pAsk, *bid, chargesOf,
	                                                    before, context.FreeHold(job.itemId))
	                                              : std::nullopt;
	const std::vector<double> &margins = context.rules.content.tuning.autopilot.margins;
	if (!trade || !Makes(context, *trade, LeastMargin(context)))
	{
		job = World::Job{};
		return;
	}

	// Thinner than the best margin now, it is bought only if nothing better is to be had.
	if (!margins.empty() && !Makes(context, *trade, margins.front()))
		if (const std::optional<Deal> better = ChooseTrade(context).trade;
		    better && std::tie(better->itemId, better->sourceId, better->destinationId) !=
		                  std::tie(job.itemId, job.sourceId, job.destinationId))
		{
			job = World::Job{};
			return;
		}

	const std::uint64_t held = context.Available(job.sourceId, job.itemId);
	(void)context.Act(
	    Trade::kPlace, Trade::kVersion,
	    Trade::Place{job.sourceId, job.itemId, World::Side::Buy, trade->totes, trade->limit});
	context.CancelRest(job.sourceId, job.itemId);
	const std::uint64_t bought = context.Available(job.sourceId, job.itemId) - held;
	if (bought == 0)
	{
		job = World::Job{};
		return;
	}
	if (context.Act(
	        Company::kLoad, Company::kVersion,
	        Company::Move{context.shipId, job.sourceId, job.itemId, bought}) != Result::Succeeded)
		return context.Block(World::Blockage::Refused);
	job.totes = bought;
	job.cost = before - context.Balance();
	job.charges = 0;
	job.allowanceSpent = 0;
	context.Go(job.destinationId, Phase::ToDestination, trade->estimate);
}


// Docked at the destination: as much of the lot as the bids at its walk limit take unloaded and offered
// there, what does not sell cancelled and loaded back, and what was sold taking its share of the lot's
// cost and charges, its handling among them, any shortfall below its share of the whole floor spending
// the allowance. The rest stays aboard, its handling saved (L49).
void Sell(const Context &context)
{
	World::Job &job = context.Job();
	const World::Policy &policy = context.Policy();
	const std::string venueId = context.Record().dockedAt;
	World::Job landed = job;
	landed.charges = SaturatingAdd(landed.charges, context.Handling(venueId, job.itemId, job.totes));
	const auto [least, whole] = Floor(landed, policy);
	const World::Line *pBid = LineOf(context.Markets(), venueId, job.itemId);
	const std::optional<std::int64_t> limit =
	    WalkLimit(pBid, least, job.totes, context.UnitsPerTote(job.itemId), context.rules.feeBps);
	if (!limit)
		return context.Block(World::Blockage::NoTrade);
	const std::uint64_t offered =
	    std::min(pBid ? TotesWithin(pBid->bids, World::Side::Sell, *limit) : 0, job.totes);
	if (offered == 0)
	{
		job.phase = Phase::Choosing;
		return context.Pause(context.Handicap().choosingSteps);
	}
	if (context.Act(
	        Company::kUnload, Company::kVersion,
	        Company::Move{context.shipId, venueId, job.itemId, offered}) != Result::Succeeded)
		return context.Block(World::Blockage::Refused);

	const std::int64_t before = context.Balance();
	const std::uint64_t held = context.Available(venueId, job.itemId);
	(void)context.Act(
	    Trade::kPlace, Trade::kVersion,
	    Trade::Place{venueId, job.itemId, World::Side::Sell, offered, *limit});
	context.CancelRest(venueId, job.itemId);
	const std::uint64_t sold = held - context.Available(venueId, job.itemId);
	const std::int64_t net = context.Balance() - before;

	const std::int64_t left = whole - least;
	const std::int64_t shortfall =
	    std::max<std::int64_t>(0, World::Share(whole, sold, job.totes) - net);
	job.allowanceSpent += std::min(shortfall, left);
	job.cost -= World::Share(job.cost, sold, job.totes);
	job.charges -= World::Share(job.charges, sold, job.totes);
	job.totes -= sold;
	if (job.totes == 0)
	{
		job = World::Job{};
		return context.Pause(context.Handicap().choosingSteps);
	}
	if (const std::uint64_t unsold = offered - sold; unsold > 0)
	{
		if (context.Act(
		        Company::kLoad, Company::kVersion,
		        Company::Move{context.shipId, venueId, job.itemId, unsold}) != Result::Succeeded)
			return context.Block(World::Blockage::Refused);
		job.charges = SaturatingAdd(job.charges, 2 * context.Handling(venueId, job.itemId, unsold));
	}
	job.phase = Phase::Choosing;
	context.Pause(context.Handicap().choosingSteps);
}


// Docked at its source, a contract's job walks the live asks for what its tender still owes, as far as
// the hold goes, the rest cancelled, loads what it bought and flies to the tender's venue, or delivers
// there at once where that is the source. Short of the escrow of them all, it buys as many as its
// account covers. A tender no longer its contract ends the job; nothing bought, it blocks until the
// next turn, and chooses its contract's next leg then.
void BuyOwed(const Context &context)
{
	World::Job &job = context.Job();
	const World::Tender *pTender = Contracted(context);
	if (pTender == nullptr)
	{
		job = World::Job{};
		return;
	}
	const World::Line *pAsk = LineOf(context.Markets(), job.sourceId, job.itemId);
	const std::uint64_t most = std::min(
	    {pTender->totes - pTender->delivered, context.FreeHold(job.itemId),
	     pAsk ? Totes(pAsk->asks) : 0});
	if (most == 0)
		return context.Block(World::Blockage::NoTrade);

	// What the account holds in escrow with the way on to the venue still to pay for.
	const std::int64_t before = context.Balance();
	const Rules::Item &item = context.Item(job.itemId);
	const std::vector<Leg> legs = context.Legs({}, job.destinationId);
	const auto walked = [&](std::uint64_t totes)
	{ return Walk(pAsk->asks, totes, item.unitsPerTote, context.rules.feeBps, true); };
	const std::optional<std::uint64_t> totes = Most<std::uint64_t>(
	    most,
	    [&](std::uint64_t count)
	    {
		    const std::optional<Walked> buy = walked(count);
		    const std::optional<std::int64_t> escrow =
		        buy ? Escrow(buy->limit, count, item.unitsPerTote, context.rules.feeBps) : std::nullopt;
		    return escrow &&
		           SaturatingAdd(
		               *escrow, context.Priced(
		                                   legs, context.Thrust(),
		                                   static_cast<double>(count) * item.tonnesPerTote)
		                                .charges +
		                            context.Handling(job.sourceId, job.itemId, count)) <= before;
	    });
	if (!totes)
		return context.Block(World::Blockage::Refused);

	const std::uint64_t held = context.Available(job.sourceId, job.itemId);
	if (context.Act(
	        Trade::kPlace, Trade::kVersion,
	        Trade::Place{job.sourceId, job.itemId, World::Side::Buy, *totes, walked(*totes)->limit}) !=
	    Result::Succeeded)
		return context.Block(World::Blockage::Refused);
	context.CancelRest(job.sourceId, job.itemId);
	const std::uint64_t bought = context.Available(job.sourceId, job.itemId) - held;
	if (bought == 0)
		return context.Block(World::Blockage::NoTrade);
	if (context.Act(
	        Company::kLoad, Company::kVersion,
	        Company::Move{context.shipId, job.sourceId, job.itemId, bought}) != Result::Succeeded)
		return context.Block(World::Blockage::Refused);
	job.totes = bought;
	job.cost = before - context.Balance();
	job.charges = 0;
	job.allowanceSpent = 0;
	if (context.Record().dockedAt == job.destinationId)
		job.phase = Phase::Selling;
	else
		context.Go(job.destinationId, Phase::ToDestination, job.estimate);
}


// Docked at its tender's venue, a contract's job delivers its lot (Procurement::Deliver), what is
// delivered taking its share of the lot's cost and charges. Then fulfilled, the job chooses again;
// still owed, it goes back to its source; and with totes left aboard past what was owed, or its
// delivery refused, the tender no longer its contract, the lot is a trade's, to sell where it best can.
void DeliverLot(const Context &context)
{
	World::Job &job = context.Job();
	const std::uint64_t before = TotesAboard(context, job.itemId);
	if (context.Act(
	        Procurement::kDeliver, Procurement::kVersion,
	        Procurement::Deliver{job.tenderId, context.shipId}) != Result::Succeeded)
	{
		job.tenderId.clear();
		job.phase = Phase::Choosing;
		return;
	}
	const std::uint64_t delivered = std::min(job.totes, before - TotesAboard(context, job.itemId));
	job.cost -= World::Share(job.cost, delivered, job.totes);
	job.charges -= World::Share(job.charges, delivered, job.totes);
	job.totes -= delivered;
	if (job.totes > 0)
		job.tenderId.clear();
	else if (Contracted(context) == nullptr)
		job = World::Job{};
	job.phase = Phase::Choosing;
	context.Pause(context.Handicap().choosingSteps);
}


// One decision of the job. Whether it can go on to the next at once.
bool Decide(Context &context)
{
	World::Job &job = context.Job();
	const World::Ship &record = context.Record();
	switch (job.phase)
	{
		case Phase::Blocked:
			if (context.world.Clock().Step() < job.retry)
				return false;
			context.was = job.blockage;
			context.wasSince = job.blockedSince;
			if (job.totes > 0 && job.tenderId.empty() &&
			    job.retry - std::min(job.retry, job.blockedSince) >= context.rules.cutLossSteps)
				job.cutLosses = true;
			// With no lot it starts afresh: a contract whose goods ran out may have them elsewhere, or
			// wait for them while the ship trades.
			if (job.totes == 0)
			{
				job = World::Job{};
				return true;
			}
			job.phase = Phase::Choosing;
			job.blockage = World::Blockage::None;
			job.blockedSince = 0;
			job.retry = 0;
			return true;
		case Phase::ToSource:
		case Phase::ToDestination:
		{
			const auto *pJourney = context.Registry().try_get<const World::Journey>(context.ship);
			if (pJourney && !pJourney->Ended())
				return false;
			const bool toSource = job.phase == Phase::ToSource;
			if (pJourney && pJourney->leg == World::Leg::Failed)
			{
				context.Block(World::Blockage::JourneyFailed);
				return false;
			}

			// The life support drawn and the fuel burned on the way, charged to the lot at the
			// company's last prices as the ship docks (D-100, W21).
			if (!record.dockedAt.empty() &&
			    (job.oxygenKilograms > 0.0 || job.cartridgeDays > 0.0 ||
			     job.reactionMassKilograms > 0.0 || job.pelletKilograms > 0.0))
			{
				const entt::registry &registry = context.Registry();
				const World::Identities &identities = context.rules.identities;
				const Content::FuelTuning &fuel = context.rules.content.tuning.fuel;
				job.charges = SaturatingAdd(
				    job.charges, Upkeep(
				                     registry, identities, context.rules.content, record.companyId,
				                     job.oxygenKilograms, job.cartridgeDays));
				if (const Content::DriveDefinition *pDrive =
				        Content::DriveOf(context.rules.content, record.hullId))
					job.charges = SaturatingAdd(
					    job.charges,
					    FuelWorth(
					        context.rules.content, *pDrive,
					        {job.reactionMassKilograms, job.pelletKilograms},
					        LastPaid(registry, identities, record.companyId, fuel.reactionMassItemId),
					        LastPaid(registry, identities, record.companyId, pDrive->pelletItemId)));
				job.oxygenKilograms = 0.0;
				job.cartridgeDays = 0.0;
				job.reactionMassKilograms = 0.0;
				job.pelletKilograms = 0.0;
			}
			context.Pause(context.Handicap().dockedSteps);
			const std::string &target = toSource ? job.sourceId : job.destinationId;
			if (record.dockedAt != target)
				job.phase = Phase::Choosing;
			else
				job.phase = toSource ? Phase::Buying : Phase::Selling;
			return true;
		}
		case Phase::ToStop:
		case Phase::Scouting:
		{
			const auto *pJourney = context.Registry().try_get<const World::Journey>(context.ship);
			if (pJourney && !pJourney->Ended())
				return false;
			job = World::Job{};
			if (!pJourney || pJourney->leg != World::Leg::Failed)
			{
				context.Pause(context.Handicap().dockedSteps);
				return true;
			}
			auto *pRoute = context.Registry().try_get<World::StandingRoute>(context.ship);
			if (pRoute == nullptr)
			{
				context.Block(World::Blockage::JourneyFailed);
				return false;
			}
			PassStop(*pRoute, false);
			return true;
		}
		case Phase::Choosing:
		{
			const auto *pJourney = context.Registry().try_get<const World::Journey>(context.ship);
			return (!pJourney || pJourney->Ended()) && !context.Waiting() && Choose(context);
		}
		case Phase::Buying:
			if (context.Waiting())
				return false;
			if (record.dockedAt != job.sourceId)
				job.phase = Phase::Choosing;
			else if (job.tenderId.empty())
				Buy(context);
			else
				BuyOwed(context);
			return false;
		case Phase::Selling:
			if (context.Waiting())
				return false;
			if (record.dockedAt != job.destinationId)
				job.phase = Phase::Choosing;
			else if (job.tenderId.empty())
				Sell(context);
			else
				DeliverLot(context);
			return false;
	}
	return false;
}


// Whether the ship is docked with fuel to be brought (Travel::FuelCallOf), the pellets it has flying it
// at full thrust to no venue, and none of them for it to buy here: nothing sold, its refuelling
// off, no room, or a tote that would leave its company less than such help's fee to trade with.
bool Stranded(const Context &context)
{
	const World::Ship &record = context.Record();
	const entt::registry &registry = context.Registry();
	const auto *pFuel = registry.try_get<const World::Fuel>(context.ship);
	const std::optional<World::Fuel> tanks = context.rules.identities.FuelTanks(
	    record, registry.try_get<const World::Systems>(context.ship));
	if (record.dockedAt.empty() || !pFuel || !tanks ||
	    !Travel::FuelCallOf(context.rules.content, record.hullId, *pFuel, *tanks))
		return false;
	const Core::ItemNode &pellets = Content::PelletItem(
	    context.rules.content, *Content::DriveOf(context.rules.content, record.hullId));
	const auto *pRefuel = registry.try_get<const World::Refuel>(context.ship);
	const World::Line *pLine = LineOf(context.Markets(), record.dockedAt, pellets.itemId);
	if ((!pRefuel || pRefuel->enabled) && pLine && !pLine->asks.empty() &&
	    context.FreeHold(pellets.itemId) > 0 &&
	    SaturatingAdd(
	        Worth({{Content::UnitsPerTote(pellets), pLine->Ask()}}),
	        Travel::RescueFee(context.rules.content, record.hullId)) <= context.Balance())
		return false;
	return std::ranges::none_of(
	    context.rules.venues,
	    [&](const std::string &venueId)
	    {
		    return venueId != record.dockedAt && context.Fits(venueId) &&
		           context.Priced(context.Legs({}, venueId), World::kFullThrustBps, 0.0, false, false)
		               .fuelled;
	    });
}


// Every enabled job's decisions this step, ship by ship in entity order, but for a ship its player
// has the helm of (D-155). One that blocks stranded calls for fuel (L132), to choose again with it.
void Run(SimWorld &world, const Rules &rules)
{
	entt::registry &registry = world.Registry();
	std::vector<entt::entity> ships;
	for (const auto [ship, policy, job] : registry.view<const World::Policy, const World::Job>().each())
		if (policy.enabled && !registry.all_of<Jettison::Sim::Helm>(ship))
			ships.push_back(ship);
	Jettison::Sim::SortByEntity(ships);
	for (const entt::entity ship : ships)
	{
		const World::Ship &record = registry.get<const World::Ship>(ship);
		const entt::entity company = rules.identities.Require(Kind::Company, record.companyId);
		Context context{
		    world,
		    rules,
		    ship,
		    registry.get<const World::Identity>(ship).id,
		    {Command::ActorKind::Principal, registry.get<const World::Company>(company).principalId}};
		// What left the lot since its last decision, by hand or for the ship's own use, leaves the job.
		World::ReconcileLot(context.Job(), registry.get<const World::Cargo>(ship));
		const World::Job was = context.Job();
		int decisions = 0;
		while (decisions < kMaxDecisions && Decide(context))
			++decisions;
		if (context.Job().phase == Phase::Blocked && context.Job() != was && Stranded(context))
			(void)context.Act(
			    Travel::kCallFuel, Travel::kCallFuelVersion, Travel::CallFuel{context.shipId});
	}
}


// As the day's last step ends, each ship whose arrears have stood the grace, in entity order, has its
// cargo sold for them through its owner's commands (kSeizureSystem): lot by lot in hold order, a tote
// at a time at the venue's live bids, until the proceeds cover what is owed or the bids run out, the
// rest loaded back; then its company's account pays the arrears as far as it can, and cargo enough to
// cover what is left at the least bids goes to auction (Trade::AuctionSeized). What auctions already
// under way promise is not seized for again.
void Seize(SimWorld &world, const Rules &rules)
{
	const std::uint64_t now = world.Clock().Step();
	if (!World::EndsPeriod(now, rules.daySteps))
		return;
	entt::registry &registry = world.Registry();
	std::vector<entt::entity> ships;
	for (const auto [ship, arrears] : registry.view<const World::Arrears>().each())
		// A start after the clock, as only a broken save can hold, waits rather than wraps.
		if (arrears.since <= now && now - arrears.since >= rules.graceSteps)
			ships.push_back(ship);
	Jettison::Sim::SortByEntity(ships);
	for (const entt::entity ship : ships)
	{
		const World::Ship &record = registry.get<const World::Ship>(ship);
		const std::string companyId = record.companyId;
		const std::string venueId = record.dockedAt;
		const Context context{
		    world,
		    rules,
		    ship,
		    registry.get<const World::Identity>(ship).id,
		    {Command::ActorKind::Principal,
		     registry.get<const World::Company>(rules.identities.Require(Kind::Company, companyId))
		         .principalId}};
		const auto claim = [&]
		{
			const auto *pArrears = registry.try_get<const World::Arrears>(ship);
			return pArrears ? pArrears->owed - Trade::AuctionPledged(registry, context.shipId) : 0;
		};

		// The lot unloaded, take called with its totes to give up as many as it returns, and the rest
		// loaded back.
		const auto part = [&](const World::Lot &lot, const auto &take)
		{
			if (context.Act(
			        Company::kUnload, Company::kVersion,
			        Company::Move{context.shipId, venueId, lot.itemId, lot.totes}) != Result::Succeeded)
				return;
			const std::uint64_t gone = take(lot);
			if (gone < lot.totes)
				JETTISON_VERIFY(
				    context.Act(
				        Company::kLoad, Company::kVersion,
				        Company::Move{context.shipId, venueId, lot.itemId, lot.totes - gone}) ==
				    Result::Succeeded);
			if (auto *pJob = registry.try_get<World::Job>(ship))
				World::LeaveLot(*pJob, lot.itemId, gone);
		};

		// The warehouse's hands take the cargo out and put the rest back for nothing (L49), or a ship
		// that cannot pay would owe more for each day's try.
		World::Fees &fees = registry.get<World::Fees>(rules.identities.Require(Kind::Market, venueId));
		const int handlingBps = std::exchange(fees.handlingBps, 0);
		const std::int64_t owed = claim();
		const std::int64_t before = context.Balance();
		const std::vector<World::Lot> lots = registry.get<const World::Cargo>(ship).lots;
		for (const World::Lot &lot : lots)
		{
			if (context.Balance() - before >= owed)
				break;
			part(
			    lot,
			    [&](const World::Lot &aboard)
			    {
				    const std::uint64_t held = context.Available(venueId, aboard.itemId);
				    std::uint64_t sold = 0;
				    while (sold < aboard.totes && context.Balance() - before < owed)
				    {
					    // At the least a price can be, so the tote takes the best bid there is.
					    (void)context.Act(
					        Trade::kPlace, Trade::kVersion,
					        Trade::Place{venueId, aboard.itemId, World::Side::Sell, 1, 1});
					    context.CancelRest(venueId, aboard.itemId);
					    if (context.Available(venueId, aboard.itemId) + sold == held)
						    break;
					    ++sold;
				    }
				    return sold;
			    });
		}

		World::Arrears &arrears = registry.get<World::Arrears>(ship);
		World::Account &account =
		    registry.get<World::Account>(rules.identities.Require(Kind::CompanyAccount, companyId));
		World::Account &venue =
		    registry.get<World::Account>(rules.identities.Require(Kind::VenueAccount, venueId));
		const std::int64_t paid =
		    std::min({arrears.owed, account.balance, Core::kMaxCredits - venue.balance});
		account.balance -= paid;
		venue.balance += paid;
		if (paid > 0)
			world.Events().Emit(
			    World::Activity{
			        .what = "arrears",
			        .companyId = companyId,
			        .shipId = context.shipId,
			        .placeId = venueId,
			        .credits = -paid});
		arrears.owed -= paid;
		if (arrears.owed == 0)
			registry.remove<World::Arrears>(ship);
		const std::vector<World::Lot> unsold = registry.get<const World::Cargo>(ship).lots;
		for (const World::Lot &lot : unsold)
		{
			if (claim() <= 0)
				break;
			part(
			    lot,
			    [&](const World::Lot &aboard)
			    {
				    return Trade::AuctionSeized(
				        world, rules.identities, rules.content, context.shipId, aboard.itemId,
				        aboard.totes, claim());
			    });
		}
		fees.handlingBps = handlingBps;
	}
}


// The first step the seizure has to run in (Jettison::Sim::Quiet): the day's last while any ship owes
// arrears; otherwise never.
std::uint64_t SeizeNext(const SimWorld &world, const Rules &rules)
{
	if (world.Registry().view<const World::Arrears>().empty())
		return std::numeric_limits<std::uint64_t>::max();
	const std::uint64_t now = world.Clock().Step();
	return World::LastStepOf(now, rules.daySteps);
}


// The companies whose principal is the world's own, in entity order.
std::vector<entt::entity> NpcCompanies(
    const entt::registry &registry, const World::Identities &identities)
{
	std::vector<entt::entity> companies;
	for (const auto [entity, company] : registry.view<const World::Company>().each())
	{
		const entt::entity principal = identities.Find(Kind::Principal, company.principalId);
		if (principal != entt::null && registry.get<const World::Principal>(principal).npc)
			companies.push_back(entity);
	}
	Jettison::Sim::SortByEntity(companies);
	return companies;
}


// Each NPC company governing no region buys the cheapest the AI runs, as the day's last step ends,
// while it holds company.npcReserveTimes its price (kPurchaseSystem).
void Purchase(SimWorld &world, const Rules &rules)
{
	const entt::registry &registry = world.Registry();
	const World::Identities &identities = rules.identities;
	for (const entt::entity company : NpcCompanies(registry, identities))
	{
		const std::string principalId = registry.get<const World::Company>(company).principalId;
		const std::size_t governed = World::GovernedBy(registry, identities, principalId);
		if (governed > 0)
			continue;
		const std::string companyId = registry.get<const World::Identity>(company).id;
		std::optional<std::pair<std::int64_t, std::string>> cheapest;
		for (const auto [entity, identity, region] :
		     registry.view<const World::Identity, const World::Region>().each())
			if (const std::optional<std::int64_t> price =
			        World::RegionPrice(registry, identities, entity, governed))
			{
				const std::pair offered{
				    *price - World::DebtCounted(registry, entity, companyId, *price), identity.id};
				cheapest = std::min(cheapest.value_or(offered), offered);
			}
		if (!cheapest ||
		    registry.get<const World::Account>(identities.Require(Kind::CompanyAccount, companyId))
		                .balance /
		            rules.content.tuning.company.npcReserveTimes <
		        cheapest->first)
			continue;
		// A refused purchase costs nothing and is tried again at the next day's last step.
		(void)rules.requests.Act(
		    world, Actor{Command::ActorKind::Principal, principalId}, Company::kBuy, Company::kVersion,
		    Company::Buy{cheapest->second, companyId, cheapest->first});
	}
}


// Each NPC company keeps credit on offer to one region, as the day's last step ends in a scenario with
// lending (kPurchaseSystem, L30): the region it lends already, or the poorest a head no NPC does.
void Lend(SimWorld &world, const Rules &rules)
{
	const entt::registry &registry = world.Registry();
	const World::Identities &identities = rules.identities;
	const std::vector<entt::entity> companies = NpcCompanies(registry, identities);
	std::map<std::string, std::string> lentBy;
	std::set<std::string> lent;
	for (const auto [entity, identity, borrowing] :
	     registry.view<const World::Identity, const World::Borrowing>().each())
		for (const World::CreditLine &line : borrowing.lines)
			if (std::ranges::find(companies, identities.Require(Kind::Company, line.companyId)) !=
			    companies.end())
			{
				lentBy.emplace(line.companyId, identity.id);
				lent.insert(identity.id);
			}
	for (const entt::entity company : companies)
	{
		const std::string companyId = registry.get<const World::Identity>(company).id;
		std::string regionId;
		std::int64_t owed = 0;
		if (const auto own = lentBy.find(companyId); own != lentBy.end())
		{
			regionId = own->second;
			owed = std::ranges::find(
			           registry.get<const World::Borrowing>(identities.Require(Kind::Region, regionId))
			               .lines,
			           companyId, &World::CreditLine::companyId)
			           ->owed;
		}
		else
		{
			std::optional<std::pair<double, std::string>> poorest;
			for (const auto [entity, identity, region] :
			     registry.view<const World::Identity, const World::Region>().each())
			{
				if (region.population <= 0.0 || lent.contains(identity.id))
					continue;
				const std::pair held{
				    static_cast<double>(registry
				                            .get<const World::Account>(
				                                identities.Require(Kind::HouseholdAccount, identity.id))
				                            .balance) /
				        region.population,
				    identity.id};
				poorest = std::min(poorest.value_or(held), held);
			}
			if (!poorest)
				continue;
			regionId = poorest->second;
		}
		const std::int64_t limit = SaturatingAdd(
		    owed,
		    MulDiv(
		        registry.get<const World::Account>(identities.Require(Kind::CompanyAccount, companyId))
		            .balance,
		        rules.content.tuning.credit.npcShareBps, Core::kWholeBps, Round::Down)
		        .value());

		// Nothing to lend, nor to withdraw.
		if (limit == 0)
			continue;
		if (rules.requests.Act(
		        world,
		        Actor{
		            Command::ActorKind::Principal,
		            registry.get<const World::Company>(company).principalId},
		        Trade::kOfferCredit, Trade::kVersion,
		        Trade::OfferCredit{regionId, limit, rules.content.tuning.charges.arrearsRateBps}) ==
		    Result::Succeeded)
			lent.insert(regionId);
	}
}


// The first step purchases and loans have to run in (Jettison::Sim::Quiet): the day's last while the
// world has an NPC; otherwise never.
std::uint64_t PurchaseNext(const SimWorld &world, const Rules &rules)
{
	const auto principals = world.Registry().view<const World::Principal>();
	if (std::ranges::none_of(
	        principals, [&](entt::entity principal)
	        { return principals.get<const World::Principal>(principal).npc; }))
		return std::numeric_limits<std::uint64_t>::max();
	const std::uint64_t now = world.Clock().Step();
	return World::LastStepOf(now, rules.daySteps);
}


// The first step a job has a decision in (Jettison::Sim::Quiet): the next while one is choosing,
// trading or has its journey ended, a blocked one's retry, a pausing one's end (World::Job's
// waitUntil), and never while every enabled job is on a journey under way, choosing ones included,
// which travel's quiet wakes the world for, or its ship at a player's helm, which the helm's lease
// does.
std::uint64_t RunNext(const SimWorld &world)
{
	const entt::registry &registry = world.Registry();
	const std::uint64_t now = world.Clock().Step();
	std::uint64_t next = std::numeric_limits<std::uint64_t>::max();
	for (const auto [ship, policy, job] : registry.view<const World::Policy, const World::Job>().each())
	{
		if (!policy.enabled || registry.all_of<Jettison::Sim::Helm>(ship))
			continue;
		if (job.phase == Phase::Blocked)
		{
			next = std::min(next, std::max(job.retry, now));
			continue;
		}
		const bool arriving = job.phase == Phase::ToSource || job.phase == Phase::ToDestination ||
		                      job.phase == Phase::ToStop || job.phase == Phase::Scouting;
		const auto *pJourney = registry.try_get<const World::Journey>(ship);
		if ((arriving || job.phase == Phase::Choosing) && pJourney && !pJourney->Ended())
			continue;
		if (!arriving && now < job.waitUntil)
		{
			next = std::min(next, job.waitUntil);
			continue;
		}
		return now;
	}
	return next;
}
} // namespace


Route EstimateRoute(
    const entt::registry &registry, const World::Identities &identities,
    const Content::ContentSet &content, entt::entity ship, double now, std::string_view sourceId,
    std::string_view destinationId, std::uint32_t thrustBps, double lotTonnes)
{
	const std::string &companyId = registry.get<const World::Ship>(ship).companyId;
	Cruises cruises;
	return Priced(
	    registry, identities, content, ship,
	    World::MarketsFor(
	        registry, identities,
	        registry.get<const World::Company>(identities.Require(Kind::Company, companyId))
	            .principalId,
	        0),
	    now, Legs(registry, identities, content, ship, sourceId, destinationId), thrustBps, lotTonnes,
	    cruises);
}


std::uint32_t BotMarginBps(std::uint64_t number)
{
	// Near the golden ratio of the range and sharing no factor with it, so any run of numbers is spread
	// over it and none is used twice before all are.
	constexpr std::uint64_t kRange = kBotMostMarginBps - kBotLeastMarginBps + 1;
	constexpr std::uint64_t kStride = 618;
	static_assert(std::gcd(kRange, kStride) == 1);
	return kBotLeastMarginBps + static_cast<std::uint32_t>(number % kRange * kStride % kRange);
}


std::optional<std::int64_t> SellLimit(
    std::int64_t floor, std::uint64_t totes, double unitsPerTote, int feeBps)
{
	const double keep = 1.0 - static_cast<double>(feeBps) / static_cast<double>(Core::kWholeBps);
	if (totes == 0 || keep <= 0.0 || unitsPerTote <= 0.0)
		return std::nullopt;
	double most = 0.0;
	for (std::uint64_t n = 1; n <= totes; ++n)
	{
		const auto share = static_cast<double>(
		    n == totes
		        ? floor
		        : MulDiv(
		              floor, static_cast<std::int64_t>(n), static_cast<std::int64_t>(totes), Round::Up)
		              .value());
		const auto fills = static_cast<double>(std::min<std::uint64_t>(n, Trade::kMaxFills));
		most = std::max(most, (share + 1.5 * fills) / (static_cast<double>(n) * unitsPerTote * keep));
	}

	// A part in a billion over and a microcredit more, for the doubles the price rules compute in.
	const double micro =
	    std::ceil(most * static_cast<double>(Core::Decimal::kScale) * (1.0 + 1e-9)) + 1.0;
	if (!std::isfinite(micro) || micro >= 0x1p63)
		return std::nullopt;
	return std::max<std::int64_t>(1, static_cast<std::int64_t>(micro));
}


void ProvisionTraders(
    SimWorld &world, Command::Requests &requests, World::Identities &identities,
    const Content::ContentSet &content)
{
	const Content::ScenarioDefinition &scenario = Content::SelectedScenario(content);
	entt::registry &registry = world.Registry();
	const Actor host{Command::ActorKind::Administrator, "Host"};
	std::uint64_t number = 0;
	for (const Content::TraderDefinition &trader : scenario.traders)
	{
		if (requests.Act(
		        world, host, Company::kProvision, Company::kVersion,
		        Company::Provision{
		            trader.principalId, trader.displayName, trader.companyName,
		            Company::DefaultShipName(trader.companyName, 1)}) != Result::Succeeded)
			throw std::runtime_error{std::format(
			    "the trader '{}' was not provisioned: the starter venue cannot take it, or its "
			    "company's "
			    "name will not do",
			    trader.principalId)};
		registry.get<World::Principal>(identities.Require(Kind::Principal, trader.principalId)).npc =
		    true;
		std::vector<std::string> ships;
		for (const auto [entity, ship, identity] :
		     registry.view<const World::Ship, const World::Identity>().each())
			if (registry.get<const World::Company>(identities.Require(Kind::Company, ship.companyId))
			        .principalId == trader.principalId)
				ships.push_back(identity.id);
		const Actor npc{Command::ActorKind::Principal, trader.principalId};
		const std::uint32_t margin = BotMarginBps(++number);
		for (const std::string &shipId : ships)
			JETTISON_VERIFY(
			    requests.Act(world, npc, kSet, kVersion, Set{shipId, true, 0, 0, 0, true, margin}) ==
			    Result::Succeeded);
	}
}


void RegisterTypes()
{
	static const bool registered = []
	{
		World::RegisterTypes();
		using namespace Jettison::Reflect;
		constexpr Attribute kSaved = Attribute::Saved;
		RegisterType<Set>("Manifest.Policy.Set")
		    .Field<&Set::shipId>("shipId", kSaved)
		    .Field<&Set::enabled>("enabled", kSaved)
		    .Field<&Set::targetProfit>("targetProfit", kSaved)
		    .Field<&Set::lossAllowance>("lossAllowance", kSaved)
		    .Field<&Set::thrustBps>("thrustBps", kSaved)
		    .Field<&Set::contracts>("contracts", kSaved)
		    .Field<&Set::leastMarginBps>("leastMarginBps", kSaved)
		    .Field<&Set::influence>("influence", kSaved)
		    .Field<&Set::scouting>("scouting", kSaved)
		    .Field<&Set::script>("script", kSaved);
		RegisterType<SetRoute>("Manifest.Policy.SetRoute")
		    .Field<&SetRoute::shipId>("shipId", kSaved)
		    .Field<&SetRoute::stops>("stops", kSaved);
		RegisterType<Retire>("Manifest.Policy.Retire")
		    .Field<&Retire::principalId>("principalId", kSaved);
		return true;
	}();
	(void)registered;
}


namespace
{
Rules MakeRules(
    const SimWorld &world, Command::Requests &requests, World::Identities &identities,
    const Content::ContentSet &content, const std::shared_ptr<TradeScripts> &pScripts)
{
	const Content::ScenarioDefinition &scenario = Content::SelectedScenario(content);
	Rules rules(requests, identities, content);
	rules.pScripts = pScripts;
	for (const Content::VenueDefinition &venue : scenario.venues)
	{
		rules.venues.push_back(venue.venueId);
		rules.haulers.push_back(venue.haulersPerGood.value_or(content.tuning.autopilot.haulersPerGood));
	}
	for (const Content::ItemSelection &selection : scenario.items)
	{
		const Core::ItemNode *pItem = Content::FindItem(content, selection.itemId);
		JETTISON_VERIFY(pItem != nullptr);

		// A licensed item is never a policy's trade (W22b), whoever holds the licence.
		if (pItem->licensed)
			continue;
		rules.items.push_back(
		    {selection.itemId, Content::UnitsPerTote(*pItem),
		     pItem->density * pItem->packFactor * Content::CubicMetresPerTote(*pItem),
		     Content::LitresPerTote(*pItem), World::BaseWorth(content, selection.itemId, 1)});
	}
	rules.feeBps = content.tuning.market.listingFeeBps;
	const World::Periods periods =
	    World::PeriodsOf(world.FixedStep(), content.tuning.economy.intervalSeconds);
	rules.turnSteps = periods.turnSteps;
	rules.daySteps = periods.daySteps;
	const auto steps = [&](double seconds)
	{
		return Jettison::Time::StepsFor(
		           seconds, world.FixedStep(), Jettison::Time::StepRounding::Nearest)
		    .value();
	};
	const auto hours = [&](double count)
	{ return steps(count * static_cast<double>(Jettison::Time::kSecondsPerHour)); };
	rules.cutLossSteps = hours(content.tuning.autopilot.cutLossHours);
	const auto handicap = [&](const Content::HandicapTuning &tuning)
	{
		return Rules::Handicap{
		    hours(tuning.dockedHours), hours(tuning.choosingHours), hours(tuning.biddingHours),
		    tuning.lotShare};
	};
	rules.routeIdleSteps = hours(content.tuning.autopilot.routeIdleHours);
	const Content::ScoutingTuning &scouting = content.tuning.autopilot.scouting;
	rules.scoutIdleSteps = hours(scouting.idleHours);
	rules.oldReportSteps = hours(scouting.oldReportHours);
	rules.scoutAgainSteps = steps(scouting.againDays * kSecondsPerDay);
	rules.players = handicap(content.tuning.autopilot.players);
	rules.world = handicap(content.tuning.autopilot.world);
	rules.graceSteps =
	    static_cast<std::uint64_t>(content.tuning.charges.seizureGraceDays) * rules.daySteps;
	return rules;
}
} // namespace


void Register(
    SimWorld &world, Command::Requests &requests, World::Identities &identities,
    const Content::ContentSet &content, std::shared_ptr<TradeScripts> pScripts)
{
	const World::FromContent<Rules> rules{
	    identities, [&world, &requests, &identities, &content, pScripts = std::move(pScripts)]
	    { return MakeRules(world, requests, identities, content, pScripts); }};
	requests.Register<Set>(
	    std::string{kSet}, kVersion, Command::ActorKind::Principal,
	    [&identities, &content](SimWorld &on, const Actor &actor, const Set &set)
	    {
		    if (!set.script.empty() && !content.policyScripts.contains(set.script))
			    return Result::UnknownTarget;

		    // Not Sets' to refuse: a deleted player's ship is set flying itself whoever is aboard.
		    const entt::entity ship = identities.Find(Kind::Ship, set.shipId);
		    if (set.enabled && ship != entt::null && on.Registry().all_of<World::Parties>(ship) &&
		        World::Owns(on.Registry(), identities, actor.id, ship))
			    return Result::OnPolicy;
		    return Sets(on, identities, actor, set);
	    });
	requests.Register<SetRoute>(
	    std::string{kSetRoute}, kRouteVersion, Command::ActorKind::Principal,
	    [&identities, &content](SimWorld &on, const Actor &actor, const SetRoute &set)
	    { return SetsRoute(on, identities, content, actor, set); });
	requests.Register<Retire>(
	    std::string{kRetire}, kVersion, Command::ActorKind::Administrator,
	    [&identities](SimWorld &on, const Actor &, const Retire &retire)
	    { return Retired(on, identities, retire); });

	world.RegisterSystem(
	    {.name = std::string{kSystem},
	     .phase = Jettison::Ecs::TickPhase::Simulation,
	     // Nothing declared (Ecs::Access): the commands it runs (Requests::Act) create and destroy
	     // orders and bids, and change the service's running request.
	     .access = {},
	     .after = {std::string{Trade::kBrokers}},
	     .run = [rules, &world](entt::registry &, double) { Run(world, *rules); },
	     .before = {std::string{Jettison::Spatial::FrameIndices::kSystemName}}},
	    {.next = [](const SimWorld &target) { return RunNext(target); }});
	world.RegisterSystem(
	    {.name = std::string{kSeizureSystem},
	     .phase = Jettison::Ecs::TickPhase::Simulation,
	     // Nothing declared, for the same reasons as the policies' system.
	     .access = {},
	     .after = {std::string{Company::kBerthSystem}},
	     .run = [rules, &world](entt::registry &, double) { Seize(world, *rules); },
	     .before = {std::string{Trade::kObserve}}},
	    {.next = [rules](const SimWorld &target) { return SeizeNext(target, *rules); }});
	world.RegisterSystem(
	    {.name = std::string{kPurchaseSystem},
	     .phase = Jettison::Ecs::TickPhase::Simulation,
	     // Nothing declared: Company::Buy creates an organisation, and Requests::Act changes the
	     // service's running request.
	     .access = {},
	     .after = {std::string{kSeizureSystem}},
	     .run =
	         [rules, &world](entt::registry &, double)
	     {
		     if (!World::EndsPeriod(world.Clock().Step(), rules->daySteps))
			     return;
		     Purchase(world, *rules);
		     if (Content::SelectedScenario(rules->content).lending)
			     Lend(world, *rules);
	     },
	     .before = {std::string{Trade::kObserve}}},
	    {.next = [rules](const SimWorld &target) { return PurchaseNext(target, *rules); }});
}
} // namespace Manifest::Policy
