#include <manifest/company/Company.h>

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
#include <jettison/dock/Docks.h>
#include <jettison/ecs/Scheduler.h>
#include <jettison/physics/Components.h>
#include <jettison/reflect/Reflect.h>
#include <jettison/sim/SimWorld.h>
#include <jettison/sim/Snapshot.h>

#include <manifest/content/Content.h>
#include <manifest/effects/ShipStats.h>
#include <manifest/trade/Trade.h>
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


constexpr double kSecondsPerDay = 86400.0;
constexpr double kSecondsPerHour = 3600.0;
constexpr std::int64_t kMaxCredits = std::numeric_limits<std::int64_t>::max();

// UTF-8's forms: a continuation byte's top bits, the least code point each length may encode (a
// smaller one is an overlong form), the surrogates, which are UTF-16's and never UTF-8's, and the last
// code point.
constexpr unsigned char kContinuationMask = 0xC0;
constexpr unsigned char kContinuation = 0x80;
constexpr unsigned kContinuationBits = 6;
constexpr unsigned char kPayloadMask = 0x3F;
constexpr std::size_t kMaxSequence = 4;
constexpr std::array<char32_t, kMaxSequence + 1> kLeastOfLength{0, 0, 0x80, 0x800, 0x10000};
constexpr char32_t kFirstSurrogate = 0xD800;
constexpr char32_t kLastSurrogate = 0xDFFF;
constexpr char32_t kLastCodePoint = 0x10FFFF;

// The control characters, Unicode's Cc: C0, DEL and C1.
constexpr char32_t kFirstPrintable = 0x20;
constexpr char32_t kDelete = 0x7F;
constexpr char32_t kLastC1 = 0x9F;

// The spaces a name is trimmed of: the ASCII space and the ideographic space a Japanese keyboard types.
constexpr std::array<std::string_view, 2> kSpaces{" ", "\u3000"};


// The bytes a UTF-8 sequence takes from its first byte, 0 for a byte no sequence starts with.
std::size_t SequenceLength(unsigned char lead)
{
	constexpr unsigned char kTwo = 0xC0;
	constexpr unsigned char kThree = 0xE0;
	constexpr unsigned char kFour = 0xF0;
	constexpr unsigned char kPast = 0xF8;
	if (lead < kContinuation)
		return 1;
	if (lead < kTwo)
		return 0;
	if (lead < kThree)
		return 2;
	if (lead < kFour)
		return 3;
	return lead < kPast ? kMaxSequence : 0;
}


// The text's code points, none for bytes that are not UTF-8: a sequence cut short or broken, an
// overlong form, a surrogate or one past the last code point.
std::optional<std::vector<char32_t>> CodePoints(std::string_view text)
{
	std::vector<char32_t> points;
	for (std::size_t at = 0; at < text.size();)
	{
		const auto lead = static_cast<unsigned char>(text[at]);
		const std::size_t length = SequenceLength(lead);
		if (length == 0 || length > text.size() - at)
			return std::nullopt;

		// The lead byte's own bits: all of an ASCII byte's, else those below its length's marker.
		char32_t point = length == 1 ? lead : lead & (kPayloadMask >> (length - 1));
		for (std::size_t next = at + 1; next < at + length; ++next)
		{
			const auto byte = static_cast<unsigned char>(text[next]);
			if ((byte & kContinuationMask) != kContinuation)
				return std::nullopt;
			point = (point << kContinuationBits) | (byte & kPayloadMask);
		}
		if (point < kLeastOfLength.at(length) || point > kLastCodePoint ||
		    (point >= kFirstSurrogate && point <= kLastSurrogate))
			return std::nullopt;
		points.push_back(point);
		at += length;
	}
	return points;
}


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
	const std::optional<std::vector<char32_t>> points = CodePoints(name);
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
	Core::EffectCatalogue catalogue = Core::EffectCatalogue::Default();
	std::map<std::string, const Core::ItemNode *, std::less<>> items;
	std::map<std::string, const Core::ShipClassSpec *, std::less<>> hulls;
	std::map<std::string, const Core::SkillNode *, std::less<>> skills;
	std::map<std::string, const Content::OfferDefinition *, std::less<>> offers;
	std::map<std::string, int, std::less<>> connections;
	double oxygenPerTote{0.0};
	double cartridgesPerTote{0.0};
	double reactionMassPerTote{0.0};

	// What refuelling buys through (Trade::MakeBuyer).
	Trade::Buyer buy{};

	// A simulation hour in the world's steps, which the berth fee is charged by.
	std::uint64_t hourSteps{0};
};


// Whether a ship of the hull can carry the systems: each a Skill node of the game mode, of a ship
// effect, at most its maxTiers, the effect and the exclusive group of none another's, the hull with a
// slot for each effect, and each prerequisite fitted among them at its tier. What Upgrade fits, and
// what a save may hold.
bool Fits(const Rules &rules, const Core::ShipClassSpec &hull, const World::Systems &systems)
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
	const std::map<Core::EffectStat, double> stats =
	    Core::ShipStats(rules.catalogue, hull->second->baseStats, tiers);
	const auto found = stats.find(stat);
	return found == stats.end() ? 0.0 : found->second;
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
	constexpr double kKilogramsPerTonne = 1000.0;
	const std::optional<double> tonnes =
	    ShipStat(rules, ship, pSystems, Core::EffectStat::FuelCapacity);

	// NaN fails the comparison.
	if (!tonnes || !(*tonnes >= 0.0) || !std::isfinite(*tonnes))
		return std::nullopt;
	const auto hull = rules.hulls.find(ship.hullId);
	return World::Fuel{
	    *tonnes * kKilogramsPerTonne,
	    hull == rules.hulls.end() ? 0.0 : hull->second->pelletMagazine.value_or(0.0)};
}


// The totes aboard, its opened totes taking a tote each.
std::uint64_t Carried(const World::Cargo &cargo)
{
	// World::Broken bounds the sum, so it cannot wrap.
	std::uint64_t carried = cargo.opened.size();
	for (const World::Lot &lot : cargo.lots)
		carried += lot.totes;
	return carried;
}


// The ships connected to the venue's life support.
int Connected(const entt::registry &registry, std::string_view venueId)
{
	int connected = 0;
	for (const auto [entity, lifeSupport] : registry.view<const World::LifeSupport>().each())
		connected += lifeSupport.connectedTo == venueId ? 1 : 0;
	return connected;
}


// A new ID of the kind. An exhausted counter stops the step: no rejection can give back the IDs
// issued before it.
std::string Issued(World::Identities &identities, Kind kind)
{
	std::optional<std::string> issued = identities.Issue(kind);
	if (!issued)
		throw std::overflow_error{"an ID counter is exhausted"};
	return *std::move(issued);
}


entt::entity Created(SimWorld &world, World::Identities &identities, Kind kind, std::string id)
{
	const entt::entity created = identities.Create(world.Registry(), kind, std::move(id));
	JETTISON_VERIFY(created != entt::null);
	return created;
}


// A new ship of the hull for the company at the venue, as provisioning makes the starter and a claim
// a grant's: its life support, tanks and magazine full, parked on the pad, docked, and connected to the
// venue's life support where it may be.
void Commissioned(
    SimWorld &world, Rules &rules, const std::string &shipId, std::string name,
    const std::string &companyId, const std::string &hullId, const std::string &venueId,
    entt::entity pad, bool connected)
{
	entt::registry &registry = world.Registry();
	const entt::entity ship = Created(world, rules.identities, Kind::Ship, shipId);
	registry.emplace<World::Ship>(ship, companyId, hullId, venueId, std::move(name));
	registry.emplace<World::Cargo>(ship);
	const Core::ShipClassSpec &hull = *rules.hulls.at(hullId);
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
		if (!venueId.empty())
			++ships[planetOf.at(venueId)];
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
		    Connected(registry, venueId) >= rules.connections.at(venueId))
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
	if (Connected(registry, venueId) >= rules.connections.at(venueId))
		return Result::NoServiceFree;

	const std::string companyId = Issued(identities, Kind::Company);
	const std::string shipId = Issued(identities, Kind::Ship);
	const entt::entity principal = Created(world, identities, Kind::Principal, provision.principalId);
	registry.emplace<World::Principal>(principal, provision.displayName);
	const entt::entity company = Created(world, identities, Kind::Company, companyId);
	registry.emplace<World::Company>(company, provision.principalId, std::string{companyName});
	registry.emplace<World::Stock>(company);
	registry.emplace<World::Account>(
	    Created(world, identities, Kind::CompanyAccount, companyId),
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


Result Claimed(SimWorld &world, Rules &rules, const Actor &actor, const Claim &claim)
{
	entt::registry &registry = world.Registry();
	entt::entity company = entt::null;
	std::string companyId;
	for (const auto [entity, owned, identity] :
	     registry.view<const World::Company, const World::Identity>().each())
		if (owned.principalId == actor.id)
		{
			company = entity;
			companyId = identity.id;
		}
	const auto grant =
	    std::ranges::find(rules.scenario.grants, claim.grantId, &Content::GrantDefinition::grantId);
	if (company == entt::null || grant == rules.scenario.grants.end())
		return Result::UnknownTarget;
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

	std::size_t ships = 0;
	for (const auto [entity, ship] : registry.view<const World::Ship>().each())
		ships += ship.companyId == companyId ? 1 : 0;
	paying.balance -= grant->price;
	world.Events().Emit(
	    World::Activity{
	        .what = "ship",
	        .companyId = companyId,
	        .placeId = grant->venueId,
	        .credits = -grant->price});
	registry.get_or_emplace<World::Claims>(company).grants.push_back(claim.grantId);
	Commissioned(
	    world, rules, Issued(rules.identities, Kind::Ship),
	    DefaultShipName(registry.get<const World::Company>(company).displayName, ships + 1), companyId,
	    grant->hullId, grant->venueId, pad,
	    Connected(registry, grant->venueId) < rules.connections.at(grant->venueId));
	return Result::Succeeded;
}


// A founded region's new polity runs its planet's gates from here where a station of their operator's
// serves the region, the planet's main one (D-132).
void TakeGates(
    entt::registry &registry, const Rules &rules, const std::string &regionId,
    const std::string &organisationId, const std::string &companyId)
{
	const Content::ScenarioDefinition &scenario =
	    rules.content.scenarios.find(rules.content.scenario)->second;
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
	if (treasury.balance > kMaxCredits - price)
		return Result::CapacityExceeded;

	const std::string organisationId = Issued(identities, Kind::Organisation);
	registry.emplace<World::Organisation>(
	    Created(world, identities, Kind::Organisation, organisationId),
	    Content::OrganisationKind::Polity, found.displayName, actor.id);
	registry.get<World::Region>(region).governorId = organisationId;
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


// The polity the principal directs, or null for none: one at most, founded or bought (D-147).
entt::entity PolityDirectedBy(const entt::registry &registry, const std::string &principalId)
{
	for (const auto [entity, organisation] : registry.view<const World::Organisation>().each())
		if (organisation.kind == Content::OrganisationKind::Polity &&
		    organisation.principalId == principalId)
			return entity;
	return entt::null;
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
	const std::optional<std::int64_t> price =
	    World::RegionPrice(registry, identities, region, actor.id);
	if (!price)
		return Result::NotForSale;
	if (*price > buy.most)
		return Result::InvalidPrice;
	World::Account &paying =
	    registry.get<World::Account>(identities.Find(Kind::CompanyAccount, buy.companyId));
	World::Account &treasury =
	    registry.get<World::Account>(identities.Find(Kind::PublicAccount, buy.regionId));
	if (paying.balance < *price)
		return Result::InsufficientFunds;
	if (treasury.balance > kMaxCredits - *price)
		return Result::CapacityExceeded;

	std::string organisationId;
	if (const entt::entity polity = PolityDirectedBy(registry, actor.id); polity != entt::null)
		organisationId = registry.get<const World::Identity>(polity).id;
	else
	{
		organisationId = Issued(identities, Kind::Organisation);
		std::string name = registry.get<const World::Company>(company).displayName;
		registry.emplace<World::Organisation>(
		    Created(world, identities, Kind::Organisation, organisationId),
		    Content::OrganisationKind::Polity, std::move(name), actor.id);
	}
	registry.get<World::Region>(region).governorId = organisationId;
	TakeGates(registry, rules, buy.regionId, organisationId, buy.companyId);
	paying.balance -= *price;
	treasury.balance += *price;
	world.Events().Emit(
	    World::Activity{
	        .what = "purchase",
	        .companyId = buy.companyId,
	        .placeId = buy.regionId,
	        .credits = -*price});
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
	entt::entity company = entt::null;
	std::string companyId;
	for (const auto [entity, owned, identity] :
	     registry.view<const World::Company, const World::Identity>().each())
		if (owned.principalId == actor.id)
		{
			company = entity;
			companyId = identity.id;
		}
	const entt::entity polity = PolityOf(registry, rules, apply.organisationId);
	if (company == entt::null || polity == entt::null)
		return Result::UnknownTarget;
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
	const auto count = static_cast<std::int64_t>(treasuries.size());
	const auto shareOf = [&](std::size_t at)
	{ return count == 0 ? 0 : fee / count + (at == 0 ? fee % count : 0); };
	for (std::size_t at = 0; at < treasuries.size(); ++at)
		if (treasuries[at].second->balance > kMaxCredits - shareOf(at))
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


auto HoldingKey(const World::Holding &holding)
{
	return std::tie(holding.venueId, holding.itemId);
}


// The sender's company's ship, or why a command on it is refused.
std::variant<entt::entity, Result> Owned(
    const entt::registry &registry, const Rules &rules, const Actor &actor, const std::string &shipId)
{
	const entt::entity ship = rules.identities.Find(Kind::Ship, shipId);
	if (ship == entt::null)
		return Result::UnknownTarget;
	const entt::entity company =
	    rules.identities.Find(Kind::Company, registry.get<World::Ship>(ship).companyId);
	JETTISON_VERIFY(company != entt::null);
	if (registry.get<World::Company>(company).principalId != actor.id)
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
	if (ship.dockedAt != move.venueId)
		return Result::WrongVenue;
	const auto item = rules.items.find(move.itemId);
	if (item == rules.items.end())
		return Result::UnknownTarget;
	if (move.totes == 0)
		return Result::InvalidQuantity;

	World::Stock &stock = registry.get<World::Stock>(company);
	World::Cargo &cargo = registry.get<World::Cargo>(shipEntity);
	const World::Holding key{move.venueId, move.itemId};
	const auto holding = std::ranges::lower_bound(
	    stock.holdings, HoldingKey(key), std::less<>{},
	    [](const World::Holding &held) { return HoldingKey(held); });
	const bool held = holding != stock.holdings.end() && HoldingKey(*holding) == HoldingKey(key);
	const auto lot =
	    std::ranges::lower_bound(cargo.lots, move.itemId, std::less<>{}, &World::Lot::itemId);
	const bool carried = lot != cargo.lots.end() && lot->itemId == move.itemId;

	if (aboard)
	{
		if (!held || holding->available < move.totes)
			return Result::InsufficientStock;
		std::uint64_t free =
		    rules.identities.Hold(ship, registry.try_get<World::Systems>(shipEntity)).value_or(0);
		for (const World::Lot &aboardLot : cargo.lots)
			free -= std::min(free, aboardLot.totes);
		free -= std::min<std::uint64_t>(free, cargo.opened.size());
		if (move.totes > free)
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


// How much of the item is aboard, in its unit: its opened tote's and its whole totes'.
double Aboard(const World::Cargo &cargo, std::string_view itemId, double perTote)
{
	double aboard = 0.0;
	if (const auto opened = std::ranges::find(cargo.opened, itemId, &World::Opened::itemId);
	    opened != cargo.opened.end())
		aboard = opened->quantity;
	if (const auto lot = std::ranges::find(cargo.lots, itemId, &World::Lot::itemId);
	    lot != cargo.lots.end())
		aboard += static_cast<double>(lot->totes) * perTote;
	return aboard;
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
	const std::vector<double> capacities = rules.hulls.at(registry.get<World::Ship>(ship).hullId)
	                                           ->oxygenTanks.value_or(std::vector<double>{});
	JETTISON_VERIFY(capacities.size() == lifeSupport.tanks.size());
	double room = 0.0;
	for (std::size_t tank = 0; tank < capacities.size(); ++tank)
		room += capacities[tank] - lifeSupport.tanks[tank];
	if (room <= 0.0)
		return Result::CapacityExceeded;
	World::Cargo &cargo = registry.get<World::Cargo>(ship);
	const std::string &oxygen = rules.content.tuning.lifeSupport.oxygenItemId;
	const double aboard = Aboard(cargo, oxygen, rules.oxygenPerTote);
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
	if (Aboard(cargo, cartridge, rules.cartridgesPerTote) < 1.0)
		return Result::InsufficientStock;

	// A piece is a whole cartridge: less than one left of a tote is none.
	Take(world, cargo, cartridge, rules.cartridgesPerTote, 1.0, 1.0);
	*std::ranges::min_element(lifeSupport.cartridges) =
	    rules.content.tuning.lifeSupport.cartridgeOccupantDays;
	return Result::Succeeded;
}


// A journey's refuelling at the venue the ship is docked at (SetRefuel), within its company's account
// less the reserve.
void Refuelled(SimWorld &world, const Rules &rules, entt::entity ship, std::int64_t reserve)
{
	entt::registry &registry = world.Registry();
	if (const auto *pRefuel = registry.try_get<const World::Refuel>(ship); pRefuel && !pRefuel->enabled)
		return;
	const World::Ship &record = registry.get<World::Ship>(ship);
	const std::optional<World::Fuel> tanks =
	    rules.identities.FuelTanks(record, registry.try_get<World::Systems>(ship));
	if (!tanks || !registry.all_of<World::Fuel>(ship) || record.dockedAt.empty())
		return;
	const entt::entity company = rules.identities.Find(Kind::Company, record.companyId);
	const entt::entity account = rules.identities.Find(Kind::CompanyAccount, record.companyId);
	JETTISON_VERIFY(company != entt::null && account != entt::null);
	const auto budget = [&] { return registry.get<World::Account>(account).balance - reserve; };
	const Content::FuelTuning &fuel = rules.content.tuning.fuel;
	const Content::DriveDefinition *pClass = Content::DriveOf(rules.content, record.hullId);
	JETTISON_VERIFY(pClass != nullptr);
	const std::string &pellets = pClass->pelletItemId;
	const Core::ItemNode &pelletItem = Content::PelletItem(rules.content, *pClass);
	const double pelletsPerTote =
	    pelletItem.unitsPerCubicMetre / static_cast<double>(Core::kTotesPerIbc);

	// A magazine is in kilograms, its pellets bought and carried by their item's unit.
	const double kilogramsPerUnit = Content::KilogramsPerUnit(pelletItem);
	const bool byTheUnit = pelletItem.unitType != Core::TradeUnit::Kilogram;

	// Whole totes of reaction mass, straight from the warehouse into the tanks.
	const double room = tanks->reactionMass - registry.get<World::Fuel>(ship).reactionMass;
	if (const auto totes = static_cast<std::uint64_t>(std::clamp(
	        std::floor(room / rules.reactionMassPerTote), 0.0,
	        static_cast<double>(Core::kMaxWarehouseTotes)));
	    totes > 0)
		if (const std::uint64_t bought = rules.buy(
		        world, record.companyId, record.dockedAt, fuel.reactionMassItemId, totes, budget());
		    bought > 0)
		{
			World::Stock &stock = registry.get<World::Stock>(company);
			const World::Holding key{record.dockedAt, fuel.reactionMassItemId};
			const auto holding = std::ranges::lower_bound(
			    stock.holdings, HoldingKey(key), std::less<>{},
			    [](const World::Holding &held) { return HoldingKey(held); });
			JETTISON_VERIFY(
			    holding != stock.holdings.end() && HoldingKey(*holding) == HoldingKey(key) &&
			    holding->available >= bought);
			holding->available -= bought;
			if (holding->available == 0 && holding->reserved == 0)
				stock.holdings.erase(holding);
			world.Events().Emit(Trade::Consumed{fuel.reactionMassItemId, bought, record.dockedAt});
			World::Fuel &held = registry.get<World::Fuel>(ship);
			held.reactionMass = std::min(
			    tanks->reactionMass,
			    held.reactionMass + (static_cast<double>(bought) * rules.reactionMassPerTote));
		}

	// The totes of pellets the magazine's room needs, less those aboard, as far as the hold has room
	// for them, loaded as Load would.
	const std::uint64_t hold =
	    rules.identities.Hold(record, registry.try_get<World::Systems>(ship)).value_or(0);
	const std::uint64_t carried = Carried(registry.get<World::Cargo>(ship));
	const double kilogramsPerTote = pelletsPerTote * kilogramsPerUnit;
	const std::uint64_t wanted = std::min(
	    PelletTotes(
	        fuel, tanks->pellets, registry.get<World::Fuel>(ship).pellets,
	        Aboard(registry.get<World::Cargo>(ship), pellets, pelletsPerTote) * kilogramsPerUnit,
	        kilogramsPerTote),
	    hold > carried ? hold - carried : 0);
	if (wanted > 0)
		if (const std::uint64_t bought =
		        rules.buy(world, record.companyId, record.dockedAt, pellets, wanted, budget());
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
	const double space = tanks->pellets - held.pellets;

	// In units: whole ones of an item traded by the unit, as far as they fit.
	const double fits = byTheUnit ? std::floor(space / kilogramsPerUnit) : space;
	if (const double given = std::min(fits, Aboard(cargo, pellets, pelletsPerTote)); given > 0.0)
	{
		const auto sealed = [&]
		{
			const auto lot = std::ranges::find(cargo.lots, pellets, &World::Lot::itemId);
			return lot == cargo.lots.end() ? std::uint64_t{0} : lot->totes;
		};
		const std::uint64_t before = sealed();
		Take(world, cargo, pellets, pelletsPerTote, given, 0.0);
		held.pellets = given == space
		                   ? tanks->pellets
		                   : std::min(tanks->pellets, held.pellets + given * kilogramsPerUnit);

		// The sealed totes opened leave a job's lot of pellets, after any aboard beyond it.
		if (auto *pJob = registry.try_get<World::Job>(ship); pJob != nullptr)
		{
			const std::uint64_t opened = before - sealed();
			const std::uint64_t spare = before > pJob->totes ? before - pJob->totes : 0;
			World::LeaveLot(*pJob, pellets, opened > spare ? opened - spare : 0);
		}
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


Result Upgraded(SimWorld &world, const Rules &rules, const Actor &actor, const Upgrade &upgrade)
{
	entt::registry &registry = world.Registry();
	const auto owned = Owned(registry, rules, actor, upgrade.shipId);
	if (const Result *refused = std::get_if<Result>(&owned))
		return *refused;
	const entt::entity shipEntity = std::get<entt::entity>(owned);
	const auto offer = rules.offers.find(upgrade.offerId);
	if (offer == rules.offers.end())
		return Result::UnknownTarget;
	const World::Ship &ship = registry.get<World::Ship>(shipEntity);
	if (ship.dockedAt.empty())
		return Result::NotDocked;
	if (upgrade.tier == 0)
		return Result::InvalidQuantity;

	const Content::OfferDefinition &terms = *offer->second;
	const Core::SkillNode &skill = *rules.skills.at(terms.skillId);
	const World::Systems *pSystems = registry.try_get<World::Systems>(shipEntity);
	World::Systems systems = pSystems ? *pSystems : World::Systems{};
	const auto tierOf = [&systems](std::string_view skillId)
	{
		const auto fitted = std::ranges::find(systems.fitted, skillId, &World::Fitting::skillId);
		return fitted == systems.fitted.end() ? 0 : fitted->tier;
	};
	const auto fitted = static_cast<std::uint32_t>(tierOf(skill.skillId));
	if (upgrade.tier <= fitted)
		return Result::AlreadyFitted;
	if (upgrade.tier != fitted + 1 || upgrade.tier > static_cast<std::uint32_t>(terms.maxTier))
		return Result::NotFittable;

	const auto at =
	    std::ranges::lower_bound(systems.fitted, skill.skillId, {}, &World::Fitting::skillId);
	if (at != systems.fitted.end() && at->skillId == skill.skillId)
		at->tier = static_cast<int>(upgrade.tier);
	else
		systems.fitted.insert(at, {skill.skillId, static_cast<int>(upgrade.tier)});
	const auto hull = rules.hulls.find(ship.hullId);
	if (hull == rules.hulls.end() || !Fits(rules, *hull->second, systems))
		return Result::NotFittable;

	// A system that took room away could leave the cargo aboard more than the hold.
	const std::optional<std::uint64_t> hold = Hold(rules, ship, &systems);
	if (!hold || *hold < Carried(registry.get<World::Cargo>(shipEntity)))
		return Result::CapacityExceeded;
	World::Account &account =
	    registry.get<World::Account>(rules.identities.Find(Kind::CompanyAccount, ship.companyId));
	if (account.balance < terms.cost)
		return Result::InsufficientFunds;

	account.balance -= terms.cost;
	world.Events().Emit(
	    World::Activity{
	        .what = "fitting",
	        .companyId = ship.companyId,
	        .shipId = upgrade.shipId,
	        .placeId = ship.dockedAt,
	        .credits = -terms.cost});
	registry.emplace_or_replace<World::Systems>(shipEntity, std::move(systems));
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
	std::vector<entt::entity> ships;
	for (const auto [ship, lifeSupport] : registry.view<const World::LifeSupport>().each())
		ships.push_back(ship);
	std::ranges::sort(ships, {}, [](entt::entity ship) { return entt::to_integral(ship); });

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
			if (int &taken = connected[record.dockedAt]; taken < rules.connections.at(record.dockedAt))
			{
				lifeSupport.connectedTo = record.dockedAt;
				++taken;
			}
		if (!lifeSupport.connectedTo.empty())
			continue;
		const double occupantDays =
		    rules.hulls.at(record.hullId)->occupants.value_or(0) * step / kSecondsPerDay;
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
		    connected[record.dockedAt] < rules.connections.at(record.dockedAt))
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
		    rules.hulls.at(record.hullId)->occupants.value_or(0) * step / kSecondsPerDay;
		for (std::uint64_t each = 0; each < passed; ++each)
			DrawStep(registry, ship, lifeSupport, occupantDays, tuning.oxygenKilogramsPerOccupantDay);
	}
}


// SetFees, from the principal directing the venue's operator, checked before it writes.
Result FeesSet(SimWorld &world, const Rules &rules, const Actor &actor, const SetFees &set)
{
	entt::registry &registry = world.Registry();
	const entt::entity broker = rules.identities.Find(Kind::Broker, set.venueId);
	const entt::entity market = rules.identities.Find(Kind::Market, set.venueId);
	if (broker == entt::null || market == entt::null)
		return Result::UnknownTarget;
	const entt::entity organisation =
	    rules.identities.Find(Kind::Organisation, registry.get<const World::Broker>(broker).operatorId);
	if (organisation == entt::null)
		return Result::NotAuthorised;
	const std::string &director = registry.get<const World::Organisation>(organisation).principalId;
	if (director.empty() || director != actor.id)
		return Result::NotAuthorised;
	World::Fees &posted = registry.get<World::Fees>(market);
	const World::Fees &fees = set.fees;
	if (!std::ranges::equal(
	        fees.classes, posted.classes, {}, &World::ClassFees::padClass,
	        &World::ClassFees::padClass) ||
	    std::ranges::any_of(
	        fees.classes,
	        [](const World::ClassFees &each) { return each.docking < 0 || each.berthPerHour < 0; }) ||
	    fees.berthPerOccupantHour < 0 || fees.arrearsRateBps < 0)
		return Result::InvalidQuantity;
	if (fees.arrearsRateBps > rules.content.tuning.charges.maxArrearsRateBps)
		return Result::RateTooHigh;
	posted = fees;
	return Result::Succeeded;
}


// A day's interest on what is owed at the yearly rate in basis points, compounded: added to it in whole
// credits, the part of a credit left carried to the next day.
void Accrue(std::int64_t &owed, std::int64_t &carry, int rateBps)
{
	const std::int64_t part = owed % World::kRateYear * rateBps + carry;
	const std::int64_t interest = owed / World::kRateYear * rateBps + part / World::kRateYear;
	owed += std::min(interest, kMaxCredits - owed);
	carry = part % World::kRateYear;
}


// The fee at the level, in basis points of it, to the nearest credit, a half up; at most kMaxCredits.
std::int64_t AtLevel(std::int64_t fee, int levelBps)
{
	constexpr std::int64_t kWhole = World::kDefaultLevelBps;
	if (levelBps > 0 && fee / kWhole >= kMaxCredits / levelBps)
		return kMaxCredits;
	return fee / kWhole * levelBps + (fee % kWhole * levelBps + kWhole / 2) / kWhole;
}


// Each AI-run venue's level and fees by its station's occupancy as the day's last step ends
// (kPricingSystem), in the scenario's order of venues.
void Price(SimWorld &world, const Rules &rules)
{
	if ((world.Clock().Step() + 1) % (rules.hourSteps * 24) != 0)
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
	}
}


// The first step pricing has to run in (Jettison::Sim::Quiet): the day's last.
std::uint64_t PriceNext(const SimWorld &world, const Rules &rules)
{
	const std::uint64_t day = rules.hourSteps * 24;
	const std::uint64_t now = world.Clock().Step();
	return now + (day - 1 - now % day);
}


// The fines companies owe, paid from their accounts as far as they hold, in entity order, as the day
// ends a day's interest first (D-140).
void Collect(SimWorld &world, const Rules &rules, bool dayEnds)
{
	entt::registry &registry = world.Registry();
	std::vector<entt::entity> companies;
	for (const entt::entity company : registry.view<const World::Debts>())
		companies.push_back(company);
	std::ranges::sort(companies, {}, [](entt::entity company) { return entt::to_integral(company); });
	for (const entt::entity company : companies)
	{
		const std::string &companyId = registry.get<const World::Identity>(company).id;
		World::Account &account =
		    registry.get<World::Account>(rules.identities.Find(Kind::CompanyAccount, companyId));
		std::vector<World::Debt> &debts = registry.get<World::Debts>(company).debts;
		for (World::Debt &debt : debts)
		{
			if (dayEnds)
				Accrue(debt.owed, debt.carry, rules.content.tuning.charges.arrearsRateBps);
			World::Account &creditor =
			    registry.get<World::Account>(rules.identities.Find(debt.kind, debt.id));
			const std::int64_t paid =
			    std::min({debt.owed, account.balance, kMaxCredits - creditor.balance});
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


// The fines owed (Collect), then the hour's berth fee of every docked ship, in entity order, as the
// hour's last step ends (kBerthSystem), on the day's last its arrears' interest first.
void Berth(SimWorld &world, const Rules &rules)
{
	if ((world.Clock().Step() + 1) % rules.hourSteps != 0)
		return;
	entt::registry &registry = world.Registry();
	std::vector<entt::entity> ships;
	for (const auto [ship, record] : registry.view<const World::Ship>().each())
		if (!record.dockedAt.empty())
			ships.push_back(ship);
	std::ranges::sort(ships, {}, [](entt::entity ship) { return entt::to_integral(ship); });
	const bool dayEnds = (world.Clock().Step() + 1) % (rules.hourSteps * 24) == 0;
	Collect(world, rules, dayEnds);
	for (const entt::entity ship : ships)
	{
		const World::Ship &record = registry.get<const World::Ship>(ship);
		const entt::entity market = rules.identities.Find(Kind::Market, record.dockedAt);
		JETTISON_VERIFY(market != entt::null);
		const World::Fees &fees = registry.get<const World::Fees>(market);
		const World::ClassFees *pClass =
		    World::Find(fees, Content::FeeClass(rules.content, record.hullId));
		JETTISON_VERIFY(pClass != nullptr);

		// The occupants' share while the venue's life support keeps them (D-047, D-100).
		const auto *pSupport = registry.try_get<const World::LifeSupport>(ship);
		const std::int64_t occupants = pSupport && pSupport->connectedTo == record.dockedAt
		                                   ? rules.hulls.at(record.hullId)->occupants.value_or(0)
		                                   : 0;
		const std::int64_t share =
		    occupants == 0 ? 0
		                   : std::min(fees.berthPerOccupantHour, kMaxCredits / occupants) * occupants;
		const std::int64_t fee =
		    pClass->berthPerHour + std::min(share, kMaxCredits - pClass->berthPerHour);
		const auto *pArrears = registry.try_get<const World::Arrears>(ship);
		World::Arrears arrears = pArrears ? *pArrears : World::Arrears{};
		if (dayEnds)
			Accrue(
			    arrears.owed, arrears.carry,
			    std::min(fees.arrearsRateBps, rules.content.tuning.charges.maxArrearsRateBps));
		const std::int64_t owed = arrears.owed;
		const std::int64_t due = owed + std::min(fee, kMaxCredits - owed);
		World::Account &account =
		    registry.get<World::Account>(rules.identities.Find(Kind::CompanyAccount, record.companyId));
		World::Account &venue =
		    registry.get<World::Account>(rules.identities.Find(Kind::VenueAccount, record.dockedAt));
		const std::int64_t paid = std::min({due, account.balance, kMaxCredits - venue.balance});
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

		// The hour's fee is a holding charge of the lot a standing job has aboard (D-097).
		if (auto *pJob = registry.try_get<World::Job>(ship); pJob && pJob->totes > 0)
			pJob->charges += std::min(fee, kMaxCredits - pJob->charges);
		if (due > paid)
			registry.emplace_or_replace<World::Arrears>(
			    ship, due - paid, arrears.carry, pArrears ? arrears.since : world.Clock().Step());
		else
			registry.remove<World::Arrears>(ship);
	}
}


// The first step the berth fee has to run in (Jettison::Sim::Quiet): the hour's last, while a ship
// is docked or a company owes a fine; otherwise never, as no other step charges anything.
std::uint64_t BerthNext(const SimWorld &world, const Rules &rules)
{
	const entt::registry &registry = world.Registry();
	const auto ships = registry.view<const World::Ship>();
	if (registry.view<const World::Debts>().empty() &&
	    std::ranges::none_of(
	        ships,
	        [&](entt::entity ship) { return !ships.get<const World::Ship>(ship).dockedAt.empty(); }))
		return std::numeric_limits<std::uint64_t>::max();
	const std::uint64_t now = world.Clock().Step();
	return now + (rules.hourSteps - 1 - now % rules.hourSteps);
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
	const Content::ScenarioDefinition &scenario = content.scenarios.find(content.scenario)->second;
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
		RegisterType<Move>("Manifest.Company.Move")
		    .Field<&Move::shipId>("shipId", kSaved)
		    .Field<&Move::venueId>("venueId", kSaved)
		    .Field<&Move::itemId>("itemId", kSaved)
		    .Field<&Move::totes>("totes", kSaved);
		RegisterType<Service>("Manifest.Company.Service").Field<&Service::shipId>("shipId", kSaved);
		RegisterType<Upgrade>("Manifest.Company.Upgrade")
		    .Field<&Upgrade::shipId>("shipId", kSaved)
		    .Field<&Upgrade::offerId>("offerId", kSaved)
		    .Field<&Upgrade::tier>("tier", kSaved);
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
		return true;
	}();
	(void)registered;
}


void RegisterCommands(
    SimWorld &world, Command::Requests &requests, World::Identities &identities, Travel::Fleet &fleet,
    const Content::ContentSet &content)
{
	const auto selected = content.scenarios.find(content.scenario);
	if (selected == content.scenarios.end())
		throw std::invalid_argument{"the content set has no scenario selected"};
	auto rules = std::make_shared<Rules>(identities, fleet, content, selected->second);
	const double hourSteps = std::round(kSecondsPerHour / world.FixedStep());
	if (!(hourSteps >= 1.0) || std::abs(hourSteps * world.FixedStep() - kSecondsPerHour) > 1e-6)
		throw std::invalid_argument{"a simulation hour is not a whole number of the world's steps"};
	rules->hourSteps = static_cast<std::uint64_t>(hourSteps);
	for (const Content::ItemSelection &selection : selected->second.items)
	{
		const auto item =
		    std::ranges::find(content.gameMode.items, selection.itemId, &Core::ItemNode::itemId);
		JETTISON_VERIFY(item != content.gameMode.items.end());
		rules->items.emplace(selection.itemId, &*item);
	}
	for (const Core::ShipClassSpec &hull : content.hulls)
		rules->hulls.emplace(hull.hullId, &hull);
	for (const Core::SkillNode &skill : content.gameMode.skills)
		rules->skills.emplace(skill.skillId, &skill);
	for (const Content::OfferDefinition &offer : content.offers)
		if (rules->skills.contains(offer.skillId))
			rules->offers.emplace(offer.offerId, &offer);

	// Content refuses these too; a set built some other way is refused here.
	for (const Core::ShipClassSpec &hull : content.hulls)
		if (!Hold(*rules, {{}, hull.hullId, {}, {}}, nullptr))
			throw std::invalid_argument{std::format(
			    "hull '{}' has a CargoVolume of {}, not a whole number of totes up to {}", hull.hullId,
			    hull.baseStats.at(Core::EffectStat::CargoVolume), Core::kMaxHoldTotes)};
	std::vector<std::string> padClasses;
	padClasses.reserve(content.tuning.charges.padClasses.size());
	for (const Content::ClassChargesTuning &charged : content.tuning.charges.padClasses)
		padClasses.push_back(charged.padClass);
	std::ranges::sort(padClasses);
	identities.SetCharges(std::move(padClasses), content.tuning.charges.maxArrearsRateBps);
	std::vector<std::string> grants;
	for (const Content::GrantDefinition &grant : selected->second.grants)
		grants.push_back(grant.grantId);
	identities.SetGrants(std::move(grants));
	identities.SetHolds([rules](const World::Ship &ship, const World::Systems *pSystems)
	                    { return Hold(*rules, ship, pSystems); });
	identities.SetFuelTanks([rules](const World::Ship &ship, const World::Systems *pSystems)
	                        { return FuelTanks(*rules, ship, pSystems); });

	std::map<std::string, World::Installed, std::less<>> installed;
	for (const Core::ShipClassSpec &hull : content.hulls)
	{
		installed.emplace(
		    hull.hullId, World::Installed{
		                     hull.oxygenTanks.value_or(std::vector<double>{}),
		                     static_cast<std::size_t>(hull.scrubberCartridges.value_or(0))});
	}
	const Content::LifeSupportTuning &lifeSupport = content.tuning.lifeSupport;
	identities.SetLifeSupport(std::move(installed), lifeSupport.cartridgeOccupantDays);
	identities.SetRegionPrice(content.tuning.company.regionPrice);
	for (const Content::VenueDefinition &venue : selected->second.venues)
		rules->connections.emplace(venue.venueId, venue.lifeSupportCapacity);

	// Content holds both to items of the game mode traded in their units.
	const auto perTote = [&content](const std::string &itemId)
	{
		const auto item = std::ranges::find(content.gameMode.items, itemId, &Core::ItemNode::itemId);
		JETTISON_VERIFY(item != content.gameMode.items.end());
		return item->unitsPerCubicMetre / static_cast<double>(Core::kTotesPerIbc);
	};
	rules->oxygenPerTote = perTote(lifeSupport.oxygenItemId);
	rules->cartridgesPerTote = perTote(lifeSupport.cartridgeItemId);
	rules->reactionMassPerTote = perTote(content.tuning.fuel.reactionMassItemId);
	rules->buy = Trade::MakeBuyer(world, identities, content);
	fleet.SetRevoker([&identities, &content](
	                     SimWorld &target, const std::string &companyId, const std::string &polityId)
	                 { Revoke(target, identities, content, companyId, polityId); });
	fleet.SetRefueller([rules](SimWorld &target, entt::entity ship, std::int64_t reserve)
	                   { Refuelled(target, *rules, ship, reserve); });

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
	    { return Moved(target, *rules, actor, move, true); });
	requests.Register<Move>(
	    std::string{kUnload}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const Move &move)
	    { return Moved(target, *rules, actor, move, false); });
	requests.Register<Service>(
	    std::string{kRefill}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const Service &service)
	    { return Refilled(target, *rules, actor, service); });
	requests.Register<Service>(
	    std::string{kReplace}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const Service &service)
	    { return Replaced(target, *rules, actor, service); });
	requests.Register<Upgrade>(
	    std::string{kUpgrade}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const Upgrade &upgrade)
	    { return Upgraded(target, *rules, actor, upgrade); });
	requests.Register<SetRefuel>(
	    std::string{kSetRefuel}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const SetRefuel &set)
	    { return RefuelSet(target, *rules, actor, set); });
	requests.Register<SetFees>(
	    std::string{kSetFees}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const SetFees &set)
	    { return FeesSet(target, *rules, actor, set); });

	world.RegisterSystem(
	    {.name = std::string{kLifeSupportSystem},
	     .phase = Jettison::Ecs::TickPhase::Simulation,
	     .access = Jettison::Ecs::Access::Of<World::LifeSupport, World::Ship, World::Job>()
	                   .Writing<World::LifeSupport, World::Job>(),
	     .after = {std::string{Travel::kSystem}},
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
	                   World::Debts>()
	                   .Writing<World::Account, World::Arrears, World::Job, World::Debts>(),
	     .after = {std::string{kPricingSystem}},
	     .run = [rules, &world](entt::registry &, double) { Berth(world, *rules); }},
	    {.next = [rules](const SimWorld &target) { return BerthNext(target, *rules); }});
}
} // namespace Manifest::Company
