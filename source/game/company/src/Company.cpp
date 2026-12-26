#include <manifest/company/Company.h>

#include "Ports.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string_view>
#include <tuple>
#include <variant>
#include <vector>

#include <jettison/core/Assert.h>
#include <jettison/core/Text.h>
#include <jettison/dock/Docks.h>
#include <jettison/ecs/Scheduler.h>
#include <jettison/math/Integer.h>
#include <jettison/physics/Components.h>
#include <jettison/reflect/Reflect.h>
#include <jettison/sim/Order.h>
#include <jettison/sim/SimWorld.h>
#include <jettison/sim/Snapshot.h>
#include <jettison/time/FixedStep.h>

#include <manifest/content/Content.h>
#include <manifest/effects/ShipStats.h>
#include <manifest/trade/Trade.h>
#include <manifest/travel/Passengers.h>
#include <manifest/types/Units.h>
#include <manifest/world/FromContent.h>
#include <manifest/world/Haulage.h>
#include <manifest/world/LifeSupport.h>
#include <manifest/world/Markets.h>
#include <manifest/world/Passengers.h>
#include <manifest/world/Periods.h>
#include <manifest/world/State.h>
#include <manifest/world/World.h>

namespace Manifest::Company
{
namespace
{
using Command::Actor;
using Command::Result;
using Jettison::Math::Round;
using Jettison::Sim::SimWorld;
using Jettison::Time::kSecondsPerDay;
using World::Kind;


// UTF-8's continuation byte's top bits.
constexpr unsigned char kContinuationMask = 0xC0;
constexpr unsigned char kContinuation = 0x80;

// The control characters, Unicode's Cc: C0, DEL and C1.
constexpr char32_t kFirstPrintable = 0x20;
constexpr char32_t kDelete = 0x7F;
constexpr char32_t kLastC1 = 0x9F;

// The spaces a name is trimmed of: the ASCII space and the ideographic space a Japanese keyboard types.
constexpr std::array<std::string_view, 2> kSpaces{" ", "\u3000"};


std::string_view Trimmed(std::string_view name)
{
	for (bool trimmed = true; trimmed;)
	{
		trimmed = false;
		for (const std::string_view space : kSpaces)
		{
			while (name.starts_with(space))
			{
				name.remove_prefix(space.size());
				trimmed = true;
			}
			while (name.ends_with(space))
			{
				name.remove_suffix(space.size());
				trimmed = true;
			}
		}
	}
	return name;
}


// Why a company's or a ship's name, once trimmed, will not do (D-123); none when it will.
std::optional<Result> NameRefused(std::string_view name)
{
	if (name.empty())
		return Result::NameEmpty;
	const std::optional<std::u32string> points = Content::CodePoints(name);
	if (!points || std::ranges::any_of(
	                   *points, [](char32_t point)
	                   { return point < kFirstPrintable || (point >= kDelete && point <= kLastC1); }))
		return Result::NameNotPrintable;
	if (points->size() > kMaxNameCodePoints)
		return Result::NameTooLong;
	return std::nullopt;
}


// What the commands and the system run on: the fleet ships are parked through, the effect catalogue
// that says what a hull's systems make of it, and the scenario's items, the hulls, the game mode's
// skills, the offers of them, each venue's life-support connections and how much of the life-support
// goods a tote holds, looked up once.
struct Rules
{
	World::Identities &identities;
	const Travel::Fleet &fleet;
	const Content::ContentSet &content;
	const Content::ScenarioDefinition &scenario;
	World::FromContent<std::map<std::string, int, std::less<>>> connections;
	const Core::EffectCatalogue &catalogue = Core::EffectCatalogue::Default();
	std::map<std::string, const Core::ItemNode *, std::less<>> items;
	std::map<std::string, const Content::ShipClassSpec *, std::less<>> hulls;
	std::map<std::string, const Core::SkillNode *, std::less<>> skills;
	std::map<std::string, const Content::OfferDefinition *, std::less<>> offers;
	double oxygenPerTote{0.0};
	double cartridgesPerTote{0.0};
	double reactionMassPerTote{0.0};

	// What refuelling buys through (Trade::MakeBuyer), and what it is estimated with.
	Trade::Buyer buy{};
	Trade::BuyEstimator estimate{};

	// The berth fee is charged by the hour, and pricing and the fines run by the day.
	World::Periods periods;
};


// Whether a ship of the hull can carry the systems: each a Skill node of the game mode, of a ship
// effect, at most its maxTiers, the effect and the exclusive group of none another's, the hull with a
// slot for each effect, and each prerequisite fitted among them at its tier. What Upgrade fits, and
// what a save may hold.
bool Fits(const Rules &rules, const Content::ShipClassSpec &hull, const World::Systems &systems)
{
	const auto tierOf = [&systems](std::string_view skillId)
	{
		const auto fitted = std::ranges::find(systems.fitted, skillId, &World::Fitting::skillId);
		return fitted == systems.fitted.end() ? 0 : fitted->tier;
	};
	std::set<std::string_view> effects;
	std::set<std::string_view> groups;
	for (const World::Fitting &fitting : systems.fitted)
	{
		const auto found = rules.skills.find(fitting.skillId);
		if (found == rules.skills.end())
			return false;
		const Core::SkillNode &skill = *found->second;
		const Core::EffectDefinition *pEffect = rules.catalogue.Find(skill.targetEffectID);
		if (skill.nodeType != Core::NodeType::Skill || pEffect == nullptr ||
		    pEffect->domain != Core::EffectDomain::Ship)
			return false;
		const bool prepared = std::ranges::all_of(
		    skill.requiredSkills, [&tierOf](const Core::Prerequisite &prerequisite)
		    { return tierOf(prerequisite.nodeId) >= prerequisite.requiredTier; });
		const bool excluded =
		    !skill.exclusiveGroupId.empty() && !groups.insert(skill.exclusiveGroupId).second;
		if (fitting.tier > skill.maxTiers || !effects.insert(skill.targetEffectID).second || excluded ||
		    std::ranges::find(hull.fitableEffects, skill.targetEffectID) == hull.fitableEffects.end() ||
		    !prepared)
			return false;
	}
	return true;
}


// A ship's stat: its hull's with each system's effect at its tier, 0 for one it does not list; none
// for systems the hull cannot carry (Fits). A hull the content does not have has none of any, and
// carries no system.
std::optional<double> ShipStat(
    const Rules &rules, const World::Ship &ship, const World::Systems *pSystems, Core::EffectStat stat)
{
	const World::Systems none;
	const World::Systems &systems = pSystems ? *pSystems : none;
	const auto hull = rules.hulls.find(ship.hullId);
	if (hull == rules.hulls.end())
		return systems.fitted.empty() ? std::optional<double>{0.0} : std::nullopt;
	if (!Fits(rules, *hull->second, systems))
		return std::nullopt;
	std::map<std::string, int> tiers;
	for (const World::Fitting &fitting : systems.fitted)
		tiers[rules.skills.at(fitting.skillId)->targetEffectID] = fitting.tier;
	return Core::ShipStat(rules.catalogue, hull->second->baseStats, tiers, stat);
}


// The ship's hold (World::Identities::HoldOf): its CargoVolume (ShipStat).
std::optional<std::uint64_t> Hold(
    const Rules &rules, const World::Ship &ship, const World::Systems *pSystems)
{
	const std::optional<double> volume = ShipStat(rules, ship, pSystems, Core::EffectStat::CargoVolume);
	if (!volume)
		return std::nullopt;
	const double totes = *volume;

	// NaN fails the last comparison.
	if (totes < 0.0 || totes > static_cast<double>(Core::kMaxHoldTotes) || std::trunc(totes) != totes)
		return std::nullopt;
	return static_cast<std::uint64_t>(totes);
}


// The most fuel the ship holds (World::Identities::FuelTanksOf): its reaction mass tanks, its
// FuelCapacity (ShipStat) in tonnes, and its hull's pellet magazine; none for a capacity below 0 or
// not finite.
std::optional<World::Fuel> FuelTanks(
    const Rules &rules, const World::Ship &ship, const World::Systems *pSystems)
{
	const std::optional<double> tonnes =
	    ShipStat(rules, ship, pSystems, Core::EffectStat::FuelCapacity);

	// NaN fails the comparison.
	if (!tonnes || !(*tonnes >= 0.0) || !std::isfinite(*tonnes))
		return std::nullopt;
	const auto hull = rules.hulls.find(ship.hullId);
	return World::Fuel{
	    *tonnes * Core::kKilogramsPerTonne,
	    hull == rules.hulls.end() ? 0.0 : hull->second->pelletMagazine.value_or(0.0)};
}


// The ships connected to the venue's life support.
int Connected(const entt::registry &registry, std::string_view venueId)
{
	int connected = 0;
	for (const auto [entity, lifeSupport] : registry.view<const World::LifeSupport>().each())
		connected += lifeSupport.connectedTo == venueId ? 1 : 0;
	return connected;
}


// The systems bought for the ship, or the upgrades for the station by its market, none before the
// first.
std::span<const World::Fitting> Fitted(const entt::registry &registry, entt::entity holder)
{
	const auto *pSystems = registry.try_get<const World::Systems>(holder);
	return pSystems ? std::span<const World::Fitting>{pSystems->fitted}
	                : std::span<const World::Fitting>{};
}


// The operator's share of a sale into the station's account, up to the most one holds.
void CreditShare(
    entt::registry &registry, const Rules &rules, const std::string &venueId, std::int64_t share)
{
	std::int64_t &till =
	    registry.get<World::Account>(rules.identities.Find(Kind::VenueAccount, venueId)).balance;
	till += std::min(share, Core::kMaxCredits - till);
}


// A new ship of the hull for the company at the venue, as provisioning makes the starter, a claim a
// grant's and a purchase the buyer's: its life support, tanks and magazine full, parked on the pad,
// docked, and connected to the venue's life support where it may be.
void Commissioned(
    SimWorld &world, Rules &rules, const std::string &shipId, std::string name,
    const std::string &companyId, const std::string &hullId, const std::string &venueId,
    entt::entity pad, bool connected)
{
	entt::registry &registry = world.Registry();
	const entt::entity ship = rules.identities.MustCreate(world.Registry(), Kind::Ship, shipId);
	registry.emplace<World::Ship>(ship, companyId, hullId, venueId, std::move(name));
	registry.emplace<World::Cargo>(ship);
	const Content::ShipClassSpec &hull = *rules.hulls.at(hullId);
	registry.emplace<World::LifeSupport>(
	    ship, hull.oxygenTanks.value_or(std::vector<double>{}),
	    std::vector<double>(
	        static_cast<std::size_t>(hull.scrubberCartridges.value_or(0)),
	        rules.content.tuning.lifeSupport.cartridgeOccupantDays),
	    connected ? venueId : std::string{});
	const std::optional<World::Fuel> tanks = FuelTanks(rules, registry.get<World::Ship>(ship), nullptr);
	JETTISON_VERIFY(tanks.has_value());
	registry.emplace<World::Fuel>(ship, *tanks);
	rules.fleet.Park(world, ship, pad, hullId, companyId);
}


// The stargates from the starter venue's planet to each planet they lead to, the fewest.
std::map<std::string, int, std::less<>> GatesOut(const Content::ScenarioDefinition &scenario)
{
	const auto starter =
	    std::ranges::find(scenario.venues, scenario.starterVenue, &Content::VenueDefinition::venueId);
	const auto systemOf = [&](const std::string &planetId)
	{
		return std::ranges::find(scenario.planets, planetId, &Content::PlanetDefinition::planetId)
		    ->systemId;
	};
	std::map<std::string, int, std::less<>> gates{{starter->planetId, 0}};
	std::vector<std::string> reached{starter->planetId};
	for (std::size_t at = 0; at < reached.size(); ++at)
		for (const Content::LaneDefinition &lane : scenario.lanes)
			for (const auto &[from, to] :
			     {std::pair{lane.fromPlanetId, lane.toPlanetId},
			      std::pair{lane.toPlanetId, lane.fromPlanetId}})
				if (from == reached[at] && systemOf(from) != systemOf(to) &&
				    gates.emplace(to, gates.at(from) + 1).second)
					reached.push_back(to);
	return gates;
}


// Where the next new player starts: of the scenario's starter venues with a pad and a connection free,
// the one whose planet is least busy, each stargate out from the starter venue's planet counting as
// CompanyTuning::starterGateShare busier, the first in the scenario's order of those alike. How busy a
// planet is, is the ships docked at its venues or on their way there, over its venues' pads. The
// starter venue with none free.
std::string StartOf(const entt::registry &registry, const Rules &rules)
{
	const Content::ScenarioDefinition &scenario = rules.scenario;
	if (scenario.starterVenues.empty())
		return scenario.starterVenue;
	std::map<std::string, std::string, std::less<>> planetOf;
	std::map<std::string, double, std::less<>> pads;
	for (const Content::VenueDefinition &venue : scenario.venues)
	{
		// A port site has no pads until a company builds it (L05).
		if (!venue.site.empty())
			continue;
		planetOf[venue.venueId] = venue.planetId;
		pads[venue.planetId] += static_cast<double>(std::ranges::count(
		    rules.content.layouts.at(venue.layout).berths, false,
		    &Jettison::Dock::BerthLayout::display));
	}
	std::map<std::string, double, std::less<>> ships;
	for (const auto [entity, ship] : registry.view<const World::Ship>().each())
	{
		const auto *pJourney = registry.try_get<const World::Journey>(entity);
		const std::string &venueId = pJourney && !pJourney->Ended() ? pJourney->venueId : ship.dockedAt;
		// A ship at a port built on a site is on none of the pads counted.
		if (const auto planet = planetOf.find(venueId); planet != planetOf.end())
			++ships[planet->second];
	}

	const std::map<std::string, int, std::less<>> gates = GatesOut(scenario);
	std::vector<std::string> venues{scenario.starterVenue};
	for (const Content::VenueSelection &venue : scenario.starterVenues)
		venues.push_back(venue.venueId);
	std::string best;
	double least = 0.0;
	for (const std::string &venueId : venues)
	{
		if (rules.fleet.FreePad(registry, venueId, scenario.starterHull) == entt::null ||
		    Connected(registry, venueId) >= rules.connections->at(venueId))
			continue;
		const std::string &planetId = planetOf.at(venueId);
		const auto out = gates.find(planetId);
		const double busy =
		    ships[planetId] / pads.at(planetId) +
		    rules.content.tuning.company.starterGateShare *
		        static_cast<double>(out == gates.end() ? std::ssize(scenario.planets) : out->second);
		if (best.empty() || busy < least)
		{
			best = venueId;
			least = busy;
		}
	}
	return best.empty() ? scenario.starterVenue : best;
}


Result Provisioned(SimWorld &world, Rules &rules, const Provision &provision)
{
	// Admission's bound, so the principal made can act.
	if (provision.principalId.empty() || provision.principalId.size() > Command::kMaxActorIdBytes)
		return Result::MalformedPayload;
	const std::string_view companyName = Trimmed(provision.companyName);
	const std::string_view shipName = Trimmed(provision.shipName);
	if (const std::optional<Result> refused = NameRefused(companyName))
		return *refused;
	if (const std::optional<Result> refused = NameRefused(shipName))
		return *refused;
	World::Identities &identities = rules.identities;
	if (identities.Find(Kind::Principal, provision.principalId) != entt::null)
		return Result::AlreadyProvisioned;
	entt::registry &registry = world.Registry();
	const std::string venueId = StartOf(registry, rules);
	const entt::entity pad = rules.fleet.FreePad(registry, venueId, rules.scenario.starterHull);
	if (pad == entt::null)
		return Result::NoPadFree;
	if (Connected(registry, venueId) >= rules.connections->at(venueId))
		return Result::NoServiceFree;

	const std::string companyId = identities.MustIssue(Kind::Company);
	const std::string shipId = identities.MustIssue(Kind::Ship);
	const entt::entity principal =
	    identities.MustCreate(world.Registry(), Kind::Principal, provision.principalId);
	registry.emplace<World::Principal>(principal, provision.displayName);
	const entt::entity company = identities.MustCreate(world.Registry(), Kind::Company, companyId);
	registry.emplace<World::Company>(company, provision.principalId, std::string{companyName});
	registry.emplace<World::Stock>(company);
	registry.emplace<World::Account>(
	    identities.MustCreate(world.Registry(), Kind::CompanyAccount, companyId),
	    rules.content.tuning.company.startingCredits);
	world.Events().Emit(
	    World::Activity{
	        .what = "start",
	        .companyId = companyId,
	        .shipId = shipId,
	        .placeId = venueId,
	        .credits = rules.content.tuning.company.startingCredits});
	Commissioned(
	    world, rules, shipId, std::string{shipName}, companyId, rules.scenario.starterHull, venueId,
	    pad, true);
	return Result::Succeeded;
}


// The sender's company: the one its principal owns, a principal owning at most one (D-122), or null.
entt::entity CompanyOf(const entt::registry &registry, const Actor &actor)
{
	for (const auto [entity, owned] : registry.view<const World::Company>().each())
		if (owned.principalId == actor.id)
			return entity;
	return entt::null;
}


// The names of the company's ships.
std::vector<std::string> ShipNames(const entt::registry &registry, std::string_view companyId)
{
	std::vector<std::string> names;
	for (const auto [entity, ship] : registry.view<const World::Ship>().each())
		if (ship.companyId == companyId)
			names.push_back(ship.displayName);
	return names;
}


Result Claimed(SimWorld &world, Rules &rules, const Actor &actor, const Claim &claim)
{
	entt::registry &registry = world.Registry();
	const entt::entity company = CompanyOf(registry, actor);
	const auto grant =
	    std::ranges::find(rules.scenario.grants, claim.grantId, &Content::GrantDefinition::grantId);
	if (company == entt::null || grant == rules.scenario.grants.end())
		return Result::UnknownTarget;
	const std::string &companyId = registry.get<const World::Identity>(company).id;
	if (const auto *pClaims = registry.try_get<const World::Claims>(company);
	    pClaims && std::ranges::find(pClaims->grants, claim.grantId) != pClaims->grants.end())
		return Result::AlreadyClaimed;
	const entt::entity pad = rules.fleet.FreePad(registry, grant->venueId, grant->hullId);
	if (pad == entt::null)
		return Result::NoPadFree;
	World::Account &paying =
	    registry.get<World::Account>(rules.identities.Find(Kind::CompanyAccount, companyId));
	if (paying.balance < grant->price)
		return Result::InsufficientFunds;

	paying.balance -= grant->price;
	world.Events().Emit(
	    World::Activity{
	        .what = "ship",
	        .companyId = companyId,
	        .placeId = grant->venueId,
	        .credits = -grant->price});
	registry.get_or_emplace<World::Claims>(company).grants.push_back(claim.grantId);
	Commissioned(
	    world, rules, rules.identities.MustIssue(Kind::Ship),
	    NextShipName(
	        registry.get<const World::Company>(company).displayName, ShipNames(registry, companyId)),
	    companyId, grant->hullId, grant->venueId, pad,
	    Connected(registry, grant->venueId) < rules.connections->at(grant->venueId));
	return Result::Succeeded;
}


// Whether the venue's station has a dry dock, which ships are bought and sold at (D-208).
bool HasDryDock(const entt::registry &registry, const Rules &rules, const std::string &venueId)
{
	return World::Added(
	           rules.content, Fitted(registry, rules.identities.Find(Kind::Market, venueId)),
	           Core::EffectStat::YardDockThroughput) > 0.0;
}


Result ShipBought(SimWorld &world, Rules &rules, const Actor &actor, const BuyShip &buy)
{
	entt::registry &registry = world.Registry();
	const entt::entity company = CompanyOf(registry, actor);
	const entt::entity market = rules.identities.Find(Kind::Market, buy.venueId);
	const auto hull = rules.hulls.find(buy.hullId);
	if (company == entt::null || market == entt::null || hull == rules.hulls.end())
		return Result::UnknownTarget;
	if (std::ranges::find(rules.content.hullsForSale, buy.hullId) == rules.content.hullsForSale.end())
		return Result::NotForSale;
	if (!HasDryDock(registry, rules, buy.venueId))
		return Result::WrongVenue;
	const std::string companyId = registry.get<const World::Identity>(company).id;
	if (!World::AdmitsCompany(registry, rules.identities, rules.content, buy.venueId, companyId))
		return Result::NotAuthorised;
	const std::vector<std::string> names = ShipNames(registry, companyId);
	if (names.size() >= rules.content.tuning.company.mostShips)
		return Result::LimitReached;
	if (!Content::PadFits(rules.content, buy.venueId, buy.hullId))
		return Result::NoPadFits;
	const entt::entity pad = rules.fleet.FreePad(registry, buy.venueId, buy.hullId);
	if (pad == entt::null)
		return Result::NoPadFree;
	std::string name{Trimmed(buy.name)};
	if (name.empty())
		name = NextShipName(registry.get<const World::Company>(company).displayName, names);
	if (const std::optional<Result> refused = NameRefused(name))
		return *refused;
	const auto [price, share] =
	    HullPrice(rules.content, *hull->second, registry.get<World::Fees>(market).shipShareBps);
	if (buy.price != price)
		return Result::InvalidPrice;
	World::Account &account =
	    registry.get<World::Account>(rules.identities.Find(Kind::CompanyAccount, companyId));
	if (account.balance < price)
		return Result::InsufficientFunds;

	account.balance -= price;
	CreditShare(registry, rules, buy.venueId, share);
	const std::string shipId = rules.identities.MustIssue(Kind::Ship);
	world.Events().Emit(
	    World::Activity{
	        .what = "ship",
	        .companyId = companyId,
	        .shipId = shipId,
	        .placeId = buy.venueId,
	        .credits = -price});
	Commissioned(
	    world, rules, shipId, std::move(name), companyId, buy.hullId, buy.venueId, pad,
	    Connected(registry, buy.venueId) < rules.connections->at(buy.venueId));
	return Result::Succeeded;
}


// A founded region's new polity runs its planet's gates from here where a station of their operator's
// serves the region, the planet's main one (D-132).
void TakeGates(
    entt::registry &registry, const Rules &rules, const std::string &regionId,
    const std::string &organisationId, const std::string &companyId)
{
	const Content::ScenarioDefinition &scenario = Content::SelectedScenario(rules.content);
	const auto region =
	    std::ranges::find(scenario.regions, regionId, &Content::RegionDefinition::regionId);
	const auto planet = region == scenario.regions.end() ? scenario.planets.end()
	                                                     : std::ranges::find(
	                                                           scenario.planets, region->planetId,
	                                                           &Content::PlanetDefinition::planetId);
	if (planet == scenario.planets.end() || planet->gateOperatorId.empty() ||
	    std::ranges::none_of(
	        scenario.venues,
	        [&](const Content::VenueDefinition &venue)
	        {
		        return venue.operatorId == planet->gateOperatorId &&
		               std::ranges::find(
		                   venue.regions, regionId, &Content::RegionSelection::regionId) !=
		                   venue.regions.end();
	        }))
		return;
	for (auto [entity, fare] : registry.view<World::GateFare>().each())
		if (std::ranges::any_of(
		        scenario.lanes,
		        [&](const Content::LaneDefinition &lane)
		        {
			        return (lane.fromPlanetId == planet->planetId && lane.fromGate == fare.gateId) ||
			               (lane.toPlanetId == planet->planetId && lane.toGate == fare.gateId);
		        }))
		{
			fare.operatorId = organisationId;
			fare.companyId = companyId;
		}
}


// A region's public port, while its government runs it and no company (L85), run by its new government,
// on the terms and bookings it has.
void TakePort(
    entt::registry &registry, const Rules &rules, const std::string &regionId,
    const std::string &organisationId)
{
	for (const Content::VenueDefinition &venue : Content::SelectedScenario(rules.content).venues)
	{
		if (venue.site != regionId)
			continue;
		const auto *pOperation = registry.try_get<const World::Operation>(
		    rules.identities.Require(Kind::Market, venue.venueId));
		if (pOperation && pOperation->companyId.empty())
			registry.get<World::Broker>(rules.identities.Require(Kind::Broker, venue.venueId))
			    .operatorId = organisationId;
	}
}


Result Founded(SimWorld &world, const Rules &rules, const Actor &actor, const Found &found)
{
	entt::registry &registry = world.Registry();
	World::Identities &identities = rules.identities;
	const entt::entity region = identities.Find(Kind::Region, found.regionId);
	const entt::entity company = identities.Find(Kind::Company, found.companyId);
	if (region == entt::null || company == entt::null)
		return Result::UnknownTarget;
	if (registry.get<const World::Company>(company).principalId != actor.id)
		return Result::NotAuthorised;
	if (found.displayName.empty())
		return Result::MalformedPayload;
	if (!registry.get<const World::Region>(region).governorId.empty())
		return Result::Governed;
	if (World::GovernedBy(registry, identities, actor.id) > 0)
		return Result::AlreadyFounded;
	World::Account &paying =
	    registry.get<World::Account>(identities.Find(Kind::CompanyAccount, found.companyId));
	World::Account &treasury =
	    registry.get<World::Account>(identities.Find(Kind::PublicAccount, found.regionId));
	const std::int64_t price = rules.content.tuning.company.foundingPrice;
	if (paying.balance < price)
		return Result::InsufficientFunds;
	if (treasury.balance > Core::kMaxCredits - price)
		return Result::CapacityExceeded;

	const std::string organisationId = identities.MustIssue(Kind::Organisation);
	registry.emplace<World::Organisation>(
	    identities.MustCreate(world.Registry(), Kind::Organisation, organisationId),
	    Content::OrganisationKind::Polity, found.displayName, actor.id);
	registry.get<World::Region>(region).governorId = organisationId;
	registry.emplace_or_replace<World::Acquired>(region, found.companyId, world.Clock().Step());
	TakeGates(registry, rules, found.regionId, organisationId, found.companyId);
	paying.balance -= price;
	treasury.balance += price;
	world.Events().Emit(
	    World::Activity{
	        .what = "founding",
	        .companyId = found.companyId,
	        .placeId = found.regionId,
	        .credits = -price});
	return Result::Succeeded;
}


// The polity the principal directs, or null for none: one at most, founded or bought (D-147), its
// colonies' puppet governments aside (L87).
entt::entity PolityDirectedBy(const entt::registry &registry, const std::string &principalId)
{
	for (const auto [entity, organisation] : registry.view<const World::Organisation>().each())
		if (organisation.kind == Content::OrganisationKind::Polity &&
		    organisation.principalId == principalId && !registry.all_of<World::Puppet>(entity))
			return entity;
	return entt::null;
}


// Whether the company gained control of a region on the planet fewer than
// company.expansionCooldownDays ago (L87).
bool CoolingDown(
    const entt::registry &registry, const Rules &rules, std::string_view planetId,
    std::string_view companyId, std::uint64_t now)
{
	const std::uint64_t cooldown =
	    std::uint64_t{rules.content.tuning.company.expansionCooldownDays} * rules.periods.daySteps;
	for (const auto [entity, region, acquired] :
	     registry.view<const World::Region, const World::Acquired>().each())
		if (region.planetId == planetId && acquired.companyId == companyId &&
		    now < acquired.step + cooldown)
			return true;
	return false;
}


Result Bought(SimWorld &world, const Rules &rules, const Actor &actor, const Buy &buy)
{
	entt::registry &registry = world.Registry();
	World::Identities &identities = rules.identities;
	const entt::entity region = identities.Find(Kind::Region, buy.regionId);
	const entt::entity company = identities.Find(Kind::Company, buy.companyId);
	if (region == entt::null || company == entt::null)
		return Result::UnknownTarget;
	if (registry.get<const World::Company>(company).principalId != actor.id)
		return Result::NotAuthorised;
	const std::optional<std::int64_t> full = World::RegionPrice(
	    registry, identities, region, World::GovernedBy(registry, identities, actor.id));
	if (!full)
		return Result::NotForSale;
	const std::int64_t counted = World::DebtCounted(registry, region, buy.companyId, *full);
	const std::int64_t price = *full - counted;
	if (CoolingDown(
	        registry, rules, registry.get<const World::Region>(region).planetId, buy.companyId,
	        world.Clock().Step()))
		return Result::LimitReached;
	if (price > buy.most)
		return Result::InvalidPrice;
	World::Account &paying =
	    registry.get<World::Account>(identities.Find(Kind::CompanyAccount, buy.companyId));
	World::Account &treasury =
	    registry.get<World::Account>(identities.Find(Kind::PublicAccount, buy.regionId));
	if (paying.balance < price)
		return Result::InsufficientFunds;
	if (treasury.balance > Core::kMaxCredits - price)
		return Result::CapacityExceeded;

	std::string organisationId;
	if (const entt::entity polity = PolityDirectedBy(registry, actor.id); polity != entt::null)
		organisationId = registry.get<const World::Identity>(polity).id;
	else
	{
		organisationId = identities.MustIssue(Kind::Organisation);
		std::string name = registry.get<const World::Company>(company).displayName;
		registry.emplace<World::Organisation>(
		    identities.MustCreate(world.Registry(), Kind::Organisation, organisationId),
		    Content::OrganisationKind::Polity, std::move(name), actor.id);
	}
	registry.get<World::Region>(region).governorId = organisationId;
	registry.emplace_or_replace<World::Acquired>(region, buy.companyId, world.Clock().Step());
	TakeGates(registry, rules, buy.regionId, organisationId, buy.companyId);
	TakePort(registry, rules, buy.regionId, organisationId);
	paying.balance -= price;
	treasury.balance += price;
	if (counted > 0)
	{
		World::Repaid(
		    *std::ranges::find(
		        registry.get<World::Borrowing>(region).lines, buy.companyId,
		        &World::CreditLine::companyId),
		    counted);
		World::Tidy(registry, region);
	}
	world.Events().Emit(
	    World::Activity{
	        .what = "purchase",
	        .companyId = buy.companyId,
	        .placeId = buy.regionId,
	        .credits = -price});
	return Result::Succeeded;
}


// A polity's organisation entity, or null for none of that ID or one of another kind.
entt::entity PolityOf(const entt::registry &registry, const Rules &rules, const std::string &id)
{
	const entt::entity organisation = rules.identities.Find(Kind::Organisation, id);
	return organisation != entt::null && registry.get<const World::Organisation>(organisation).kind ==
	                                         Content::OrganisationKind::Polity
	           ? organisation
	           : entt::null;
}


// Whether the company owes the organisation a fine, which licenses it nothing till it is paid (D-140).
bool Owes(const entt::registry &registry, entt::entity company, const std::string &organisationId)
{
	const auto *pDebts = registry.try_get<const World::Debts>(company);
	return pDebts && std::ranges::find(pDebts->debts, organisationId, &World::Debt::organisationId) !=
	                     pDebts->debts.end();
}


Result Applied(SimWorld &world, const Rules &rules, const Actor &actor, const Apply &apply)
{
	entt::registry &registry = world.Registry();
	const entt::entity company = CompanyOf(registry, actor);
	const entt::entity polity = PolityOf(registry, rules, apply.organisationId);
	if (company == entt::null || polity == entt::null)
		return Result::UnknownTarget;
	const std::string &companyId = registry.get<const World::Identity>(company).id;
	if (!registry.get<const World::Organisation>(polity).principalId.empty())
		return Result::NotAuthorised;
	const auto *pHeld = registry.try_get<const World::Licences>(company);
	if (pHeld && std::ranges::find(pHeld->polities, apply.organisationId) != pHeld->polities.end())
		return Result::AlreadyLicensed;
	World::Account &paying =
	    registry.get<World::Account>(rules.identities.Find(Kind::CompanyAccount, companyId));
	const std::int64_t fee = rules.content.tuning.licence.feeCredits;
	if (paying.balance < fee || Owes(registry, company, apply.organisationId))
		return Result::InsufficientFunds;

	// The regions it governs, by ID, the fee shared evenly and the remainder to the first.
	std::vector<std::pair<std::string, World::Account *>> treasuries;
	for (const auto [entity, region, identity] :
	     registry.view<const World::Region, const World::Identity>().each())
		if (region.governorId == apply.organisationId)
			treasuries.emplace_back(
			    identity.id,
			    &registry.get<World::Account>(rules.identities.Find(Kind::PublicAccount, identity.id)));
	std::ranges::sort(treasuries, {}, &std::pair<std::string, World::Account *>::first);
	const auto shareOf = [&](std::size_t at) { return World::ShareOf(fee, treasuries.size(), at); };
	for (std::size_t at = 0; at < treasuries.size(); ++at)
		if (treasuries[at].second->balance > Core::kMaxCredits - shareOf(at))
			return Result::CapacityExceeded;

	paying.balance -= fee;
	world.Events().Emit(
	    World::Activity{
	        .what = "licence",
	        .companyId = companyId,
	        .placeId = apply.organisationId,
	        .credits = -fee});
	for (std::size_t at = 0; at < treasuries.size(); ++at)
		treasuries[at].second->balance += shareOf(at);
	registry.get_or_emplace<World::Licences>(company).polities.push_back(apply.organisationId);
	return Result::Succeeded;
}


Result LicenceSet(SimWorld &world, const Rules &rules, const Actor &actor, const SetLicence &set)
{
	entt::registry &registry = world.Registry();
	const entt::entity polity = PolityOf(registry, rules, set.organisationId);
	const entt::entity company = rules.identities.Find(Kind::Company, set.companyId);
	if (polity == entt::null || company == entt::null)
		return Result::UnknownTarget;
	if (registry.get<const World::Organisation>(polity).principalId != actor.id)
		return Result::NotAuthorised;
	if (!set.granted)
	{
		Revoke(world, rules.identities, rules.content, set.companyId, set.organisationId);
		return Result::Succeeded;
	}
	if (Owes(registry, company, set.organisationId))
		return Result::InsufficientFunds;
	World::Licences &held = registry.get_or_emplace<World::Licences>(company);
	if (std::ranges::find(held.polities, set.organisationId) == held.polities.end())
		held.polities.push_back(set.organisationId);
	return Result::Succeeded;
}


// The sender's company's ship, or why a command on it is refused.
std::variant<entt::entity, Result> Owned(
    const entt::registry &registry, const Rules &rules, const Actor &actor, const std::string &shipId)
{
	const entt::entity ship = rules.identities.Find(Kind::Ship, shipId);
	if (ship == entt::null)
		return Result::UnknownTarget;
	if (!World::Owns(registry, rules.identities, actor.id, ship))
		return Result::NotAuthorised;
	return ship;
}


Result Moved(SimWorld &world, const Rules &rules, const Actor &actor, const Move &move, bool aboard)
{
	entt::registry &registry = world.Registry();
	const auto owned = Owned(registry, rules, actor, move.shipId);
	if (const Result *refused = std::get_if<Result>(&owned))
		return *refused;
	const entt::entity shipEntity = std::get<entt::entity>(owned);
	const World::Ship &ship = registry.get<World::Ship>(shipEntity);
	const entt::entity company = rules.identities.Find(Kind::Company, ship.companyId);
	if (ship.dockedAt.empty())
		return Result::NotDocked;
	if (World::SettingOut(registry, shipEntity))
		return Result::Travelling;
	if (ship.dockedAt != move.venueId)
		return Result::WrongVenue;
	const auto item = rules.items.find(move.itemId);
	if (item == rules.items.end())
		return Result::UnknownTarget;
	if (move.totes == 0)
		return Result::InvalidQuantity;

	World::Stock &stock = registry.get<World::Stock>(company);
	World::Cargo &cargo = registry.get<World::Cargo>(shipEntity);
	const World::HoldingKey key{move.venueId, move.itemId};
	const auto holding = std::ranges::lower_bound(stock.holdings, key, {}, World::KeyOf);
	const bool held = holding != stock.holdings.end() && World::KeyOf(*holding) == key;
	const auto lot =
	    std::ranges::lower_bound(cargo.lots, move.itemId, std::less<>{}, &World::Lot::itemId);
	const bool carried = lot != cargo.lots.end() && lot->itemId == move.itemId;

	if (aboard)
	{
		if (!held || holding->available < move.totes)
			return Result::InsufficientStock;
		if (move.totes > rules.identities.Room(registry, shipEntity, move.itemId))
			return Result::CapacityExceeded;

		holding->available -= move.totes;
		if (holding->available == 0 && holding->reserved == 0)
			stock.holdings.erase(holding);
		if (carried)
			lot->totes += move.totes;
		else
			cargo.lots.insert(lot, {move.itemId, move.totes});
		return Result::Succeeded;
	}

	if (!carried || lot->totes < move.totes)
		return Result::InsufficientStock;

	// A resting buy order keeps room for what it may still fill.
	std::uint64_t warehoused = held ? holding->available + holding->reserved : 0;
	for (const auto [entity, order] : registry.view<const World::Order>().each())
		if (order.side == World::Side::Buy && order.ownerKind == Kind::Company &&
		    order.ownerId == ship.companyId && order.venueId == move.venueId &&
		    order.itemId == move.itemId)
			warehoused += order.remaining;
	if (warehoused > Core::kMaxWarehouseTotes || move.totes > Core::kMaxWarehouseTotes - warehoused)
		return Result::CapacityExceeded;

	lot->totes -= move.totes;
	if (lot->totes == 0)
		cargo.lots.erase(lot);
	if (held)
		holding->available += move.totes;
	else
		stock.holdings.insert(holding, {move.venueId, move.itemId, move.totes, 0});
	return Result::Succeeded;
}


// A move the venue's warehouse is paid for (L49), as a refuel's own is not.
Result Handled(SimWorld &world, const Rules &rules, const Actor &actor, const Move &move, bool aboard)
{
	const Result moved = Moved(world, rules, actor, move, aboard);
	if (moved == Result::Succeeded)
		World::PayHandling(
		    world, rules.identities, rules.content, rules.identities.Find(Kind::Ship, move.shipId),
		    move.itemId, move.totes);
	return moved;
}


// Takes the quantity of the item from the hold, at most Aboard's: its opened tote's first, then whole
// totes opened one at a time. What the last tote opened has left stays opened, unless it is below
// `least`, which is thrown away. The totes used up, raised as Trade::Consumed.
void Take(
    SimWorld &world, World::Cargo &cargo, const std::string &itemId, double perTote, double quantity,
    double least)
{
	const auto opened =
	    std::ranges::lower_bound(cargo.opened, itemId, std::less<>{}, &World::Opened::itemId);
	const bool wasOpened = opened != cargo.opened.end() && opened->itemId == itemId;
	double left = wasOpened ? opened->quantity : 0.0;
	const auto lot = std::ranges::find(cargo.lots, itemId, &World::Lot::itemId);
	const std::uint64_t before = lot == cargo.lots.end() ? 0 : lot->totes;
	while (left < quantity && lot != cargo.lots.end() && lot->totes > 0)
	{
		--lot->totes;
		left += perTote;
	}
	std::uint64_t used = (wasOpened ? 1 : 0) + (lot == cargo.lots.end() ? 0 : before - lot->totes);
	if (lot != cargo.lots.end() && lot->totes == 0)
		cargo.lots.erase(lot);
	left = std::max(0.0, left - quantity);
	if (left > 0.0 && left >= least)
	{
		--used;
		if (wasOpened)
			opened->quantity = left;
		else
			cargo.opened.insert(opened, {itemId, left});
	}
	else if (wasOpened)
		cargo.opened.erase(opened);
	if (used > 0)
		world.Events().Emit(Trade::Consumed{itemId, used});
}


Result Refilled(SimWorld &world, const Rules &rules, const Actor &actor, const Service &service)
{
	entt::registry &registry = world.Registry();
	const auto owned = Owned(registry, rules, actor, service.shipId);
	if (const Result *refused = std::get_if<Result>(&owned))
		return *refused;
	const entt::entity ship = std::get<entt::entity>(owned);
	World::LifeSupport &lifeSupport = registry.get<World::LifeSupport>(ship);
	const std::vector<double> capacities = World::OxygenTanks(
	    rules.content, *rules.hulls.at(registry.get<World::Ship>(ship).hullId), Fitted(registry, ship));
	JETTISON_VERIFY(capacities.size() == lifeSupport.tanks.size());
	double room = 0.0;
	for (std::size_t tank = 0; tank < capacities.size(); ++tank)
		room += capacities[tank] - lifeSupport.tanks[tank];
	if (room <= 0.0)
		return Result::CapacityExceeded;
	World::Cargo &cargo = registry.get<World::Cargo>(ship);
	const std::string &oxygen = rules.content.tuning.lifeSupport.oxygenItemId;
	const double aboard = World::Aboard(cargo, oxygen, rules.oxygenPerTote);
	if (aboard <= 0.0)
		return Result::InsufficientStock;

	double given = std::min(room, aboard);
	Take(world, cargo, oxygen, rules.oxygenPerTote, given, 0.0);
	for (std::size_t tank = 0; tank < capacities.size() && given > 0.0; ++tank)
	{
		const double space = capacities[tank] - lifeSupport.tanks[tank];
		const double poured = std::min(space, given);
		lifeSupport.tanks[tank] = poured == space ? capacities[tank] : lifeSupport.tanks[tank] + poured;
		given -= poured;
	}
	return Result::Succeeded;
}


Result Replaced(SimWorld &world, const Rules &rules, const Actor &actor, const Service &service)
{
	entt::registry &registry = world.Registry();
	const auto owned = Owned(registry, rules, actor, service.shipId);
	if (const Result *refused = std::get_if<Result>(&owned))
		return *refused;
	const entt::entity ship = std::get<entt::entity>(owned);
	World::LifeSupport &lifeSupport = registry.get<World::LifeSupport>(ship);
	if (lifeSupport.cartridges.empty())
		return Result::CapacityExceeded;
	World::Cargo &cargo = registry.get<World::Cargo>(ship);
	const std::string &cartridge = rules.content.tuning.lifeSupport.cartridgeItemId;
	if (World::Aboard(cargo, cartridge, rules.cartridgesPerTote) < 1.0)
		return Result::InsufficientStock;

	// A piece is a whole cartridge: less than one left of a tote is none.
	Take(world, cargo, cartridge, rules.cartridgesPerTote, 1.0, 1.0);
	*std::ranges::min_element(lifeSupport.cartridges) =
	    rules.content.tuning.lifeSupport.cartridgeOccupantDays;
	return Result::Succeeded;
}


// Exchange, from the ship's company, checked before it writes: the whole totes of oxygen its stock at
// the venue lacks for a full tank bought, all or none, as the last check, then the tank swapped.
Result Exchanged(SimWorld &world, const Rules &rules, const Actor &actor, const Service &service)
{
	entt::registry &registry = world.Registry();
	const auto owned = Owned(registry, rules, actor, service.shipId);
	if (const Result *refused = std::get_if<Result>(&owned))
		return *refused;
	const entt::entity ship = std::get<entt::entity>(owned);
	const World::Ship &record = registry.get<World::Ship>(ship);
	if (record.dockedAt.empty())
		return Result::NotDocked;
	if (World::SettingOut(registry, ship))
		return Result::Travelling;
	const std::string &venueId = record.dockedAt;
	const std::string &oxygen = rules.content.tuning.lifeSupport.oxygenItemId;
	const auto venue =
	    std::ranges::find(rules.scenario.venues, venueId, &Content::VenueDefinition::venueId);
	if (venue == rules.scenario.venues.end() ||
	    std::ranges::find(venue->market, oxygen, &Content::MarketEntry::itemId) == venue->market.end())
		return Result::WrongVenue;
	const std::vector<double> capacities =
	    World::OxygenTanks(rules.content, *rules.hulls.at(record.hullId), Fitted(registry, ship));
	const std::vector<double> &tanks = registry.get<const World::LifeSupport>(ship).tanks;
	JETTISON_VERIFY(capacities.size() == tanks.size());
	const auto emptiest = std::ranges::min_element(tanks);
	if (emptiest == tanks.end())
		return Result::CapacityExceeded;
	const auto tank = static_cast<std::size_t>(emptiest - tanks.begin());
	if (*emptiest >= capacities[tank])
		return Result::CapacityExceeded;
	const double full = capacities[tank];
	const double returned = *emptiest;

	const Content::LifeSupportTuning &tuning = rules.content.tuning.lifeSupport;
	const entt::entity company = rules.identities.Find(Kind::Company, record.companyId);
	const entt::entity account = rules.identities.Require(Kind::CompanyAccount, record.companyId);
	const entt::entity paid = rules.identities.Require(Kind::VenueAccount, venueId);
	const std::int64_t funds = registry.get<const World::Account>(account).balance;
	if (funds < tuning.exchangeFee)
		return Result::InsufficientFunds;
	if (tuning.exchangeFee > Core::kMaxCredits - registry.get<const World::Account>(paid).balance)
		return Result::InvalidQuantity;

	// The oxygen the company has there, then the whole totes it holds once the tank is swapped: what it
	// has, the totes bought, less the full tank and with the returned tank's oxygen.
	const World::Stock &stock = registry.get<const World::Stock>(company);
	const auto byKey = [](const World::Loose &loose) { return std::tie(loose.venueId, loose.itemId); };
	const auto loose = std::ranges::lower_bound(stock.loose, std::tie(venueId, oxygen), {}, byKey);
	const double kept = loose != stock.loose.end() && byKey(*loose) == std::tie(venueId, oxygen)
	                        ? loose->quantity
	                        : 0.0;
	const World::Holding *pHolding = World::Find(stock.holdings, venueId, oxygen);
	const std::uint64_t available = pHolding ? pHolding->available : 0;
	const double have = kept + static_cast<double>(available) * rules.oxygenPerTote;
	const auto buying =
	    have >= full ? 0 : static_cast<std::uint64_t>(std::ceil((full - have) / rules.oxygenPerTote));
	const double after = have + static_cast<double>(buying) * rules.oxygenPerTote - full + returned;
	const auto whole = static_cast<std::uint64_t>(std::floor(after / rules.oxygenPerTote));
	std::uint64_t committed = pHolding ? pHolding->reserved : 0;
	for (const auto [entity, order] : registry.view<const World::Order>().each())
		if (order.side == World::Side::Buy && order.ownerKind == Kind::Company &&
		    order.ownerId == record.companyId && order.venueId == venueId && order.itemId == oxygen)
			committed += order.remaining;
	if (committed > Core::kMaxWarehouseTotes ||
	    std::max(whole, available + buying) > Core::kMaxWarehouseTotes - committed)
		return Result::CapacityExceeded;

	if (buying > 0 &&
	    rules.buy(world, record.companyId, venueId, oxygen, buying, funds - tuning.exchangeFee, true) ==
	        0)
	{
		std::uint64_t offered = 0;
		for (const entt::entity entity : World::Listing(registry, venueId, oxygen))
			if (const auto &ask = registry.get<const World::Order>(entity);
			    ask.side == World::Side::Sell &&
			    (ask.expiresStep == 0 || world.Clock().Step() < ask.expiresStep))
				offered += ask.remaining;
		return offered < buying ? Result::InsufficientStock : Result::InsufficientFunds;
	}

	World::Stock &held = registry.get<World::Stock>(company);
	const World::HoldingKey key{venueId, oxygen};
	auto holding = std::ranges::lower_bound(held.holdings, key, {}, World::KeyOf);
	if (holding == held.holdings.end() || World::KeyOf(*holding) != key)
		holding = held.holdings.insert(holding, {venueId, oxygen, 0, 0});
	holding->available = whole;
	if (holding->available == 0 && holding->reserved == 0)
		held.holdings.erase(holding);
	const double left = after - static_cast<double>(whole) * rules.oxygenPerTote;
	auto at = std::ranges::lower_bound(held.loose, std::tie(venueId, oxygen), {}, byKey);
	const bool was = at != held.loose.end() && byKey(*at) == std::tie(venueId, oxygen);
	if (left > 0.0)
	{
		if (was)
			at->quantity = left;
		else
			held.loose.insert(at, {venueId, oxygen, left});
	}
	else if (was)
		held.loose.erase(at);

	registry.get<World::Account>(account).balance -= tuning.exchangeFee;
	registry.get<World::Account>(paid).balance += tuning.exchangeFee;
	World::LifeSupport &lifeSupport = registry.get<World::LifeSupport>(ship);
	lifeSupport.tanks[tank] = full;
	lifeSupport.servicedUntil =
	    world.Clock().Step() +
	    static_cast<std::uint64_t>(std::ceil(tuning.exchangeSeconds / world.FixedStep()));
	return Result::Succeeded;
}


// What a journey's refuelling is to buy at the venue the ship is docked at (SetRefuel): the most each
// fuel tank holds, the whole totes of reaction mass with room in the tanks, and the totes of pellets
// the magazine's room needs, less those aboard, as far as the hold has room for them; with how the
// drive's pellets are bought and carried, by their item's unit, a magazine being in kilograms.
struct Refill
{
	World::Fuel tanks{};
	std::uint64_t massTotes{0};
	std::uint64_t pelletTotes{0};
	std::string pellets;
	double pelletsPerTote{0.0};
	double kilogramsPerUnit{0.0};
	bool byTheUnit{false};

	// The units the magazine takes of those aboard, with that much room left in it: whole ones of an
	// item traded by the unit, as far as they fit.
	double Given(double space, double aboard) const
	{
		return std::min(byTheUnit ? std::floor(space / kilogramsPerUnit) : space, aboard);
	}
};


// None for a ship that does not refuel, with no tanks, or not docked.
std::optional<Refill> RefillOf(const entt::registry &registry, const Rules &rules, entt::entity ship)
{
	if (const auto *pRefuel = registry.try_get<const World::Refuel>(ship); pRefuel && !pRefuel->enabled)
		return std::nullopt;
	const World::Ship &record = registry.get<const World::Ship>(ship);
	const auto *pSystems = registry.try_get<const World::Systems>(ship);
	const std::optional<World::Fuel> tanks = rules.identities.FuelTanks(record, pSystems);
	const auto *pHeld = registry.try_get<const World::Fuel>(ship);
	if (!tanks || !pHeld || record.dockedAt.empty())
		return std::nullopt;
	const Content::DriveDefinition *pClass = Content::DriveOf(rules.content, record.hullId);
	JETTISON_VERIFY(pClass != nullptr);
	const Core::ItemNode &item = Content::PelletItem(rules.content, *pClass);
	Refill refill{
	    .tanks = *tanks,
	    .pellets = pClass->pelletItemId,
	    .pelletsPerTote = Content::UnitsPerTote(item),
	    .kilogramsPerUnit = Content::KilogramsPerUnit(item),
	    .byTheUnit = item.unitType != Core::TradeUnit::Kilogram};
	refill.massTotes = static_cast<std::uint64_t>(std::clamp(
	    std::floor((tanks->reactionMass - pHeld->reactionMass) / rules.reactionMassPerTote), 0.0,
	    static_cast<double>(Core::kMaxWarehouseTotes)));
	const World::Cargo &cargo = registry.get<const World::Cargo>(ship);
	refill.pelletTotes = std::min(
	    PelletTotes(
	        rules.content.tuning.fuel, tanks->pellets, pHeld->pellets,
	        World::Aboard(cargo, refill.pellets, refill.pelletsPerTote) * refill.kilogramsPerUnit,
	        refill.pelletsPerTote * refill.kilogramsPerUnit),
	    rules.identities.Room(registry, ship, refill.pellets));
	return refill;
}


// What that refuelling would leave aboard, priced at the venue's asks and nothing bought.
Travel::Refuelling RefuelEstimate(
    const SimWorld &world, const Rules &rules, entt::entity ship, std::int64_t reserve)
{
	const entt::registry &registry = world.Registry();
	const auto *pHeld = registry.try_get<const World::Fuel>(ship);
	Travel::Refuelling left{pHeld ? *pHeld : World::Fuel{}, 0.0};
	const std::optional<Refill> refill = RefillOf(registry, rules, ship);
	if (!refill)
		return left;
	const World::Ship &record = registry.get<const World::Ship>(ship);
	const std::int64_t budget =
	    registry
	        .get<const World::Account>(rules.identities.Require(Kind::CompanyAccount, record.companyId))
	        .balance -
	    reserve;
	const Trade::BuyEstimate mass = rules.estimate(
	    world, record.companyId, record.dockedAt, rules.content.tuning.fuel.reactionMassItemId,
	    refill->massTotes, budget);
	const Trade::BuyEstimate pellets = rules.estimate(
	    world, record.companyId, record.dockedAt, refill->pellets, refill->pelletTotes,
	    budget - mass.credits);
	const double massBought = static_cast<double>(mass.totes) * rules.reactionMassPerTote;
	const double pelletsBought = static_cast<double>(pellets.totes) * refill->pelletsPerTote;
	const double given = refill->Given(
	    refill->tanks.pellets - left.fuel.pellets,
	    World::Aboard(registry.get<const World::Cargo>(ship), refill->pellets, refill->pelletsPerTote) +
	        pelletsBought);
	left.fuel.reactionMass = std::min(refill->tanks.reactionMass, left.fuel.reactionMass + massBought);
	left.fuel.pellets = std::min(
	    refill->tanks.pellets, left.fuel.pellets + std::max(0.0, given) * refill->kilogramsPerUnit);
	left.tonnes = (massBought + pelletsBought * refill->kilogramsPerUnit) / Core::kKilogramsPerTonne;
	return left;
}


// A journey's refuelling at the venue the ship is docked at (SetRefuel), within its company's account
// less the reserve.
void Refuelled(SimWorld &world, const Rules &rules, entt::entity ship, std::int64_t reserve)
{
	entt::registry &registry = world.Registry();
	const std::optional<Refill> refill = RefillOf(registry, rules, ship);
	if (!refill)
		return;
	const World::Ship &record = registry.get<World::Ship>(ship);
	const World::Fuel &tanks = refill->tanks;
	const entt::entity company = rules.identities.Find(Kind::Company, record.companyId);
	const entt::entity account = rules.identities.Find(Kind::CompanyAccount, record.companyId);
	JETTISON_VERIFY(company != entt::null && account != entt::null);
	const auto budget = [&] { return registry.get<World::Account>(account).balance - reserve; };
	const Content::FuelTuning &fuel = rules.content.tuning.fuel;
	const std::string &pellets = refill->pellets;
	const double pelletsPerTote = refill->pelletsPerTote;

	// Whole totes of reaction mass, straight from the warehouse into the tanks.
	if (const std::uint64_t totes = refill->massTotes; totes > 0)
		if (const std::uint64_t bought = rules.buy(
		        world, record.companyId, record.dockedAt, fuel.reactionMassItemId, totes, budget(),
		        false);
		    bought > 0)
		{
			World::Stock &stock = registry.get<World::Stock>(company);
			const World::HoldingKey key{record.dockedAt, fuel.reactionMassItemId};
			const auto holding = std::ranges::lower_bound(stock.holdings, key, {}, World::KeyOf);
			JETTISON_VERIFY(
			    holding != stock.holdings.end() && World::KeyOf(*holding) == key &&
			    holding->available >= bought);
			holding->available -= bought;
			if (holding->available == 0 && holding->reserved == 0)
				stock.holdings.erase(holding);
			world.Events().Emit(Trade::Consumed{fuel.reactionMassItemId, bought, record.dockedAt});
			World::Fuel &held = registry.get<World::Fuel>(ship);
			held.reactionMass = std::min(
			    tanks.reactionMass,
			    held.reactionMass + (static_cast<double>(bought) * rules.reactionMassPerTote));
		}

	// The totes of pellets, loaded as Load would.
	const std::uint64_t wanted = refill->pelletTotes;
	if (wanted > 0)
		if (const std::uint64_t bought =
		        rules.buy(world, record.companyId, record.dockedAt, pellets, wanted, budget(), false);
		    bought > 0)
		{
			const Actor owner{
			    Command::ActorKind::Principal, registry.get<World::Company>(company).principalId};
			const Move move{registry.get<World::Identity>(ship).id, record.dockedAt, pellets, bought};
			JETTISON_VERIFY(Moved(world, rules, owner, move, true) == Result::Succeeded);
		}

	// The magazine filled from the hold, a tote opened at a time.
	World::Cargo &cargo = registry.get<World::Cargo>(ship);
	World::Fuel &held = registry.get<World::Fuel>(ship);
	const double space = tanks.pellets - held.pellets;
	if (const double given = refill->Given(space, World::Aboard(cargo, pellets, pelletsPerTote));
	    given > 0.0)
	{
		Take(world, cargo, pellets, pelletsPerTote, given, 0.0);
		held.pellets = given == space
		                   ? tanks.pellets
		                   : std::min(tanks.pellets, held.pellets + given * refill->kilogramsPerUnit);

		// The sealed totes opened leave a job's lot of pellets, after any aboard beyond it.
		if (auto *pJob = registry.try_get<World::Job>(ship); pJob != nullptr)
			World::ReconcileLot(*pJob, cargo);
	}
}


Result RefuelSet(SimWorld &world, const Rules &rules, const Actor &actor, const SetRefuel &set)
{
	entt::registry &registry = world.Registry();
	const auto owned = Owned(registry, rules, actor, set.shipId);
	if (const Result *refused = std::get_if<Result>(&owned))
		return *refused;
	registry.emplace_or_replace<World::Refuel>(std::get<entt::entity>(owned), set.enabled);
	return Result::Succeeded;
}


// What is fitted once the offer's tier is, the next above the one fitted and at most the offer's; why
// not, otherwise.
std::variant<Result, World::Systems> NextTier(
    const World::Systems *pSystems, const Content::OfferDefinition &offer, std::uint32_t tier)
{
	if (tier == 0)
		return Result::InvalidQuantity;
	World::Systems systems = pSystems ? *pSystems : World::Systems{};
	auto at = std::ranges::lower_bound(systems.fitted, offer.skillId, {}, &World::Fitting::skillId);
	if (at == systems.fitted.end() || at->skillId != offer.skillId)
		at = systems.fitted.insert(at, {offer.skillId, 0});
	const auto fitted = static_cast<std::uint32_t>(at->tier);
	if (tier <= fitted)
		return Result::AlreadyFitted;
	if (tier != fitted + 1 || tier > static_cast<std::uint32_t>(offer.maxTier))
		return Result::NotFittable;
	at->tier = static_cast<int>(tier);
	return systems;
}


Result Upgraded(SimWorld &world, const Rules &rules, const Actor &actor, const Upgrade &upgrade)
{
	entt::registry &registry = world.Registry();
	const auto owned = Owned(registry, rules, actor, upgrade.shipId);
	if (const Result *refused = std::get_if<Result>(&owned))
		return *refused;
	const entt::entity shipEntity = std::get<entt::entity>(owned);
	const auto offer = rules.offers.find(upgrade.offerId);
	if (offer == rules.offers.end() || offer->second->target != Content::OfferTarget::Ship)
		return Result::UnknownTarget;
	const World::Ship &ship = registry.get<World::Ship>(shipEntity);
	if (ship.dockedAt.empty())
		return Result::NotDocked;
	if (World::SettingOut(registry, shipEntity))
		return Result::Travelling;
	const std::span<const World::Fitting> station =
	    Fitted(registry, rules.identities.Find(Kind::Market, ship.dockedAt));
	if (World::Added(rules.content, station, Core::EffectStat::YardFitSlots) <= 0.0)
		return Result::WrongVenue;
	const Content::OfferDefinition &terms = *offer->second;
	auto next = NextTier(registry.try_get<World::Systems>(shipEntity), terms, upgrade.tier);
	if (const Result *refused = std::get_if<Result>(&next))
		return *refused;
	World::Systems &systems = std::get<World::Systems>(next);
	const auto hull = rules.hulls.find(ship.hullId);
	if (hull == rules.hulls.end() || !Fits(rules, *hull->second, systems))
		return Result::NotFittable;

	// A system that took room away could leave the cargo aboard more than the hold.
	const std::optional<std::uint64_t> hold = Hold(rules, ship, &systems);
	if (!hold || *hold * Core::kLitresPerTote < rules.identities.Laden(registry, shipEntity))
		return Result::CapacityExceeded;
	const auto [price, share] = UpgradePrice(
	    rules.content, terms, station,
	    registry.get<World::Fees>(rules.identities.Find(Kind::Market, ship.dockedAt)).upgradeShareBps);
	if (upgrade.price != price)
		return Result::InvalidPrice;
	World::Account &account =
	    registry.get<World::Account>(rules.identities.Find(Kind::CompanyAccount, ship.companyId));
	if (account.balance < price)
		return Result::InsufficientFunds;

	account.balance -= price;
	CreditShare(registry, rules, ship.dockedAt, share);

	// The tanks its Life Support adds arrive empty.
	if (auto *pSupport = registry.try_get<World::LifeSupport>(shipEntity))
		pSupport->tanks.resize(
		    World::OxygenTanks(rules.content, *hull->second, systems.fitted).size(), 0.0);
	world.Events().Emit(
	    World::Activity{
	        .what = "fitting",
	        .companyId = ship.companyId,
	        .shipId = upgrade.shipId,
	        .placeId = ship.dockedAt,
	        .credits = -price});
	registry.emplace_or_replace<World::Systems>(shipEntity, std::move(systems));
	return Result::Succeeded;
}


// Whether something of the ship's own would go unsettled with it: cargo, which is its company's or
// freight's, its passengers, what it owes, a booking or a freight contract still open, or a raid's
// claim unpaid. An opened tote is none: nothing unloads one.
bool Encumbered(const entt::registry &registry, entt::entity ship)
{
	const auto *pArrears = registry.try_get<const World::Arrears>(ship);
	const auto *pDamage = registry.try_get<const World::Damage>(ship);
	const auto *pBooking = registry.try_get<const World::Booking>(ship);
	const auto *pInsurance = registry.try_get<const World::Insurance>(ship);
	const auto freights = registry.view<const World::Freight>();
	const std::string &shipId = registry.get<const World::Identity>(ship).id;
	return !registry.get<const World::Cargo>(ship).lots.empty() ||
	       registry.all_of<World::Parties>(ship) || (pArrears && pArrears->owed > 0) ||
	       (pDamage && pDamage->bill > 0) || (pBooking && pBooking->Open()) ||
	       (pInsurance && pInsurance->claim > 0) ||
	       std::ranges::any_of(
	           freights,
	           [&](entt::entity entity)
	           {
		           const World::Freight &freight = freights.get<const World::Freight>(entity);
		           return freight.state == World::TenderState::Awarded && freight.shipId == shipId;
	           });
}


// RenameShip, a player's or an administrator's by the actor's kind.
Result ShipRenamed(SimWorld &world, const Rules &rules, const Actor &actor, const RenameShip &rename)
{
	entt::registry &registry = world.Registry();
	const bool administrator = actor.kind == Command::ActorKind::Administrator;
	const entt::entity entity = rules.identities.Find(Kind::Ship, rename.shipId);
	if (entity == entt::null)
		return Result::UnknownTarget;
	auto &ship = registry.get<World::Ship>(entity);
	if (!administrator)
	{
		if (const auto owned = Owned(registry, rules, actor, rename.shipId);
		    const Result *refused = std::get_if<Result>(&owned))
			return *refused;
		if (ship.nameLocked)
			return Result::NameLocked;
	}
	const std::string_view name = Trimmed(rename.name);
	if (const std::optional<Result> refused = NameRefused(name))
		return *refused;
	ship.displayName = name;
	ship.nameLocked = administrator || ship.nameLocked;
	return Result::Succeeded;
}


Result ShipSold(SimWorld &world, const Rules &rules, const Actor &actor, const SellShip &sell)
{
	entt::registry &registry = world.Registry();
	const auto owned = Owned(registry, rules, actor, sell.shipId);
	if (const Result *refused = std::get_if<Result>(&owned))
		return *refused;
	const entt::entity ship = std::get<entt::entity>(owned);
	const World::Ship record = registry.get<const World::Ship>(ship);
	if (record.dockedAt.empty())
		return Result::NotDocked;
	if (World::SettingOut(registry, ship))
		return Result::Travelling;
	if (const auto *pSupport = registry.try_get<const World::LifeSupport>(ship);
	    pSupport && world.Clock().Step() < pSupport->servicedUntil)
		return Result::InService;
	if (!HasDryDock(registry, rules, record.dockedAt))
		return Result::WrongVenue;
	const auto hull = rules.hulls.find(record.hullId);
	if (hull == rules.hulls.end() || !hull->second->price ||
	    ShipNames(registry, record.companyId).size() < 2)
		return Result::NotForSale;
	if (Encumbered(registry, ship))
		return Result::Encumbered;

	const std::int64_t price = ResalePrice(rules.content, *hull->second, Fitted(registry, ship));
	Travel::ReleaseReturn(registry, rules.identities, rules.content, ship);
	std::int64_t &balance =
	    registry.get<World::Account>(rules.identities.Require(Kind::CompanyAccount, record.companyId))
	        .balance;
	balance += std::min(price, Core::kMaxCredits - balance);
	for (const World::Opened &opened : registry.get<const World::Cargo>(ship).opened)
		world.Events().Emit(Trade::Consumed{opened.itemId, 1});
	world.Events().Emit(
	    World::Activity{
	        .what = "ship-sold",
	        .companyId = record.companyId,
	        .shipId = sell.shipId,
	        .placeId = record.dockedAt,
	        .credits = price});

	// The docks free its berth in their own step.
	rules.identities.Destroy(registry, ship);
	return Result::Succeeded;
}


// Draws the need from the reserve's tanks or cartridges in order, never more than they hold.
double Draw(std::vector<double> &reserve, double need)
{
	double drawn = 0.0;
	for (double &left : reserve)
	{
		const double each = std::min(left, need);
		left -= each;
		need -= each;
		drawn += each;
		if (need <= 0.0)
			break;
	}
	return drawn;
}


// One step's use drawn from the ship's own tanks and cartridges, added to its job while the job's lot
// is aboard (D-100).
void DrawStep(
    entt::registry &registry, entt::entity ship, World::LifeSupport &lifeSupport, double occupantDays,
    double oxygenPerOccupantDay)
{
	const double oxygen = Draw(lifeSupport.tanks, occupantDays * oxygenPerOccupantDay);
	const double cartridges = Draw(lifeSupport.cartridges, occupantDays);
	if (auto *pJob = registry.try_get<World::Job>(ship); pJob && pJob->totes > 0)
	{
		pJob->oxygenKilograms += oxygen;
		pJob->cartridgeDays += cartridges;
	}
}


// One step of every ship's life support (kLifeSupportSystem), in entity order.
void Breathe(entt::registry &registry, const Rules &rules, double step)
{
	const std::vector<entt::entity> ships = Jettison::Sim::InEntityOrder<World::LifeSupport>(registry);

	std::map<std::string, int, std::less<>> connected;
	for (const entt::entity ship : ships)
	{
		World::LifeSupport &lifeSupport = registry.get<World::LifeSupport>(ship);
		if (lifeSupport.connectedTo.empty())
			continue;
		if (registry.get<const World::Ship>(ship).dockedAt == lifeSupport.connectedTo)
			++connected[lifeSupport.connectedTo];
		else
			lifeSupport.connectedTo.clear();
	}
	const Content::LifeSupportTuning &tuning = rules.content.tuning.lifeSupport;
	for (const entt::entity ship : ships)
	{
		World::LifeSupport &lifeSupport = registry.get<World::LifeSupport>(ship);
		const World::Ship &record = registry.get<const World::Ship>(ship);
		if (lifeSupport.connectedTo.empty() && !record.dockedAt.empty())
			if (int &taken = connected[record.dockedAt]; taken < rules.connections->at(record.dockedAt))
			{
				lifeSupport.connectedTo = record.dockedAt;
				++taken;
			}
		if (!lifeSupport.connectedTo.empty())
			continue;
		const double occupantDays =
		    World::PeopleAboard(registry, *rules.hulls.at(record.hullId), ship) * step /
		    kSecondsPerDay * World::DrawShare(rules.content, Fitted(registry, ship));
		DrawStep(registry, ship, lifeSupport, occupantDays, tuning.oxygenKilogramsPerOccupantDay);
	}
}


// The first step life support has to run in (Jettison::Sim::Quiet): the next, while a connection
// would be lost or made, as Breathe makes them; otherwise never, each step only drawing.
std::uint64_t BreatheNext(const SimWorld &world, const Rules &rules)
{
	const entt::registry &registry = world.Registry();
	std::map<std::string, int, std::less<>> connected;
	for (const auto [ship, lifeSupport, record] :
	     registry.view<const World::LifeSupport, const World::Ship>().each())
	{
		if (lifeSupport.connectedTo.empty())
			continue;
		if (record.dockedAt != lifeSupport.connectedTo)
			return world.Clock().Step();
		++connected[lifeSupport.connectedTo];
	}
	for (const auto [ship, lifeSupport, record] :
	     registry.view<const World::LifeSupport, const World::Ship>().each())
		if (lifeSupport.connectedTo.empty() && !record.dockedAt.empty() &&
		    connected[record.dockedAt] < rules.connections->at(record.dockedAt))
			return world.Clock().Step();
	return std::numeric_limits<std::uint64_t>::max();
}


// What every step passed over drew, each a Draw, as Breathe draws it.
void BreatheSkip(entt::registry &registry, const Rules &rules, double step, std::uint64_t passed)
{
	const Content::LifeSupportTuning &tuning = rules.content.tuning.lifeSupport;
	for (const auto [ship, lifeSupport, record] :
	     registry.view<World::LifeSupport, const World::Ship>().each())
	{
		if (!lifeSupport.connectedTo.empty())
			continue;
		const double occupantDays =
		    World::PeopleAboard(registry, *rules.hulls.at(record.hullId), ship) * step /
		    kSecondsPerDay * World::DrawShare(rules.content, Fitted(registry, ship));
		for (std::uint64_t each = 0; each < passed; ++each)
			DrawStep(registry, ship, lifeSupport, occupantDays, tuning.oxygenKilogramsPerOccupantDay);
	}
}


// Whether the actor directs the organisation that operates the broker's venue: no one does an AI's, nor
// a port site's, which has none.
bool Operates(
    const entt::registry &registry, const Rules &rules, const Actor &actor, entt::entity broker)
{
	const entt::entity organisation =
	    rules.identities.Find(Kind::Organisation, registry.get<const World::Broker>(broker).operatorId);
	if (organisation == entt::null)
		return false;
	const std::string &director = registry.get<const World::Organisation>(organisation).principalId;
	return !director.empty() && director == actor.id;
}


// Whether a station of the content may hold the upgrades (Content::StationFits).
bool StationFits(const Rules &rules, const World::Systems &systems)
{
	std::vector<Content::SkillRank> upgrades;
	for (const World::Fitting &fitting : systems.fitted)
		upgrades.push_back({fitting.skillId, fitting.tier});
	return Content::StationFits(rules.content.gameMode.skills, upgrades);
}


// UpgradeStation, checked before it writes.
Result StationUpgraded(
    SimWorld &world, const Rules &rules, const Actor &actor, const UpgradeStation &upgrade)
{
	entt::registry &registry = world.Registry();
	const entt::entity broker = rules.identities.Find(Kind::Broker, upgrade.venueId);
	const entt::entity market = rules.identities.Find(Kind::Market, upgrade.venueId);
	const auto offer = rules.offers.find(upgrade.offerId);
	if (broker == entt::null || market == entt::null || offer == rules.offers.end() ||
	    offer->second->target != Content::OfferTarget::Station)
		return Result::UnknownTarget;
	const entt::entity company = CompanyOf(registry, actor);
	if (company == entt::null || !Operates(registry, rules, actor, broker))
		return Result::NotAuthorised;
	const Content::OfferDefinition &terms = *offer->second;
	auto next = NextTier(registry.try_get<World::Systems>(market), terms, upgrade.tier);
	if (const Result *refused = std::get_if<Result>(&next))
		return *refused;
	World::Systems &systems = std::get<World::Systems>(next);
	if (!StationFits(rules, systems))
		return Result::NotFittable;
	std::vector<World::Holding> &holdings = registry.get<World::Stock>(company).holdings;
	for (const Content::ItemTotes &good : terms.goods)
		if (const World::Holding *pHeld = World::Find(holdings, upgrade.venueId, good.itemId);
		    pHeld == nullptr || pHeld->available < good.totes)
			return Result::InsufficientStock;

	for (const Content::ItemTotes &good : terms.goods)
	{
		const World::HoldingKey key{upgrade.venueId, good.itemId};
		const auto held = std::ranges::lower_bound(holdings, key, {}, World::KeyOf);
		held->available -= good.totes;
		if (held->available == 0 && held->reserved == 0)
			holdings.erase(held);
		world.Events().Emit(Trade::Consumed{good.itemId, good.totes, upgrade.venueId});
	}
	world.Events().Emit(
	    World::Activity{
	        .what = "station-fitting",
	        .companyId = registry.get<World::Identity>(company).id,
	        .placeId = upgrade.venueId});
	registry.emplace_or_replace<World::Systems>(market, std::move(systems));
	return Result::Succeeded;
}


// SetFees, from the principal directing the venue's operator, checked before it writes.
Result FeesSet(SimWorld &world, const Rules &rules, const Actor &actor, const SetFees &set)
{
	entt::registry &registry = world.Registry();
	const entt::entity broker = rules.identities.Find(Kind::Broker, set.venueId);
	const entt::entity market = rules.identities.Find(Kind::Market, set.venueId);
	if (broker == entt::null || market == entt::null)
		return Result::UnknownTarget;
	if (!Operates(registry, rules, actor, broker))
		return Result::NotAuthorised;
	World::Fees &posted = registry.get<World::Fees>(market);
	const World::Fees &fees = set.fees;
	if (!std::ranges::equal(
	        fees.classes, posted.classes, {}, &World::ClassFees::padClass,
	        &World::ClassFees::padClass) ||
	    std::ranges::any_of(
	        fees.classes,
	        [](const World::ClassFees &each) { return each.docking < 0 || each.berthPerHour < 0; }) ||
	    fees.berthPerOccupantHour < 0 || fees.arrearsRateBps < 0 ||
	    !Content::ShareAllowed(rules.content.tuning.stations, fees.upgradeShareBps) ||
	    !Content::ShareAllowed(rules.content.tuning.stations, fees.shipShareBps) ||
	    fees.handlingBps < 0 || fees.haulBps < rules.content.tuning.haulage.crewBps)
		return Result::InvalidQuantity;
	if (fees.arrearsRateBps > rules.content.tuning.charges.maxArrearsRateBps ||
	    fees.handlingBps > rules.content.tuning.haulage.mostHandlingBps ||
	    fees.haulBps > rules.content.tuning.haulage.mostHaulBps)
		return Result::RateTooHigh;
	posted = fees;
	return Result::Succeeded;
}


// The fee at the level, in basis points of it, to the nearest credit, a half up; at most kMaxCredits.
std::int64_t AtLevel(std::int64_t fee, int levelBps)
{
	constexpr std::int64_t kWhole = World::kDefaultLevelBps;
	if (levelBps > 0 && fee / kWhole >= Core::kMaxCredits / levelBps)
		return Core::kMaxCredits;
	return Jettison::Math::MulDiv(fee, levelBps, kWhole, Jettison::Math::Round::HalfUp).value();
}


// Each AI-run venue's level and fees by its station's occupancy as the day's last step ends
// (kPricingSystem), in the scenario's order of venues.
void Price(SimWorld &world, const Rules &rules)
{
	if (!World::EndsPeriod(world.Clock().Step(), rules.periods.daySteps))
		return;
	entt::registry &registry = world.Registry();
	const Content::ChargesTuning &charges = rules.content.tuning.charges;
	const Content::PricingTuning &rule = charges.pricing;
	for (const Content::VenueDefinition &venue : rules.scenario.venues)
	{
		const entt::entity organisation = rules.identities.Find(
		    Kind::Organisation,
		    registry.get<const World::Broker>(rules.identities.Find(Kind::Broker, venue.venueId))
		        .operatorId);
		if (organisation != entt::null &&
		    !registry.get<const World::Organisation>(organisation).principalId.empty())
			continue;
		const entt::entity station = rules.fleet.StationOf(registry, venue.venueId);
		if (station == entt::null)
			continue;
		std::int64_t pads = 0;
		std::int64_t taken = 0;
		for (const entt::entity pad : registry.get<const Jettison::Dock::Platform>(station).berths)
			if (const auto &held = registry.get<const Jettison::Dock::Berth>(pad); !held.display)
			{
				++pads;
				taken += held.state != Jettison::Dock::BerthState::Free ? 1 : 0;
			}
		if (pads == 0)
			continue;
		const entt::entity market = rules.identities.Find(Kind::Market, venue.venueId);
		int &level = registry.get<World::Pricing>(market).levelBps;
		if (taken * World::kDefaultLevelBps > rule.raiseAboveBps * pads)
			level += rule.stepBps;
		else if (taken * World::kDefaultLevelBps < rule.lowerBelowBps * pads)
			level -= rule.stepBps;
		level = std::clamp(level, rule.minLevelBps, rule.maxLevelBps);
		World::Fees &fees = registry.get<World::Fees>(market);
		for (World::ClassFees &each : fees.classes)
		{
			const auto authored = std::ranges::find(
			    charges.padClasses, each.padClass, &Content::ClassChargesTuning::padClass);
			JETTISON_VERIFY(authored != charges.padClasses.end());
			each.docking = AtLevel(authored->dockingFee, level);
			each.berthPerHour = AtLevel(authored->berthFeePerHour, level);
		}
		fees.berthPerOccupantHour = AtLevel(charges.berthFeePerOccupantHour, level);
		fees.arrearsRateBps = charges.arrearsRateBps;
		fees.handlingBps = rules.content.tuning.haulage.handlingBps;
		fees.haulBps = rules.content.tuning.haulage.haulBps;
	}
}


// The first step pricing has to run in (Jettison::Sim::Quiet): the day's last.
std::uint64_t PriceNext(const SimWorld &world, const Rules &rules)
{
	return World::LastStepOf(world.Clock().Step(), rules.periods.daySteps);
}


// The fines companies owe, paid from their accounts as far as they hold, in entity order, as the day
// ends a day's interest first (D-140).
void Collect(SimWorld &world, const Rules &rules, bool dayEnds)
{
	entt::registry &registry = world.Registry();
	const std::vector<entt::entity> companies = Jettison::Sim::InEntityOrder<World::Debts>(registry);
	for (const entt::entity company : companies)
	{
		const std::string &companyId = registry.get<const World::Identity>(company).id;
		World::Account &account =
		    registry.get<World::Account>(rules.identities.Find(Kind::CompanyAccount, companyId));
		std::vector<World::Debt> &debts = registry.get<World::Debts>(company).debts;
		for (World::Debt &debt : debts)
		{
			if (dayEnds)
				World::Accrue(debt.owed, debt.carry, rules.content.tuning.charges.arrearsRateBps);
			World::Account &creditor =
			    registry.get<World::Account>(rules.identities.Find(debt.kind, debt.id));
			const std::int64_t paid =
			    std::min({debt.owed, account.balance, Core::kMaxCredits - creditor.balance});
			account.balance -= paid;
			creditor.balance += paid;
			debt.owed -= paid;
			if (paid > 0)
				world.Events().Emit(
				    World::Activity{
				        .what = "fine", .companyId = companyId, .placeId = debt.id, .credits = -paid});
		}
		std::erase_if(debts, [](const World::Debt &debt) { return debt.owed == 0; });
		if (debts.empty())
			registry.remove<World::Debts>(company);
	}
}


// The open bookings, in their ships' entity order, whose arrival window has passed with no visit,
// closed Missed as the hour ends (L04).
void Sweep(SimWorld &world, const Rules &rules)
{
	entt::registry &registry = world.Registry();
	const std::uint64_t now = world.Clock().Step();
	for (const entt::entity ship : Jettison::Sim::InEntityOrder<World::Booking>(registry))
	{
		const World::Booking &booking = registry.get<const World::Booking>(ship);
		if (booking.state == World::BookingState::Accepted && now > booking.arriveBy)
			World::Close(world, rules.identities, ship, World::BookingOutcome::Missed);
	}
}


// The fines owed (Collect), then the hour's berth fee of every docked ship, in entity order, as the
// hour's last step ends (kBerthSystem), on the day's last its arrears' interest first.
void Berth(SimWorld &world, const Rules &rules)
{
	if (!World::EndsPeriod(world.Clock().Step(), rules.periods.hourSteps))
		return;
	entt::registry &registry = world.Registry();
	std::vector<entt::entity> ships;
	for (const auto [ship, record] : registry.view<const World::Ship>().each())
		if (!record.dockedAt.empty())
			ships.push_back(ship);
	Jettison::Sim::SortByEntity(ships);
	const bool dayEnds = World::EndsPeriod(world.Clock().Step(), rules.periods.daySteps);
	Collect(world, rules, dayEnds);
	Sweep(world, rules);
	for (const entt::entity ship : ships)
	{
		const World::Ship &record = registry.get<const World::Ship>(ship);
		const entt::entity market = rules.identities.Require(Kind::Market, record.dockedAt);
		const World::Fees &fees = registry.get<const World::Fees>(market);
		const World::ClassFees *pClass =
		    World::Find(fees, Content::FeeClass(rules.content, record.hullId));
		JETTISON_VERIFY(pClass != nullptr);

		// The occupants' share while the venue's life support keeps them (D-047, D-100).
		const auto *pSupport = registry.try_get<const World::LifeSupport>(ship);
		const bool connected = pSupport && pSupport->connectedTo == record.dockedAt;
		const std::int64_t occupants =
		    connected ? World::PeopleAboard(registry, *rules.hulls.at(record.hullId), ship) : 0;
		const std::int64_t share =
		    occupants == 0
		        ? 0
		        : std::min(fees.berthPerOccupantHour, Core::kMaxCredits / occupants) * occupants;

		// A booked hour is its booking's, at its price (L04, D-041), unless the venue cannot connect
		// the life support it sold: then the booking is breached and the hour charged as any other's.
		World::Booking *pBooking = registry.try_get<World::Booking>(ship);
		if (pBooking && (pBooking->state != World::BookingState::Visit || !pBooking->docked ||
		                 pBooking->venueId != record.dockedAt))
			pBooking = nullptr;
		if (pBooking && pBooking->lifeSupport && !connected)
		{
			World::Close(world, rules.identities, ship, World::BookingOutcome::Breached);
			pBooking = nullptr;
		}
		const std::int64_t fee =
		    pBooking ? 0 : Jettison::Math::SaturatingAdd(pClass->berthPerHour, share);
		const auto *pArrears = registry.try_get<const World::Arrears>(ship);
		World::Arrears arrears = pArrears ? *pArrears : World::Arrears{};
		if (dayEnds)
			World::Accrue(
			    arrears.owed, arrears.carry,
			    std::min(fees.arrearsRateBps, rules.content.tuning.charges.maxArrearsRateBps));
		const std::int64_t owed = arrears.owed;
		const std::int64_t due = Jettison::Math::SaturatingAdd(owed, fee);
		World::Account &account =
		    registry.get<World::Account>(rules.identities.Find(Kind::CompanyAccount, record.companyId));
		World::Account &venue =
		    registry.get<World::Account>(rules.identities.Find(Kind::VenueAccount, record.dockedAt));
		const std::int64_t paid = std::min({due, account.balance, Core::kMaxCredits - venue.balance});
		account.balance -= paid;
		venue.balance += paid;
		if (paid > 0)
			world.Events().Emit(
			    World::Activity{
			        .what = "berth",
			        .companyId = record.companyId,
			        .shipId = registry.get<const World::Identity>(ship).id,
			        .placeId = record.dockedAt,
			        .credits = -paid});

		if (pBooking)
		{
			const std::int64_t held = std::min(pBooking->perHour, Core::kMaxCredits - venue.balance);
			venue.balance += held;
			pBooking->taken += held;
			++pBooking->served;
		}

		// The hour's fee is a holding charge of the lot a standing job has aboard (D-097).
		if (auto *pJob = registry.try_get<World::Job>(ship); pJob && pJob->totes > 0)
			pJob->charges =
			    Jettison::Math::SaturatingAdd(pJob->charges, pBooking ? pBooking->perHour : fee);
		if (pBooking && pBooking->served == pBooking->hours)
			World::Close(world, rules.identities, ship, World::BookingOutcome::Served);
		if (due > paid)
			registry.emplace_or_replace<World::Arrears>(
			    ship, due - paid, arrears.carry, pArrears ? arrears.since : world.Clock().Step());
		else
			registry.remove<World::Arrears>(ship);
	}
}


// The first step the berth fee has to run in (Jettison::Sim::Quiet): the hour's last, while a ship
// is docked, a company owes a fine or a booking is open; otherwise never, as no other step charges
// anything.
std::uint64_t BerthNext(const SimWorld &world, const Rules &rules)
{
	const entt::registry &registry = world.Registry();
	const auto ships = registry.view<const World::Ship>();
	const auto bookings = registry.view<const World::Booking>();
	if (registry.view<const World::Debts>().empty() &&
	    std::ranges::none_of(
	        ships,
	        [&](entt::entity ship) { return !ships.get<const World::Ship>(ship).dockedAt.empty(); }) &&
	    std::ranges::none_of(
	        bookings,
	        [&](entt::entity ship) { return bookings.get<const World::Booking>(ship).Open(); }))
		return std::numeric_limits<std::uint64_t>::max();
	return World::LastStepOf(world.Clock().Step(), rules.periods.hourSteps);
}


// What a save says of companies that the content would not have: a market without the fees of every pad
// class or past the highest arrears rate or with a share of upgrades or ships past its bounds or
// upgrades no station may hold, a claim of a grant the scenario has not, or tanks and cartridges a
// ship's hull has not or more in them; none for a save it bears out.
std::optional<std::string> Unauthored(const Rules &rules, const entt::registry &loaded)
{
	const Content::ChargesTuning &charges = rules.content.tuning.charges;
	for (const auto [entity, identity] : loaded.view<const World::Identity>().each())
	{
		// Travel and the berths read every market's fees.
		if (identity.kind != Kind::Market)
			continue;
		const auto *pFees = loaded.try_get<const World::Fees>(entity);
		if (pFees == nullptr)
			return std::format("the market '{}' has no fees", identity.id);
		if (!std::ranges::is_permutation(
		        pFees->classes, charges.padClasses, {}, &World::ClassFees::padClass,
		        &Content::ClassChargesTuning::padClass) ||
		    pFees->arrearsRateBps > charges.maxArrearsRateBps ||
		    pFees->handlingBps > rules.content.tuning.haulage.mostHandlingBps ||
		    pFees->haulBps < rules.content.tuning.haulage.crewBps ||
		    pFees->haulBps > rules.content.tuning.haulage.mostHaulBps ||
		    !Content::ShareAllowed(rules.content.tuning.stations, pFees->upgradeShareBps) ||
		    !Content::ShareAllowed(rules.content.tuning.stations, pFees->shipShareBps))
			return "a venue's fees are not of every pad class, or past the highest arrears rate or the "
			       "handling or haul rates allowed, or take a share of upgrades or of ships the "
			       "content does not allow";
		if (const auto *pUpgrades = loaded.try_get<const World::Systems>(entity);
		    pUpgrades != nullptr && !StationFits(rules, *pUpgrades))
			return std::format("the station '{}' has upgrades it may not hold", identity.id);
	}
	for (const auto [entity, claims] : loaded.view<const World::Claims>().each())
		for (const std::string &grant : claims.grants)
			if (std::ranges::find(rules.scenario.grants, grant, &Content::GrantDefinition::grantId) ==
			    rules.scenario.grants.end())
				return std::format("a company claims '{}', no grant of the scenario", grant);
	for (const auto [entity, ship, held] :
	     loaded.view<const World::Ship, const World::LifeSupport>().each())
	{
		const auto hull = rules.hulls.find(ship.hullId);
		std::vector<double> tanks;
		std::size_t cartridges = 0;
		if (hull != rules.hulls.end())
		{
			tanks = World::OxygenTanks(rules.content, *hull->second, Fitted(loaded, entity));
			cartridges = static_cast<std::size_t>(hull->second->scrubberCartridges.value_or(0));
		}
		const double fresh = rules.content.tuning.lifeSupport.cartridgeOccupantDays;
		if (held.cartridges.size() != cartridges ||
		    !std::ranges::equal(held.tanks, tanks, std::ranges::less_equal{}) ||
		    std::ranges::any_of(held.cartridges, [fresh](double left) { return left > fresh; }))
			return std::format(
			    "a ship of hull '{}' holds tanks or cartridges its hull does not, or more in them",
			    ship.hullId);
	}
	return std::nullopt;
}


// That many basis points of the credits.
std::int64_t Part(std::int64_t of, int bps, Round round)
{
	return Jettison::Math::MulDiv(of, bps, Core::kWholeBps, round).value();
}


// What a station charges for what lists at so much, its operator taking the share (UpgradePrice).
UpgradeCharge Charge(const Content::StationTuning &tuning, std::int64_t list, int shareBps)
{
	const std::int64_t share = Part(list, shareBps, Round::HalfUp);
	return {list - Part(list, tuning.operatorShareBps, Round::HalfUp) + share, share};
}
} // namespace


std::uint64_t PelletTotes(
    const Content::FuelTuning &tuning, double capacity, double held, double aboard,
    double kilogramsPerTote)
{
	const double totes = std::max(0.0, capacity - held - aboard) / kilogramsPerTote;
	return static_cast<std::uint64_t>(
	    held + aboard < tuning.magazineFillShare * capacity ? std::ceil(totes) : std::floor(totes));
}


UpgradeCharge UpgradePrice(
    const Content::ContentSet &content, const Content::OfferDefinition &offer,
    std::span<const World::Fitting> station, int shareBps)
{
	const Content::StationTuning &tuning = content.tuning.stations;
	std::int64_t list = offer.cost;
	if (World::Added(content, station, Core::EffectStat::YardRefitSlots) > 0.0)
		list -= Part(offer.cost, tuning.refitDiscountBps, Round::Down);
	return Charge(tuning, list, shareBps);
}


UpgradeCharge HullPrice(
    const Content::ContentSet &content, const Content::ShipClassSpec &hull, int shareBps)
{
	JETTISON_VERIFY(hull.price.has_value());
	return Charge(content.tuning.stations, *hull.price, shareBps);
}


std::int64_t ResalePrice(
    const Content::ContentSet &content, const Content::ShipClassSpec &hull,
    std::span<const World::Fitting> fitted)
{
	JETTISON_VERIFY(hull.price.has_value());
	const int bps = content.tuning.stations.resaleBps;
	std::int64_t price = Part(*hull.price, bps, Round::Down);
	for (const World::Fitting &fitting : fitted)
		if (const auto offer = std::ranges::find_if(
		        content.offers,
		        [&](const Content::OfferDefinition &each)
		        {
			        return each.target == Content::OfferTarget::Ship && each.skillId == fitting.skillId;
		        });
		    offer != content.offers.end())
			price += Part(offer->cost, bps, Round::Down) * fitting.tier;
	return price;
}


std::string NextShipName(std::string_view companyName, std::span<const std::string> names)
{
	for (std::size_t numeral = names.size() + 1;; ++numeral)
		if (std::string name = DefaultShipName(companyName, numeral);
		    std::ranges::find(names, name) == names.end())
			return name;
}


std::string DefaultShipName(std::string_view companyName, std::size_t numeral)
{
	const std::string suffix = std::format(" {}", numeral);
	const std::size_t kept = kMaxNameCodePoints - std::min(suffix.size(), kMaxNameCodePoints);
	std::size_t end = 0;
	for (std::size_t points = 0; end < companyName.size(); ++end)
		if ((static_cast<unsigned char>(companyName[end]) & kContinuationMask) != kContinuation &&
		    points++ == kept)
			break;
	return std::string{companyName.substr(0, end)} + suffix;
}


void Revoke(
    SimWorld &world, World::Identities &identities, const Content::ContentSet &content,
    const std::string &companyId, const std::string &polityId)
{
	entt::registry &registry = world.Registry();
	const entt::entity company = identities.Find(Kind::Company, companyId);
	if (company == entt::null)
		return;
	if (auto *pHeld = registry.try_get<World::Licences>(company))
	{
		std::erase(pHeld->polities, polityId);
		if (pHeld->polities.empty())
			registry.remove<World::Licences>(company);
	}
	const Content::ScenarioDefinition &scenario = Content::SelectedScenario(content);
	for (const Content::VenueDefinition &venue : scenario.venues)
		if (venue.operatorId == polityId)
			for (const Content::ItemSelection &item : scenario.items)
				if (Trade::Licensed(content, item.itemId))
					Trade::CancelAt(
					    world, identities, Kind::Company, companyId, venue.venueId, item.itemId);
}


void RegisterTypes()
{
	static const bool registered = []
	{
		Command::RegisterTypes();
		using namespace Jettison::Reflect;
		constexpr Attribute kSaved = Attribute::Saved;
		RegisterType<Provision>("Manifest.Company.Provision")
		    .Field<&Provision::principalId>("principalId", kSaved)
		    .Field<&Provision::displayName>("displayName", kSaved)
		    .Field<&Provision::companyName>("companyName", kSaved)
		    .Field<&Provision::shipName>("shipName", kSaved);
		RegisterType<Found>("Manifest.Company.Found")
		    .Field<&Found::regionId>("regionId", kSaved)
		    .Field<&Found::companyId>("companyId", kSaved)
		    .Field<&Found::displayName>("displayName", kSaved);
		RegisterType<Buy>("Manifest.Company.Buy")
		    .Field<&Buy::regionId>("regionId", kSaved)
		    .Field<&Buy::companyId>("companyId", kSaved)
		    .Field<&Buy::most>("most", kSaved);
		RegisterType<Lobby>("Manifest.Company.Lobby")
		    .Field<&Lobby::regionId>("regionId", kSaved)
		    .Field<&Lobby::companyId>("companyId", kSaved)
		    .Field<&Lobby::quotaBps>("quotaBps", kSaved);
		RegisterType<Move>("Manifest.Company.Move")
		    .Field<&Move::shipId>("shipId", kSaved)
		    .Field<&Move::venueId>("venueId", kSaved)
		    .Field<&Move::itemId>("itemId", kSaved)
		    .Field<&Move::totes>("totes", kSaved);
		RegisterType<Service>("Manifest.Company.Service").Field<&Service::shipId>("shipId", kSaved);
		RegisterType<Upgrade>("Manifest.Company.Upgrade")
		    .Field<&Upgrade::shipId>("shipId", kSaved)
		    .Field<&Upgrade::offerId>("offerId", kSaved)
		    .Field<&Upgrade::tier>("tier", kSaved)
		    .Field<&Upgrade::price>("price", kSaved);
		RegisterType<UpgradeStation>("Manifest.Company.UpgradeStation")
		    .Field<&UpgradeStation::venueId>("venueId", kSaved)
		    .Field<&UpgradeStation::offerId>("offerId", kSaved)
		    .Field<&UpgradeStation::tier>("tier", kSaved);
		RegisterType<BuyShip>("Manifest.Company.BuyShip")
		    .Field<&BuyShip::venueId>("venueId", kSaved)
		    .Field<&BuyShip::hullId>("hullId", kSaved)
		    .Field<&BuyShip::price>("price", kSaved)
		    .Field<&BuyShip::name>("name", kSaved);
		RegisterType<RenameShip>("Manifest.Company.RenameShip")
		    .Field<&RenameShip::shipId>("shipId", kSaved)
		    .Field<&RenameShip::name>("name", kSaved);
		RegisterType<SellShip>("Manifest.Company.SellShip").Field<&SellShip::shipId>("shipId", kSaved);
		RegisterType<SetFees>("Manifest.Company.SetFees")
		    .Field<&SetFees::venueId>("venueId", kSaved)
		    .Field<&SetFees::fees>("fees", kSaved);
		RegisterType<Claim>("Manifest.Company.Claim").Field<&Claim::grantId>("grantId", kSaved);
		RegisterType<Apply>("Manifest.Company.Apply")
		    .Field<&Apply::organisationId>("organisationId", kSaved);
		RegisterType<SetLicence>("Manifest.Company.SetLicence")
		    .Field<&SetLicence::organisationId>("organisationId", kSaved)
		    .Field<&SetLicence::companyId>("companyId", kSaved)
		    .Field<&SetLicence::granted>("granted", kSaved);
		RegisterType<SetRefuel>("Manifest.Company.SetRefuel")
		    .Field<&SetRefuel::shipId>("shipId", kSaved)
		    .Field<&SetRefuel::enabled>("enabled", kSaved);
		RegisterType<StartPort>("Manifest.Company.StartPort")
		    .Field<&StartPort::venueId>("venueId", kSaved)
		    .Field<&StartPort::companyId>("companyId", kSaved);
		RegisterType<DeliverPort>("Manifest.Company.DeliverPort")
		    .Field<&DeliverPort::venueId>("venueId", kSaved)
		    .Field<&DeliverPort::shipId>("shipId", kSaved);
		RegisterType<AbandonPort>("Manifest.Company.AbandonPort")
		    .Field<&AbandonPort::venueId>("venueId", kSaved);
		RegisterType<BidOperation>("Manifest.Company.BidOperation")
		    .Field<&BidOperation::venueId>("venueId", kSaved)
		    .Field<&BidOperation::companyId>("companyId", kSaved)
		    .Field<&BidOperation::shareBps>("shareBps", kSaved);
		RegisterType<ObserveRunning>("Manifest.Company.ObserveRunning")
		    .Field<&ObserveRunning::milliseconds>("milliseconds", kSaved);
		RegisterType<LaunchRegions>("Manifest.Company.LaunchRegions")
		    .Field<&LaunchRegions::regions>("regions", kSaved);
		RegisterType<StartExtraction>("Manifest.Company.StartExtraction")
		    .Field<&StartExtraction::regionId>("regionId", kSaved)
		    .Field<&StartExtraction::companyId>("companyId", kSaved)
		    .Field<&StartExtraction::venueId>("venueId", kSaved);
		RegisterType<DeliverExtraction>("Manifest.Company.DeliverExtraction")
		    .Field<&DeliverExtraction::extractionId>("extractionId", kSaved)
		    .Field<&DeliverExtraction::shipId>("shipId", kSaved);
		RegisterType<StartColony>("Manifest.Company.StartColony")
		    .Field<&StartColony::regionId>("regionId", kSaved)
		    .Field<&StartColony::companyId>("companyId", kSaved)
		    .Field<&StartColony::displayName>("displayName", kSaved);
		RegisterType<DeliverColony>("Manifest.Company.DeliverColony")
		    .Field<&DeliverColony::colonyId>("colonyId", kSaved)
		    .Field<&DeliverColony::shipId>("shipId", kSaved);
		RegisterType<AbandonColony>("Manifest.Company.AbandonColony")
		    .Field<&AbandonColony::colonyId>("colonyId", kSaved);
		RegisterType<FundExpedition>("Manifest.Company.FundExpedition")
		    .Field<&FundExpedition::companyId>("companyId", kSaved)
		    .Field<&FundExpedition::venueId>("venueId", kSaved)
		    .Field<&FundExpedition::jumpPoint>("jumpPoint", kSaved)
		    .Field<&FundExpedition::targetSystemId>("targetSystemId", kSaved)
		    .Field<&FundExpedition::targetJumpPoint>("targetJumpPoint", kSaved)
		    .Field<&FundExpedition::regionId>("regionId", kSaved);
		RegisterType<DeliverExpedition>("Manifest.Company.DeliverExpedition")
		    .Field<&DeliverExpedition::expeditionId>("expeditionId", kSaved)
		    .Field<&DeliverExpedition::shipId>("shipId", kSaved);
		RegisterType<LaunchExpedition>("Manifest.Company.LaunchExpedition")
		    .Field<&LaunchExpedition::expeditionId>("expeditionId", kSaved);
		RegisterType<CancelExpedition>("Manifest.Company.CancelExpedition")
		    .Field<&CancelExpedition::expeditionId>("expeditionId", kSaved);
		RegisterType<ExtendExpedition>("Manifest.Company.ExtendExpedition")
		    .Field<&ExtendExpedition::expeditionId>("expeditionId", kSaved);
		RegisterType<RaiseExpeditionCap>("Manifest.Company.RaiseExpeditionCap")
		    .Field<&RaiseExpeditionCap::expeditionId>("expeditionId", kSaved)
		    .Field<&RaiseExpeditionCap::credits>("credits", kSaved);
		RegisterType<SetPairBans>("Manifest.Company.SetPairBans")
		    .Field<&SetPairBans::expeditionId>("expeditionId", kSaved)
		    .Field<&SetPairBans::banned>("banned", kSaved);
		RegisterType<SetPairOutage>("Manifest.Company.SetPairOutage")
		    .Field<&SetPairOutage::expeditionId>("expeditionId", kSaved)
		    .Field<&SetPairOutage::hours>("hours", kSaved);
		RegisterType<HaulMoongate>("Manifest.Company.HaulMoongate")
		    .Field<&HaulMoongate::shipId>("shipId", kSaved)
		    .Field<&HaulMoongate::planetId>("planetId", kSaved)
		    .Field<&HaulMoongate::partnerPlanetId>("partnerPlanetId", kSaved);
		return true;
	}();
	(void)registered;
}


void RegisterCommands(
    SimWorld &world, Command::Requests &requests, World::Identities &identities, Travel::Fleet &fleet,
    const Content::ContentSet &content)
{
	const Content::ScenarioDefinition &scenario = Content::SelectedScenario(content);
	const auto connections = [&scenario]
	{
		std::map<std::string, int, std::less<>> byVenue;
		for (const Content::VenueDefinition &venue : scenario.venues)
			byVenue.emplace(venue.venueId, venue.lifeSupportCapacity);
		return byVenue;
	};
	auto rules = std::make_shared<Rules>(
	    identities, fleet, content, scenario,
	    World::FromContent{identities, std::function{connections}});
	rules->periods = World::PeriodsOf(world.FixedStep(), content.tuning.economy.intervalSeconds);
	for (const Content::ItemSelection &selection : scenario.items)
	{
		const Core::ItemNode *pItem = Content::FindItem(content, selection.itemId);
		JETTISON_VERIFY(pItem != nullptr);
		rules->items.emplace(selection.itemId, pItem);
	}
	for (const Content::ShipClassSpec &hull : content.hulls)
		rules->hulls.emplace(hull.hullId, &hull);
	for (const Core::SkillNode &skill : content.gameMode.skills)
		rules->skills.emplace(skill.skillId, &skill);
	for (const Content::OfferDefinition &offer : content.offers)
		if (rules->skills.contains(offer.skillId))
			rules->offers.emplace(offer.offerId, &offer);

	// Content refuses these too; a set built some other way is refused here.
	for (const Content::ShipClassSpec &hull : content.hulls)
		if (!Hold(*rules, {{}, hull.hullId, {}, {}}, nullptr))
			throw std::invalid_argument{std::format(
			    "hull '{}' has a CargoVolume of {}, not a whole number of totes up to {}", hull.hullId,
			    hull.baseStats.at(Core::EffectStat::CargoVolume), Core::kMaxHoldTotes)};
	identities.SetHolds(
	    [rules](const World::Ship &ship, const World::Systems *pSystems)
	    { return Hold(*rules, ship, pSystems); },
	    [&content](std::string_view itemId)
	    {
		    const Core::ItemNode *pItem = Content::FindItem(content, itemId);
		    return pItem ? Content::LitresPerTote(*pItem) : Core::kLitresPerTote;
	    });
	identities.SetFuelTanks([rules](const World::Ship &ship, const World::Systems *pSystems)
	                        { return FuelTanks(*rules, ship, pSystems); });

	const Content::LifeSupportTuning &lifeSupport = content.tuning.lifeSupport;
	identities.SetRegionPrice(content.tuning.company.regionPrice);
	identities.SetCorruptionBands(content.tuning.procurement.corruptionBands);
	identities.SetSocial(
	    {content.tuning.social,
	     World::PeriodsOf(world.FixedStep(), content.tuning.economy.intervalSeconds).daySteps});

	// Content holds both to items of the game mode traded in their units.
	const auto perTote = [&content](const std::string &itemId)
	{
		const Core::ItemNode *pItem = Content::FindItem(content, itemId);
		JETTISON_VERIFY(pItem != nullptr);
		return Content::UnitsPerTote(*pItem);
	};
	rules->oxygenPerTote = perTote(lifeSupport.oxygenItemId);
	rules->cartridgesPerTote = perTote(lifeSupport.cartridgeItemId);
	rules->reactionMassPerTote = perTote(content.tuning.fuel.reactionMassItemId);
	rules->buy = Trade::MakeBuyer(world, identities, content);
	rules->estimate = Trade::MakeBuyEstimator(world, identities, content);
	fleet.SetRevoker([&identities, &content](
	                     SimWorld &target, const std::string &companyId, const std::string &polityId)
	                 { Revoke(target, identities, content, companyId, polityId); });
	fleet.SetRefueller([rules](SimWorld &target, entt::entity ship, std::int64_t reserve)
	                   { Refuelled(target, *rules, ship, reserve); });
	fleet.SetAppraiser(Trade::MakeAppraiser(world, identities, content));
	fleet.SetRefuelEstimate([rules](const SimWorld &target, entt::entity ship, std::int64_t reserve)
	                        { return RefuelEstimate(target, *rules, ship, reserve); });

	world.AddLoadCheck([rules](const entt::registry &loaded, double /*simSeconds*/)
	                   { return Unauthored(*rules, loaded); });

	requests.Register<Provision>(
	    std::string{kProvision}, kVersion, Command::ActorKind::Administrator,
	    [rules](SimWorld &target, const Actor &actor, const Provision &provision)
	    {
		    // A player founds their own company alone (D-122): the principal is the sender's.
		    if (actor.kind == Command::ActorKind::Principal && provision.principalId != actor.id)
			    return Result::NotAuthorised;
		    return Provisioned(target, *rules, provision);
	    },
	    Command::Newcomers::Admitted);
	requests.Register<Claim>(
	    std::string{kClaim}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const Claim &claim)
	    { return Claimed(target, *rules, actor, claim); });
	requests.Register<Apply>(
	    std::string{kApply}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const Apply &apply)
	    { return Applied(target, *rules, actor, apply); });
	requests.Register<SetLicence>(
	    std::string{kSetLicence}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const SetLicence &set)
	    { return LicenceSet(target, *rules, actor, set); });
	requests.Register<Found>(
	    std::string{kFound}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const Found &found)
	    { return Founded(target, *rules, actor, found); });
	requests.Register<Buy>(
	    std::string{kBuy}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const Buy &buy)
	    { return Bought(target, *rules, actor, buy); });
	requests.Register<Move>(
	    std::string{kLoad}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const Move &move)
	    { return Handled(target, *rules, actor, move, true); });
	requests.Register<Move>(
	    std::string{kUnload}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const Move &move)
	    { return Handled(target, *rules, actor, move, false); });
	requests.Register<Service>(
	    std::string{kRefill}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const Service &service)
	    { return Refilled(target, *rules, actor, service); });
	requests.Register<Service>(
	    std::string{kReplace}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const Service &service)
	    { return Replaced(target, *rules, actor, service); });
	requests.Register<Service>(
	    std::string{kExchange}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const Service &service)
	    { return Exchanged(target, *rules, actor, service); });
	requests.Register<Upgrade>(
	    std::string{kUpgrade}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const Upgrade &upgrade)
	    { return Upgraded(target, *rules, actor, upgrade); });
	requests.Register<SetRefuel>(
	    std::string{kSetRefuel}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const SetRefuel &set)
	    { return RefuelSet(target, *rules, actor, set); });
	requests.Register<UpgradeStation>(
	    std::string{kUpgradeStation}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const UpgradeStation &upgrade)
	    { return StationUpgraded(target, *rules, actor, upgrade); });
	requests.Register<BuyShip>(
	    std::string{kBuyShip}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const BuyShip &buy)
	    { return ShipBought(target, *rules, actor, buy); });
	requests.Register<SellShip>(
	    std::string{kSellShip}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const SellShip &sell)
	    { return ShipSold(target, *rules, actor, sell); });
	for (const auto &[command, sender] :
	     {std::pair{kRenameShip, Command::ActorKind::Principal},
	      std::pair{kModerateShipName, Command::ActorKind::Administrator}})
		requests.Register<RenameShip>(
		    std::string{command}, kVersion, sender,
		    [rules](SimWorld &target, const Actor &actor, const RenameShip &rename)
		    { return ShipRenamed(target, *rules, actor, rename); });

	// A player's names, and those an administrator founds a player's company with, but not the name an
	// administrator gives a ship.
	const auto screened = [&content](auto... names)
	{ return (content.nameFilter.Refuses(names) || ...) ? Result::NameNotAllowed : Result::Succeeded; };
	requests.Screen<Provision>(
	    kProvision, [screened](const Provision &provision)
	    { return screened(provision.companyName, provision.shipName); });
	requests.Screen<BuyShip>(kBuyShip, [screened](const BuyShip &buy) { return screened(buy.name); });
	requests.Screen<RenameShip>(
	    kRenameShip, [screened](const RenameShip &rename) { return screened(rename.name); });
	requests.Register<SetFees>(
	    std::string{kSetFees}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const SetFees &set)
	    { return FeesSet(target, *rules, actor, set); });

	world.RegisterSystem(
	    {.name = std::string{kLifeSupportSystem},
	     .phase = Jettison::Ecs::TickPhase::Simulation,
	     .access = Jettison::Ecs::Access::Of<
	                   World::LifeSupport, World::Ship, World::Job, World::Systems, World::Parties>()
	                   .Writing<World::LifeSupport, World::Job>(),
	     .after = {std::string{Travel::kPassengerSystem}},
	     .run = [rules](entt::registry &registry, double step) { Breathe(registry, *rules, step); }},
	    {.next = [rules](const SimWorld &target) { return BreatheNext(target, *rules); },
	     .skip = [rules](SimWorld &target, std::uint64_t passed, double)
	     { BreatheSkip(target.Registry(), *rules, target.FixedStep(), passed); }});
	world.RegisterSystem(
	    {.name = std::string{kPricingSystem},
	     .phase = Jettison::Ecs::TickPhase::Simulation,
	     .access =
	         Jettison::Ecs::Access::Of<
	             World::Broker, World::Organisation, Jettison::Dock::Platform, Jettison::Dock::Berth,
	             Jettison::Physics::OnRails, Jettison::Sim::InFrame, World::Fees, World::Pricing>()
	             .Writing<World::Fees, World::Pricing>(),
	     .after = {std::string{kLifeSupportSystem}},
	     .run = [rules, &world](entt::registry &, double) { Price(world, *rules); }},
	    {.next = [rules](const SimWorld &target) { return PriceNext(target, *rules); }});
	world.RegisterSystem(
	    {.name = std::string{kBerthSystem},
	     .phase = Jettison::Ecs::TickPhase::Simulation,
	     .access = Jettison::Ecs::Access::Of<
	                   World::Ship, World::Fees, World::Arrears, World::Account, World::LifeSupport,
	                   World::Debts, World::Booking, World::Identity, World::Parties>()
	                   .Writing<
	                       World::Account, World::Arrears, World::Job, World::Debts, World::Booking,
	                       Jettison::Sim::EventQueue>(),
	     .after = {std::string{kPricingSystem}, std::string{Travel::kDamageSystem}},
	     .run = [rules, &world](entt::registry &, double) { Berth(world, *rules); }},
	    {.next = [rules](const SimWorld &target) { return BerthNext(target, *rules); }});
	RegisterPorts(world, requests, identities, fleet, content);
	RegisterConcessions(
	    world, requests, identities, content,
	    RegisterExpeditions(world, requests, identities, fleet, content));
	RegisterLobbies(world, requests, identities, content);
	RegisterFrontier(world, requests, identities, fleet, content);
}
} // namespace Manifest::Company
