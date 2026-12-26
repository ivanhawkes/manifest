#include <manifest/travel/Travel.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <limits>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <glm/geometric.hpp>

#include <jettison/ai/Helm.h>
#include <jettison/ai/Steering.h>
#include <jettison/core/Assert.h>
#include <jettison/dock/Docks.h>
#include <jettison/math/Integer.h>
#include <jettison/physics/Components.h>
#include <jettison/physics/Flight.h>
#include <jettison/physics/Parts.h>
#include <jettison/physics/PhysicsWorld.h>
#include <jettison/reflect/Reflect.h>
#include <jettison/sim/Order.h>
#include <jettison/sim/Snapshot.h>
#include <jettison/spatial/FrameIndices.h>
#include <jettison/time/FixedStep.h>
#include <jettison/transit/Link.h>
#include <jettison/transit/Portal.h>
#include <jettison/transit/Profile.h>
#include <jettison/transit/Slot.h>
#include <manifest/space/Cruise.h>
#include <manifest/space/Gates.h>
#include <manifest/space/Lanes.h>
#include <manifest/space/StarSystem.h>
#include <manifest/space/StarSystemFrame.h>
#include <manifest/space/Types.h>

#include <manifest/config/SimulationConfig.h>
#include <manifest/content/Content.h>
#include <manifest/content/Definitions.h>
#include <manifest/content/Gear.h>
#include <manifest/content/PadPoles.h>
#include <manifest/travel/Customs.h>
#include <manifest/travel/Passengers.h>
#include <manifest/travel/Raids.h>
#include <manifest/types/Pricing.h>
#include <manifest/types/Units.h>
#include <manifest/world/LifeSupport.h>
#include <manifest/world/Social.h>
#include <manifest/world/State.h>
#include <manifest/world/World.h>

namespace Manifest::Travel
{
namespace
{
using Command::Actor;
using Command::Result;
using Jettison::Sim::SimWorld;
using World::Failure;
using World::Kind;
using World::Leg;
namespace Ai = Jettison::Ai;
namespace Dock = Jettison::Dock;
namespace Physics = Jettison::Physics;
namespace Sim = Jettison::Sim;

constexpr double kMilligramsPerKilogram = 1.0e6;

// A closing speed is billed to the nearest millimetre a second, the one conversion from the physics's
// floats (D-156); the bill's rate is for tonnes and metres, so its divisor is a tonne's kilograms and a
// metre's millimetres squared.
constexpr double kMillimetresPerMetre = 1000.0;
constexpr std::int64_t kKilogramsPerTonne = 1000;
constexpr std::int64_t kSquareMillimetresPerSquareMetre = 1'000'000;

// The share of the steps a ship's air is reckoned to last that it surely does, whatever each step's
// draw rounds to: past the rounding of a hundred million draws.
constexpr double kSurelyDrawn = 1.0 - 1.0e-6;

// A share of full as the wire has it, in this many steps either way.
constexpr int kFullSteps = std::numeric_limits<std::int8_t>::max();

// Each frame world's physics capacities. Ships fly on rails, so physics is nearly idle: Jettison's J07
// measured at most 25 bodies, 4 pairs and 3 contacts in a frame world. Ten times the bodies, with
// floors for pairs and contacts, saves about 0.57 MB a frame world over the engine's defaults.
constexpr Physics::PhysicsSettings kPhysicsSettings{
    .maxBodies = 256, .maxBodyPairs = 1024, .maxContactConstraints = 512};

// What the command and the system run on.
struct Rules
{
	World::Identities &identities;
	const Content::ContentSet &content;
	Fleet fleet;

	// kHelmLeaseSeconds in whole steps, rounded up.
	std::uint64_t leaseSteps{0};

	// kOneContactSeconds likewise.
	std::uint64_t oneContactSteps{0};

	// The tuning's bookings windows in whole steps, rounded up (L04).
	std::uint64_t arrivalSteps{0};
	std::uint64_t queueSteps{0};
};


// The ship's open booking at the venue, or null.
const World::Booking *Booked(
    const entt::registry &registry, entt::entity ship, std::string_view venueId)
{
	const auto *pBooking = registry.try_get<const World::Booking>(ship);
	return pBooking && pBooking->Open() && pBooking->venueId == venueId ? pBooking : nullptr;
}


World::Booking *Booked(entt::registry &registry, entt::entity ship, std::string_view venueId)
{
	return Booked(std::as_const(registry), ship, venueId) ? &registry.get<World::Booking>(ship)
	                                                      : nullptr;
}


// The ship's booking the platform's venue honours now: its visit there, begun in its arrival window.
const World::Booking *Honoured(const entt::registry &registry, entt::entity platform, entt::entity ship)
{
	const auto *pBooking = registry.try_get<const World::Booking>(ship);
	const auto *pRails = registry.try_get<const Physics::OnRails>(platform);
	return pBooking && pRails && pBooking->state == World::BookingState::Visit &&
	               pBooking->venueId == pRails->body
	           ? pBooking
	           : nullptr;
}


// The game's admission at a station (Dock::Control::admit, L04): a ship of the hosted world whose
// company the venue's terms deny, with no booking there, refused; anything else admitted.
std::optional<Sim::Reason> Admit(
    const SimWorld &world, const Rules &rules, const Dock::RequestBerth &request)
{
	const entt::registry &registry = world.Registry();
	const auto *pRails = registry.try_get<const Physics::OnRails>(request.platform);
	if (!pRails || !registry.all_of<World::Ship>(request.vehicle) ||
	    !Content::FindVenue(rules.content, pRails->body) ||
	    World::Admits(registry, rules.identities, rules.content, pRails->body, request.vehicle))
		return std::nullopt;
	return Sim::Reason{std::string{kDeniedReason}, {}};
}


// The game's rank of a ship in a station's queue (Dock::Control::rank, L04): 0 for one whose visit
// the venue does not honour, served first come, first served; above that, one more for each honoured
// ship queued there it comes before, by its priority class, then the step it was accepted, then its ID.
std::int64_t Rank(const SimWorld &world, entt::entity platform, entt::entity ship)
{
	const entt::registry &registry = world.Registry();
	const World::Booking *pMine = Honoured(registry, platform, ship);
	if (!pMine)
		return 0;
	const auto order = [&registry](const World::Booking &booking, entt::entity of)
	{
		return std::tuple{
		    -static_cast<int>(booking.priority), booking.accepted,
		    std::string_view{registry.get<const World::Identity>(of).id}};
	};
	std::int64_t rank = 1;
	for (const entt::entity other : registry.get<const Dock::Platform>(platform).queue)
		if (const World::Booking *pOther = Honoured(registry, platform, other);
		    other != ship && pOther && order(*pMine, ship) < order(*pOther, other))
			++rank;
	return rank;
}


// The star system a ship is in as the world has it now, the gate sites added to it with it (L11), or
// null: what a journey is flown in.
const Space::StarSystem *LiveSystemOf(
    const entt::registry &registry, const Fleet &fleet, entt::entity ship)
{
	const auto *inSystem = registry.try_get<Sim::InFrame>(ship);
	return inSystem ? fleet.Cruises().SystemIn(inSystem->frame, registry) : nullptr;
}


// The star system a ship is in as content has it, or null.
const Space::StarSystem *SystemOf(
    const entt::registry &registry, const Content::ContentSet &content, entt::entity ship)
{
	const auto *inSystem = registry.try_get<Sim::InFrame>(ship);
	if (!inSystem)
		return nullptr;
	const auto system = std::ranges::find(
	    content.systems, inSystem->frame,
	    [](const Space::StarSystem &each) { return Sim::FrameId(each.name); });
	return system == content.systems.end() ? nullptr : &*system;
}


// The cruise to the body, a station or a gate, settled from where the ship is now, as the cruise's
// start settles it (Space::SettleCruise); none for one refused, the result its reason.
std::optional<Space::SettledCruise> Settle(
    const SimWorld &world, const Space::StarSystem &system, const Space::CruiseDrive &drive,
    entt::entity ship, std::string_view body, Result &result)
{
	const entt::registry &registry = world.Registry();
	const auto *pFrame = registry.try_get<Physics::LocalFrame>(ship);
	const auto *pVelocity = registry.try_get<Physics::Velocity>(ship);
	Space::Settlement settlement = Space::SettleCruise(
	    system, drive, registry.get<Sim::Transform>(ship).position,
	    pFrame ? std::string_view{pFrame->body} : std::string_view{},
	    pVelocity ? glm::dvec3{pVelocity->linear} : glm::dvec3{0.0},
	    Space::CruiseTarget{std::string{body}, glm::dvec3{0.0}, std::string{}, glm::dvec3{0.0}},
	    world.Clock().Now(), world.FixedStep());
	if (settlement.cruise)
		return std::move(settlement.cruise);
	result =
	    settlement.refusal == Space::Reason::InsideRadius ? Result::InsideRadius : Result::NoCourse;
	return std::nullopt;
}


// A sphere an override lights its drive within, and what it is fined there: a planet's, each part owed
// to a region on it, by region ID, as its governor's fines make it (D-154).
struct Sphere
{
	const Space::Body *pBody{nullptr};
	std::int64_t fine{0};
	std::vector<std::int64_t> regionShares{};
};

// What an override (W22b) costs as its journey starts: the spheres the drive keeps from that either
// end lies in now (ExclusionOf), each an end's, and their fines' sum.
struct Overridden
{
	std::vector<Sphere> spheres;
	std::int64_t fine{0};
};


// What the planet fines an override, in basis points of the drive's fine, by its sickest region's
// health (D-136); all of it where nobody lives.
std::int64_t HealthFineBps(
    const entt::registry &registry, const Content::TuningDefinition &tuning, std::string_view planetId)
{
	double health = std::numeric_limits<double>::infinity();
	for (const auto [entity, region] : registry.view<const World::Region>().each())
		if (region.planetId == planetId)
			health = std::min(health, region.health);
	std::int64_t bps = Core::kWholeBps;
	for (const Content::HealthFine &step : tuning.healthFines)
		if (health < step.belowHealth)
			bps = step.fineBps;
	return bps;
}


// The regions on a planet, by region ID.
std::vector<std::pair<std::string, entt::entity>> RegionsOn(
    const entt::registry &registry, std::string_view planetId)
{
	std::vector<std::pair<std::string, entt::entity>> regions;
	for (const auto [entity, region, identity] :
	     registry.view<const World::Region, const World::Identity>().each())
		if (region.planetId == planetId)
			regions.emplace_back(identity.id, entity);
	std::ranges::sort(regions);
	return regions;
}


// What a region fines an override, in basis points of the tuning's fine: its governor's, where a player
// directs it, and the tuning's own where one the AI runs, or none, does (D-154).
std::int64_t RegionFineBps(
    const entt::registry &registry, const World::Identities &identities, entt::entity region)
{
	const std::optional<std::string_view> director =
	    World::DirectorOf(registry, identities, registry.get<const World::Region>(region));
	const auto *pFines = registry.try_get<const World::Fines>(region);
	return director && !director->empty() && pFines ? pFines->overrideBps : World::kDefaultFineBps;
}


// None for a drive that has no override record, or no profile to fly.
std::optional<Overridden> OverrideOf(
    const SimWorld &world, const World::Identities &identities, const Content::ContentSet &content,
    entt::entity ship, std::string_view venueId)
{
	const entt::registry &registry = world.Registry();
	const Content::DriveDefinition *pClass =
	    Content::DriveOf(content, registry.get<const World::Ship>(ship).hullId);
	const auto *pDrive = registry.try_get<Space::CruiseDrive>(ship);
	const Space::StarSystem *pSystem = SystemOf(registry, content, ship);
	const auto *pFrame = registry.try_get<Physics::LocalFrame>(ship);
	if (!pClass || !pClass->override || !pDrive || !pDrive->profile || !pSystem || !pFrame)
		return std::nullopt;
	const std::int64_t whole = pClass->override->fineCredits;
	const Exclusion exclusion =
	    ExclusionOf(registry, content, *pSystem, *pClass, pFrame->body, venueId);
	const std::vector<glm::dvec3> bodies = Space::EvaluateSystem(*pSystem, world.Clock().Now());
	Overridden overridden;
	for (const glm::dvec3 &end :
	     {registry.get<const Sim::Transform>(ship).position,
	      registry.get<const Sim::Transform>(StationOf(registry, content, venueId)).position})
		for (const Space::Keepout &keepout : exclusion.keepouts)
		{
			const int body = pSystem->Find(keepout.body);
			if (body >= 0 &&
			    glm::distance(end, bodies[static_cast<std::size_t>(body)]) < keepout.radius)
				overridden.spheres.push_back({&pSystem->bodies[static_cast<std::size_t>(body)], 0});
		}

	// The drive's fine shared evenly, the remainder to the first, each share raised by its planet. A
	// planet's is shared evenly again among its regions, each part as its region's governor fines.
	for (std::size_t at = 0; at < overridden.spheres.size(); ++at)
	{
		Sphere &sphere = overridden.spheres[at];
		const bool station = sphere.pBody->kind == Space::BodyKind::Station;
		const Content::VenueDefinition *pVenue =
		    station ? Content::FindVenue(content, sphere.pBody->name) : nullptr;
		const std::int64_t share = World::ShareOf(whole, overridden.spheres.size(), at);
		sphere.fine =
		    share *
		    HealthFineBps(registry, content.tuning, pVenue ? pVenue->planetId : sphere.pBody->name) /
		    Core::kWholeBps;
		if (!station)
		{
			const auto regions = RegionsOn(registry, sphere.pBody->name);
			std::int64_t scaled = 0;
			for (std::size_t region = 0; region < regions.size(); ++region)
			{
				sphere.regionShares.push_back(
				    World::ShareOf(sphere.fine, regions.size(), region) *
				    RegionFineBps(registry, identities, regions[region].second) / Core::kWholeBps);
				scaled += sphere.regionShares.back();
			}
			if (!regions.empty())
				sphere.fine = scaled;
		}
		overridden.fine += sphere.fine;
	}
	return overridden;
}


// What is due from the company to a venue's or a region's account, paid as far as the credits go, which
// it is taken from, and the rest owed (World::Debts) with the organisation that runs it. Whether any
// is.
bool Levy(
    entt::registry &registry, const World::Identities &identities, const std::string &companyId,
    Kind kind, const std::string &id, const std::string &organisationId, std::int64_t due,
    std::int64_t &credits)
{
	const std::int64_t paid = std::min(due, credits);
	credits -= paid;
	const entt::entity account = identities.Find(kind, id);
	if (account == entt::null)
		return false;
	registry.get<World::Account>(account).balance += paid;
	if (paid == due)
		return false;
	std::vector<World::Debt> &debts =
	    registry.get_or_emplace<World::Debts>(identities.Require(Kind::Company, companyId)).debts;
	auto debt = std::ranges::find_if(
	    debts, [&](const World::Debt &each) { return each.kind == kind && each.id == id; });
	if (debt == debts.end())
		debt = debts.insert(debt, {kind, id, organisationId});
	debt->owed += std::min(due - paid, std::numeric_limits<std::int64_t>::max() - debt->owed);
	return true;
}


// Whether the organisation is a polity no player directs, which licenses by itself.
bool AiPolity(
    const entt::registry &registry, const World::Identities &identities,
    const std::string &organisationId)
{
	const entt::entity organisation = identities.Find(Kind::Organisation, organisationId);
	const auto *pOrganisation = organisation == entt::null
	                                ? nullptr
	                                : registry.try_get<const World::Organisation>(organisation);
	return pOrganisation && pOrganisation->kind == Content::OrganisationKind::Polity &&
	       pOrganisation->principalId.empty();
}


// An override's fines charged and its harm done (W22b): a station's sphere's to its venue's account, a
// planet's evenly to the public accounts of the regions on it, by region ID, the remainder to the
// first, each paid in that order while the credits last and the rest owed (World::Debts); each region
// on a planet struck losing the override's health and happiness, held at 0; and each polity the AI runs
// that is owed revoking the company's licence (D-140).
void Inflict(
    SimWorld &world, const Rules &rules, const std::string &companyId,
    const Content::OverrideDefinition &harm, const Overridden &overridden, std::int64_t credits)
{
	entt::registry &registry = world.Registry();
	std::vector<std::string> polities;
	const auto revoked = [&](const std::string &organisationId)
	{
		if (AiPolity(registry, rules.identities, organisationId) &&
		    std::ranges::find(polities, organisationId) == polities.end())
			polities.push_back(organisationId);
	};
	const auto fined =
	    [&](Kind kind, const std::string &id, const std::string &organisationId, std::int64_t fine)
	{
		if (Levy(registry, rules.identities, companyId, kind, id, organisationId, fine, credits))
			revoked(organisationId);
	};
	std::vector<std::string> harmed;
	for (const auto &[pSphere, each, regionShares] : overridden.spheres)
	{
		if (pSphere->kind == Space::BodyKind::Station)
		{
			const Content::VenueDefinition *pVenue = Content::FindVenue(rules.content, pSphere->name);
			fined(Kind::VenueAccount, pSphere->name, pVenue ? pVenue->operatorId : std::string{}, each);
			continue;
		}
		const auto regions = RegionsOn(registry, pSphere->name);
		for (std::size_t at = 0; at < regions.size(); ++at)
			fined(
			    Kind::PublicAccount, regions[at].first,
			    registry.get<const World::Region>(regions[at].second).governorId, regionShares[at]);
		if (std::ranges::find(harmed, pSphere->name) != harmed.end())
			continue;
		harmed.push_back(pSphere->name);
		for (const auto &[regionId, entity] : regions)
		{
			World::Region &region = registry.get<World::Region>(entity);
			region.health = std::max(0.0, region.health - harm.health);
			region.happiness = std::max(0.0, region.happiness - harm.happiness);
		}
	}
	for (const std::string &polity : polities)
		rules.fleet.Revoke(world, companyId, polity);
}


// The lanes' tolls paid: to the company that owns the gate entered, less the tuning's tollTaxBps
// (D-143), and that tax, or all of the toll of a gate no company owns, to the public accounts of the
// regions on the planet the gate orbits, by region ID, the remainder to the first; the far gate's where
// it has none, then the destination's account.
void PayTolls(
    SimWorld &world, const Rules &rules, const std::vector<Content::Jump> &jumps,
    World::Account &destination)
{
	entt::registry &registry = world.Registry();
	const auto regionsBy = [&](std::size_t system, std::string_view gate)
	{
		const Space::Body *pGate = Space::FindBody(rules.content.systems[system], registry, gate);
		JETTISON_VERIFY(pGate != nullptr);
		const std::string &planet = pGate->parent;
		std::vector<std::string> regions;
		for (const auto [entity, region, identity] :
		     registry.view<const World::Region, const World::Identity>().each())
			if (region.planetId == planet)
				regions.push_back(identity.id);
		std::ranges::sort(regions);
		return regions;
	};
	for (const Content::Jump &jump : jumps)
	{
		std::vector<std::string> regions = regionsBy(jump.system, jump.gate);
		if (regions.empty())
			regions = regionsBy(jump.arrivalSystem, jump.arrivalGate);
		std::int64_t due = jump.toll;
		for (const auto [entity, fare] : registry.view<const World::GateFare>().each())
			if (fare.gateId == jump.gate && !fare.companyId.empty())
			{
				due = jump.toll * rules.content.tuning.gateFares.tollTaxBps / Core::kWholeBps;
				registry
				    .get<World::Account>(rules.identities.Require(Kind::CompanyAccount, fare.companyId))
				    .balance += jump.toll - due;
				world.Events().Emit(
				    World::Activity{
				        .what = "toll-earned",
				        .companyId = fare.companyId,
				        .placeId = jump.gate,
				        .toId = jump.arrivalGate,
				        .credits = jump.toll - due});
			}
		if (regions.empty())
			destination.balance += due;
		for (std::size_t at = 0; at < regions.size(); ++at)
			registry.get<World::Account>(rules.identities.Find(Kind::PublicAccount, regions[at]))
			    .balance += World::ShareOf(due, regions.size(), at);
	}
}


// The running clock's count (D-160): none before its first observation.
std::uint64_t Running(const entt::registry &registry)
{
	const auto clocks = registry.view<const World::RunningClock>();
	return clocks.empty() ? 0 : clocks.get<const World::RunningClock>(clocks.front()).milliseconds;
}


// The expedition whose open pair has that gate in the system (Sim::FrameId), or null (L10).
entt::entity PairAt(
    const entt::registry &registry, const Content::ContentSet &content, std::uint64_t system,
    std::string_view gate)
{
	for (const auto [entity, expedition] : registry.view<const World::Expedition>().each())
	{
		if (expedition.phase != World::ExpeditionPhase::Open)
			continue;
		const Content::VenueDefinition *pVenue = Content::FindVenue(content, expedition.venueId);
		if ((pVenue && Sim::FrameId(pVenue->systemId) == system && expedition.jumpPoint == gate) ||
		    (Sim::FrameId(expedition.targetSystemId) == system && expedition.targetJumpPoint == gate))
			return entity;
	}
	return entt::null;
}


// The ship's protected return through the pair's gate, or null.
const World::PairReturn *ReturnOf(
    const World::Expedition &expedition, std::string_view shipId, std::string_view gate)
{
	const auto right = std::ranges::find(expedition.returns, shipId, &World::PairReturn::shipId);
	return right != expedition.returns.end() && right->gateId == gate ? &*right : nullptr;
}


// Why the open pairs a journey's jumps cross refuse the ship (L10, D-163): one out of service
// (Closed), and one whose owner bans its company where the ship holds no return through that gate
// (NotAuthorised); none for neither.
std::optional<Result> PairRefusal(
    const entt::registry &registry, const Content::ContentSet &content,
    const std::vector<Content::Jump> &jumps, entt::entity ship)
{
	const std::string &companyId = registry.get<const World::Ship>(ship).companyId;
	const std::string &shipId = registry.get<const World::Identity>(ship).id;
	for (const Content::Jump &jump : jumps)
	{
		const entt::entity pair =
		    PairAt(registry, content, Sim::FrameId(content.systems[jump.system].name), jump.gate);
		if (pair == entt::null)
			continue;
		const World::Expedition &expedition = registry.get<const World::Expedition>(pair);
		if (Running(registry) < expedition.outageUntil)
			return Result::Closed;
		if (std::ranges::binary_search(expedition.banned, companyId) &&
		    !ReturnOf(expedition, shipId, jump.gate))
			return Result::NotAuthorised;
	}
	return std::nullopt;
}


// What a plan may take (Space::Takes): a journey's own route's lanes and links alone, where it has one
// (L11); for a ship, every way but a pair that refuses it from either end, as PairRefusal would; else
// every way.
Space::Takes TakesOf(
    const entt::registry &registry, const Content::ContentSet &content, entt::entity ship,
    std::span<const std::string> route)
{
	// Every way while no pair is open: the galaxy's routes are the same every time.
	if (registry.view<const Jettison::Transit::Link>().empty())
		return {};
	if (!route.empty())
		return [route](std::size_t, const Space::Exit &way)
		{
			return std::ranges::find(route, way.jumpPoint) != route.end() ||
			       std::ranges::find(route, way.arrival) != route.end();
		};
	if (ship == entt::null)
		return {};
	return [&registry, &content, ship](std::size_t system, const Space::Exit &way)
	{
		const auto refused = [&](std::size_t from, std::string_view gate)
		{
			Content::Jump jump;
			jump.system = from;
			jump.gate = gate;
			return PairRefusal(registry, content, {std::move(jump)}, ship).has_value();
		};
		return !refused(system, way.jumpPoint) || !refused(way.destination, way.arrival);
	};
}


// What holds a pair's crossing supplies (L10): its company, or a government's pair itself (L88).
entt::entity StoreOf(
    const World::Identities &identities, entt::entity pair, const World::Expedition &expedition)
{
	return expedition.regionId.empty() ? identities.Require(Kind::Company, expedition.companyId) : pair;
}


// The totes of a pair's crossing supplies one crossing takes (L10): the tuning's for each
// crossingLightYears of the pair, rounded up, at least once.
std::uint64_t CrossingTotes(
    const Content::ExpeditionTuning &tuning, const World::Expedition &expedition)
{
	const double lots = std::max(1.0, std::ceil(expedition.lightYears / tuning.crossingLightYears));
	return tuning.crossing.totes * static_cast<std::uint64_t>(lots);
}


// Moves totes of the item at the venue into, or out of, the stock's holdings, kept in KeyOf order with
// none empty: out of what is available, which must hold them, or in, as far as the warehouse has room.
void MoveTotes(
    World::Stock &stock, const std::string &venueId, const std::string &itemId, std::uint64_t totes,
    bool in)
{
	const World::HoldingKey key{venueId, itemId};
	auto at = std::ranges::lower_bound(stock.holdings, key, {}, World::KeyOf);
	if (at == stock.holdings.end() || World::KeyOf(*at) != key)
	{
		if (!in)
			return;
		at = stock.holdings.insert(at, World::Holding{venueId, itemId});
	}
	if (in)
		at->available += std::min(totes, Core::kMaxWarehouseTotes - at->available - at->reserved);
	else
		at->available -= std::min(totes, at->available);
	if (at->available == 0 && at->reserved == 0)
		stock.holdings.erase(at);
}


// What a journey's crossings of open pairs take as it starts (L10, D-163), reckoned before anything is
// written: for each outward crossing, the supplies from its owner's store, and with the last into the
// system the journey ends in, the return it buys, held at the far gate's fare, and its supplies; and
// the ship's return, used by a journey back through its gate, its fare held already, or released by one
// that leaves that system another way.
struct Admission
{
	struct Taken
	{
		entt::entity pair{entt::null};
		std::uint64_t totes{0};
		std::optional<World::PairReturn> bought;
	};
	std::vector<Taken> taken;
	std::int64_t held{0};

	// The pair the ship holds a return through, and the jump that uses it, or none for one released.
	entt::entity returnPair{entt::null};
	std::optional<std::size_t> back;
};


// The journey's Admission, a used return's jump's toll set to its held fare. None where an owner's
// store lacks the supplies.
std::optional<Admission> AdmissionOf(
    const entt::registry &registry, const World::Identities &identities,
    const Content::ContentSet &content, std::vector<Content::Jump> &jumps, entt::entity ship)
{
	const Content::ExpeditionTuning &tuning = content.tuning.expeditions;
	const std::string &shipId = registry.get<const World::Identity>(ship).id;
	const auto pairOf = [&](const Content::Jump &jump)
	{ return PairAt(registry, content, Sim::FrameId(content.systems[jump.system].name), jump.gate); };
	Admission admission;

	// The ship's return closes with the first jump out of the system it is in; a journey within it
	// keeps it.
	for (const auto [entity, expedition] : registry.view<const World::Expedition>().each())
		if (std::ranges::find(expedition.returns, shipId, &World::PairReturn::shipId) !=
		    expedition.returns.end())
			admission.returnPair = entity;
	const auto leaving = std::ranges::find_if(
	    jumps, [&](const Content::Jump &jump) { return jump.arrivalSystem != jump.system; });
	if (admission.returnPair != entt::null && leaving == jumps.end())
		admission.returnPair = entt::null;
	if (admission.returnPair != entt::null && pairOf(*leaving) == admission.returnPair)
		if (const World::PairReturn *pRight = ReturnOf(
		        registry.get<const World::Expedition>(admission.returnPair), shipId, leaving->gate))
		{
			admission.back = static_cast<std::size_t>(leaving - jumps.begin());
			leaving->toll = pRight->fee;
		}

	std::map<entt::entity, std::uint64_t> wanted;
	for (std::size_t at = 0; at < jumps.size(); ++at)
	{
		const Content::Jump &jump = jumps[at];
		const entt::entity pair = pairOf(jump);
		if (pair == entt::null || admission.back == at)
			continue;
		const World::Expedition &expedition = registry.get<const World::Expedition>(pair);
		Admission::Taken taken{pair, CrossingTotes(tuning, expedition), std::nullopt};
		if (std::ranges::all_of(
		        jumps.begin() + static_cast<std::ptrdiff_t>(at) + 1, jumps.end(),
		        [&](const Content::Jump &later) { return later.arrivalSystem == jump.arrivalSystem; }))
		{
			const std::optional<Space::Exit> back =
			    Space::ExitThrough(content.galaxy, registry, jump.arrivalSystem, jump.arrivalGate);
			const entt::entity far = Space::Gates::FindGate(
			    registry, Sim::FrameId(content.systems[jump.arrivalSystem].name), jump.arrivalGate);
			const auto *pFare =
			    far == entt::null ? nullptr : registry.try_get<const World::GateFare>(far);
			JETTISON_VERIFY(back && pFare);
			const std::int64_t fee = back->toll * pFare->scaleBps / Core::kWholeBps;
			taken.bought = World::PairReturn{shipId, jump.arrivalGate, fee, taken.totes};
			admission.held += fee;
			taken.totes *= 2;
		}
		wanted[pair] += taken.totes;
		admission.taken.push_back(std::move(taken));
	}
	for (const auto &[pair, totes] : wanted)
	{
		const World::Expedition &expedition = registry.get<const World::Expedition>(pair);
		const auto *pStock =
		    registry.try_get<const World::Stock>(StoreOf(identities, pair, expedition));
		const World::Holding *pHeld =
		    pStock ? World::Find(pStock->holdings, expedition.venueId, tuning.crossing.itemId)
		           : nullptr;
		if (!pHeld || pHeld->available < totes)
			return std::nullopt;
	}
	return admission;
}


// Takes what the admission reckoned: each crossing's supplies from its owner's store, the returns
// bought, and the ship's return used, or released, its fare to the company's account and its supplies
// to the owner's store.
void Admit(entt::registry &registry, const Rules &rules, const Admission &admission, entt::entity ship)
{
	const Content::ExpeditionTuning &tuning = rules.content.tuning.expeditions;
	const std::string &shipId = registry.get<const World::Identity>(ship).id;
	const auto storeOf = [&](entt::entity pair) -> World::Stock &
	{
		return registry.get_or_emplace<World::Stock>(
		    StoreOf(rules.identities, pair, registry.get<const World::Expedition>(pair)));
	};
	if (admission.returnPair != entt::null && admission.back)
		std::erase_if(
		    registry.get<World::Expedition>(admission.returnPair).returns,
		    [&](const World::PairReturn &right) { return right.shipId == shipId; });
	else if (admission.returnPair != entt::null)
		ReleaseReturn(registry, rules.identities, rules.content, ship);
	for (const Admission::Taken &taken : admission.taken)
	{
		auto &expedition = registry.get<World::Expedition>(taken.pair);
		MoveTotes(storeOf(taken.pair), expedition.venueId, tuning.crossing.itemId, taken.totes, false);
		if (taken.bought)
			expedition.returns.insert(
			    std::ranges::upper_bound(expedition.returns, shipId, {}, &World::PairReturn::shipId),
			    *taken.bought);
	}
}


// The fuel taken from the ship's tanks, its job's share with it.
void Burn(entt::registry &registry, entt::entity ship, const World::Fuel &burned)
{
	if (auto *pFuel = registry.try_get<World::Fuel>(ship))
	{
		pFuel->reactionMass = std::max(0.0, pFuel->reactionMass - burned.reactionMass);
		pFuel->pellets = std::max(0.0, pFuel->pellets - burned.pellets);
	}
	if (auto *pJob = registry.try_get<World::Job>(ship); pJob && pJob->totes > 0)
	{
		pJob->reactionMassKilograms = std::max(0.0, pJob->reactionMassKilograms + burned.reactionMass);
		pJob->pelletKilograms = std::max(0.0, pJob->pelletKilograms + burned.pellets);
	}
}


// Whether the ship is where a cruise to the station would bring it, or nearer.
bool Near(
    const entt::registry &registry, const Space::StarSystem &system, entt::entity ship,
    entt::entity station)
{
	const int body = system.Find(registry.get<Physics::OnRails>(station).body);
	JETTISON_VERIFY(body >= 0);
	return glm::distance(
	           registry.get<Sim::Transform>(ship).position,
	           registry.get<Sim::Transform>(station).position) <
	       Space::CruiseTravel::ArrivalDistance(system.bodies[static_cast<std::size_t>(body)]) +
	           Space::CruiseTravel::kStationReach;
}


// Whether the docks fly the ship in to the berth it holds or waits for, or leave it to its pilot.
void FlownIn(SimWorld &world, entt::entity ship, bool byDocks, const Sim::Controller &sender)
{
	if (const auto *pDocking = world.Registry().try_get<Dock::Docking>(ship);
	    pDocking && pDocking->stage != Dock::Stage::Docked && pDocking->stage != Dock::Stage::Leaving)
		world.Apply(Dock::FlyApproach{sender, ship, byDocks});
}


// The ship back from its pilot's hands (D-155): its lease ended, and a berth it holds flown in to by
// the docks, as a journey's is.
void HandBack(SimWorld &world, entt::entity ship, const Sim::Controller &sender)
{
	world.Registry().remove<World::HelmLease>(ship);
	FlownIn(world, ship, true, sender);
}


void Leave(SimWorld &world, entt::entity ship, const Sim::Controller &sender)
{
	world.Apply(Ai::LeaveHelm{sender, ship});
	HandBack(world, ship, sender);
}


bool AtHelm(const entt::registry &registry, entt::entity ship, const Sim::Controller &pilot)
{
	const auto *pHelm = registry.try_get<Sim::Helm>(ship);
	return pHelm && pHelm->controller == pilot;
}


// Whether a journey to the station is a local approach, with no cruise: the station in the ship's
// system and within its reach. Who flies it in is read as the pad is asked for (Ask).
bool Local(
    const entt::registry &registry, const Space::StarSystem *pSystem, entt::entity ship,
    entt::entity station)
{
	return pSystem && registry.get<Sim::InFrame>(station).frame == Sim::FrameId(pSystem->name) &&
	       Near(registry, *pSystem, ship, station);
}


// The ship's arrears paid from the account to the venue it is docked at, as it leaves (D-097): the
// account and the venue's checked first.
void PayArrears(SimWorld &world, const Rules &rules, entt::entity ship, World::Account &payer)
{
	entt::registry &registry = world.Registry();
	const auto *pArrears = registry.try_get<World::Arrears>(ship);
	if (!pArrears)
		return;
	const World::Ship &record = registry.get<World::Ship>(ship);
	const std::int64_t owed = pArrears->owed;
	payer.balance -= owed;
	registry.get<World::Account>(rules.identities.Require(Kind::VenueAccount, record.dockedAt))
	    .balance += owed;
	registry.remove<World::Arrears>(ship);
	if (owed > 0)
		world.Events().Emit(
		    World::Activity{
		        .what = "arrears",
		        .companyId = record.companyId,
		        .shipId = registry.get<World::Identity>(ship).id,
		        .placeId = record.dockedAt,
		        .credits = -owed});
}


// Credits more owed by the ship to the venue it is docked at, its arrears begun at the step where it
// had none.
void Owe(entt::registry &registry, entt::entity ship, std::int64_t credits, std::uint64_t step)
{
	const auto *pArrears = registry.try_get<const World::Arrears>(ship);
	const World::Arrears arrears = pArrears ? *pArrears : World::Arrears{};
	registry.emplace_or_replace<World::Arrears>(
	    ship, Jettison::Math::SaturatingAdd(arrears.owed, credits), arrears.carry,
	    pArrears ? arrears.since : step);
}


// The ship's damage bill moved into its arrears at the venue it is docked at, which begin now if it
// owed none (D-156), so they are held, accrue and are seized for as any other. A ship not docked keeps
// it.
void SettleDamage(entt::registry &registry, entt::entity ship, std::uint64_t step)
{
	const auto *pDamage = registry.try_get<const World::Damage>(ship);
	if (!pDamage || registry.get<const World::Ship>(ship).dockedAt.empty())
		return;
	Owe(registry, ship, pDamage->bill, step);
	registry.remove<World::Damage>(ship);
}


// Whether a tank exchange keeps the ship docked at the step (L07).
bool Servicing(const entt::registry &registry, entt::entity ship, std::uint64_t step)
{
	const auto *pLifeSupport = registry.try_get<const World::LifeSupport>(ship);
	return pLifeSupport != nullptr && step < pLifeSupport->servicedUntil;
}


// Whether the fuel held is as much as is needed, of each.
bool Covers(const World::Fuel &held, const World::Fuel &needed)
{
	return held.reactionMass >= needed.reactionMass && held.pellets >= needed.pellets;
}


// A journey reckoned as it would start now, nothing written: what it pays, the way there and what its
// crossings take.
struct Reckoning
{
	entt::entity ship{entt::null};
	entt::entity payer{entt::null};
	std::int64_t docking{0};
	bool booked{false};
	std::int64_t fee{0};
	std::int64_t owed{0};
	std::int64_t toll{0};
	std::optional<Overridden> overridden;
	const Space::StarSystem *pSystem{nullptr};
	std::optional<Itinerary> way;
	std::vector<Content::Jump> jumps;
	Admission admission;
	bool local{false};
	std::string target;
	double metres{0.0};

	std::int64_t Fine() const
	{
		return overridden ? overridden->fine : 0;
	}

	// The cruises raiders may meet it on: none for an approach by hand.
	std::size_t Cruises() const
	{
		return local || !way ? 0 : way->hops.size();
	}
};


// Every check of a journey but its burn's and its fuel's, in Travel's order: the reason it is refused,
// or Succeeded and the journey reckoned.
Result Reckon(
    const SimWorld &world, const World::Identities &identities, const Fleet &fleet, const Actor &actor,
    const Travel &travel, Reckoning &reckoned)
{
	const entt::registry &registry = world.Registry();
	const Content::ContentSet &content = fleet.Content();
	const entt::entity ship = identities.Find(Kind::Ship, travel.shipId);
	if (ship == entt::null)
		return Result::UnknownTarget;
	reckoned.ship = ship;
	const World::Ship &record = registry.get<const World::Ship>(ship);
	if (!World::Owns(registry, identities, actor.id, ship))
		return Result::NotAuthorised;
	const entt::entity station = fleet.StationOf(registry, travel.venueId);
	if (station == entt::null)
		return Result::UnknownTarget;
	if (const auto *journey = registry.try_get<const World::Journey>(ship);
	    journey && !journey->Ended())
		return Result::Travelling;
	if (record.dockedAt == travel.venueId)
		return Result::AlreadyThere;
	if (Servicing(registry, ship, world.Clock().Step()))
		return Result::InService;
	if (travel.thrustBps == 0 || travel.thrustBps > kFullThrustBps ||
	    travel.accelerationMilliG < kLeastAccelerationMilliG)
		return Result::InvalidQuantity;
	if (!Content::PadFits(content, travel.venueId, record.hullId))
		return Result::NoPadFits;
	if (!World::Admits(registry, identities, content, travel.venueId, ship))
		return Result::NotAuthorised;

	// The destination's docking fee for the ship's fee class and the ship's arrears where it is, paid
	// as it starts (D-097, D-100); a booking there holds its own, taken as the ship docks (L04).
	const World::ClassFees *pFees = World::Find(
	    registry.get<const World::Fees>(identities.Require(Kind::Market, travel.venueId)),
	    Content::FeeClass(content, record.hullId));
	JETTISON_VERIFY(pFees != nullptr);
	reckoned.docking = pFees->docking;
	reckoned.booked = Booked(registry, ship, travel.venueId) != nullptr;
	reckoned.fee = reckoned.booked ? 0 : pFees->docking;
	const auto *pArrears = registry.try_get<const World::Arrears>(ship);
	reckoned.owed = pArrears ? pArrears->owed : 0;
	if (travel.override)
	{
		reckoned.overridden = OverrideOf(world, identities, content, ship, travel.venueId);
		if (!reckoned.overridden)
			return Result::InvalidQuantity;
	}

	// The way there: one cruise in this system, or one to the first stargate and the lanes past it.
	const Space::StarSystem *pSystem = LiveSystemOf(registry, fleet, ship);
	reckoned.pSystem = pSystem;
	const auto *pFrame = registry.try_get<const Physics::LocalFrame>(ship);
	const glm::dvec3 here = registry.get<const Sim::Transform>(ship).position;
	std::optional<Itinerary> &way = reckoned.way;
	if (pSystem)
	{
		// Round the stargate pairs that refuse it (L11); where only they lead, refused as the first of
		// them refuses it (L10).
		const auto plan = [&](entt::entity refused)
		{
			return Plan(
			    registry, content, Sim::FrameId(pSystem->name), here,
			    pFrame ? std::string_view{pFrame->body} : std::string_view{}, travel.venueId,
			    travel.override, refused);
		};
		way = plan(ship);
		if (!way)
		{
			const std::optional<Itinerary> barred = plan(entt::null);
			const std::optional<Result> refused =
			    barred ? PairRefusal(registry, content, barred->jumps, ship) : std::nullopt;
			return refused.value_or(Result::NoCourse);
		}
	}
	std::vector<Content::Jump> &jumps = reckoned.jumps;
	if (way)
		jumps = way->jumps;
	if (!jumps.empty() && reckoned.overridden)
		return Result::InvalidQuantity;

	// The stargate pairs it crosses (L10): refused where an owner's store lacks the crossings'
	// supplies; a return bought is held with the tolls, one used paid.
	std::optional<Admission> admission = AdmissionOf(registry, identities, content, jumps, ship);
	if (!admission)
		return Result::InsufficientStock;
	reckoned.admission = std::move(*admission);
	reckoned.local = Local(registry, pSystem, ship, station);
	reckoned.target = jumps.empty() ? travel.venueId : jumps.front().gate;
	reckoned.metres = way ? way->hops.front().metres
	                      : glm::distance(here, registry.get<const Sim::Transform>(station).position);
	reckoned.toll = reckoned.admission.held;
	for (std::size_t at = 0; at < jumps.size(); ++at)
		if (reckoned.admission.back != at)
			reckoned.toll += jumps[at].toll;
	reckoned.payer = identities.Require(Kind::CompanyAccount, record.companyId);
	if (const std::int64_t balance = registry.get<const World::Account>(reckoned.payer).balance;
	    balance < reckoned.fee || balance - reckoned.fee < reckoned.owed ||
	    balance - reckoned.fee - reckoned.owed < reckoned.toll)
		return Result::InsufficientFunds;
	return Result::Succeeded;
}


// The mode a ship's burn is flown on: its hull's drive as authored, or its own drive's; null for one
// that burns nothing, on the power law or with no drive.
const Jettison::Transit::MotionProfile *ModeOf(
    const entt::registry &registry, const Content::ContentSet &content, entt::entity ship)
{
	const auto *pDrive = registry.try_get<const Space::CruiseDrive>(ship);
	if (!pDrive || !pDrive->profile)
		return nullptr;
	const auto authored =
	    content.drives.find(Content::RegistryName(registry.get<const World::Ship>(ship).hullId));
	return authored != content.drives.end() && authored->second.profile ? &*authored->second.profile
	                                                                    : &*pDrive->profile;
}


// A journey's burn (D-107, D-108): the drive it sets out on, the fuel its first cruise takes and all of
// them need aboard, and the seconds its cruises last.
struct Burning
{
	Space::CruiseDrive drive;
	World::Fuel burned{};
	World::Fuel needed{};
	double seconds{0.0};
};


// The burn of a journey reckoned, for a ship of that many tonnes on the mode: Succeeded, or why its
// cruise is refused.
Result BurnOf(
    const SimWorld &world, const Content::ContentSet &content, const Travel &travel,
    const Reckoning &reckoned, const Jettison::Transit::MotionProfile &mode, double tonnes,
    Burning &burning)
{
	const entt::registry &registry = world.Registry();
	const auto &own = registry.get<const Space::CruiseDrive>(reckoned.ship);
	const auto *pFrame = registry.try_get<const Physics::LocalFrame>(reckoned.ship);
	const Content::DriveDefinition *pClass =
	    Content::DriveOf(content, registry.get<const World::Ship>(reckoned.ship).hullId);
	JETTISON_VERIFY(pClass != nullptr);
	if (!reckoned.pSystem)
		return Result::NoCourse;

	// The journey's drive: the burn, and the crossings and spheres of its two ends. Its first cruise is
	// settled as flown from here, and its fuel is what that thrusts.
	Space::CruiseDrive &drive = burning.drive;
	drive = own;
	drive.profile = Profile(mode, travel.thrustBps, travel.accelerationMilliG);
	Exclusion exclusion = ExclusionOf(
	    registry, content, *reckoned.pSystem, *pClass,
	    pFrame ? std::string_view{pFrame->body} : std::string_view{}, reckoned.target);
	if (reckoned.overridden)
	{
		// Lit within its radius: no crossing, only the station's reach flown out of first; and still
		// kept from the populated bodies it is fined nothing for.
		exclusion.departureClearance = 0.0;
		exclusion.arrivalClearance = 0.0;
		std::erase_if(
		    exclusion.keepouts,
		    [&](const Space::Keepout &keepout)
		    {
			    const Space::Body *pBody = Space::FindBody(*reckoned.pSystem, registry, keepout.body);
			    return !pBody || pBody->kind == Space::BodyKind::Station ||
			           std::ranges::any_of(
			               reckoned.overridden->spheres,
			               [&](const Sphere &sphere) { return sphere.pBody->name == keepout.body; });
		    });
	}
	drive.departureClearance = exclusion.departureClearance;
	drive.arrivalClearance = exclusion.arrivalClearance;
	drive.keepouts = std::move(exclusion.keepouts);
	Result refused = Result::Succeeded;
	const std::optional<Space::SettledCruise> settled =
	    Settle(world, *reckoned.pSystem, drive, reckoned.ship, reckoned.target, refused);
	if (!settled)
		return refused;
	burning.seconds = static_cast<double>(settled->steps) * world.FixedStep();
	const double perPellet = Content::KilogramsPerUnit(Content::PelletItem(content, *pClass));
	burning.burned = Burned(*pClass, settled->pushes, tonnes, perPellet);
	burning.needed = burning.burned;
	for (std::size_t hop = 1; reckoned.way && hop < reckoned.way->hops.size(); ++hop)
	{
		const Hop &later = reckoned.way->hops[hop];
		Space::CruiseDrive clearing = drive;
		const Exclusion ends =
		    ExclusionOf(registry, content, *later.pSystem, *pClass, later.from, later.to);
		clearing.departureClearance = ends.departureClearance;
		clearing.arrivalClearance = ends.arrivalClearance;
		const std::optional<Space::CruiseEstimate> estimate =
		    Estimated(registry, later, clearing, world.Clock().Now());
		if (!estimate)
			return Result::NoCourse;
		const World::Fuel more = Burned(*pClass, estimate->pushes, tonnes, perPellet);
		burning.needed.reactionMass += more.reactionMass * kLaterFuelShare;
		burning.needed.pellets += more.pellets * kLaterFuelShare;
		burning.seconds += estimate->seconds;
	}
	return Result::Succeeded;
}


Result Started(SimWorld &world, const Rules &rules, const Actor &actor, const Travel &travel)
{
	entt::registry &registry = world.Registry();
	Reckoning reckoned;
	if (const Result refused = Reckon(world, rules.identities, rules.fleet, actor, travel, reckoned);
	    refused != Result::Succeeded)
		return refused;
	const entt::entity ship = reckoned.ship;
	const entt::entity payer = reckoned.payer;
	const World::Ship &record = registry.get<World::Ship>(ship);
	const std::int64_t fee = reckoned.fee;
	const std::int64_t owed = reckoned.owed;
	const std::int64_t toll = reckoned.toll;
	const std::int64_t fine = reckoned.Fine();
	const std::optional<Overridden> &overridden = reckoned.overridden;
	const std::vector<Content::Jump> &jumps = reckoned.jumps;

	// Its cargo's insurance (L23), where it is set to be bought: weighed again once the refuelling is
	// done, which moves cargo, its premium kept back until then.
	const auto *pInsures = registry.try_get<const World::Insurance>(ship);
	const auto underwrite = [&]
	{
		return pInsures && pInsures->when != World::Insure::Never
		           ? Underwrite(world, rules.identities, rules.fleet, ship, reckoned.Cruises())
		           : Underwriting{};
	};
	const Admission *admission = &reckoned.admission;

	// The burn and the leg's fuel, for a drive with a profile (D-107, D-108) and a leg it cruises,
	// refuelled first at the venue it leaves, keeping back what it pays as it starts.
	const Jettison::Transit::MotionProfile *pMode =
	    reckoned.local ? nullptr : ModeOf(registry, rules.content, ship);
	Burning burning;
	if (pMode)
	{
		if (travel.accelerationMilliG > MostMilliG(*pMode))
			return Result::InvalidQuantity;
		if (!record.dockedAt.empty())
			rules.fleet.Refuel(world, ship, fee + owed + fine + toll + underwrite().premium);
		if (const Result refused = BurnOf(
		        world, rules.content, travel, reckoned, *pMode,
		        TonnesAboard(registry, rules.identities, rules.content, ship), burning);
		    refused != Result::Succeeded)
			return refused;
		const auto *pFuel = registry.try_get<World::Fuel>(ship);
		if (!Covers(pFuel ? *pFuel : World::Fuel{}, burning.needed))
			return Result::InsufficientFuel;
	}

	World::Account &account = registry.get<World::Account>(payer);
	World::Account &destination =
	    registry.get<World::Account>(rules.identities.Require(Kind::VenueAccount, travel.venueId));
	World::Account *pLeft = owed > 0 ? &registry.get<World::Account>(rules.identities.Require(
	                                       Kind::VenueAccount, record.dockedAt))
	                                 : nullptr;
	if (fee > Core::kMaxCredits - destination.balance ||
	    (pLeft && owed > Core::kMaxCredits - pLeft->balance))
		return Result::InvalidQuantity;

	// The fine as far as what is left covers it, the rest owed (D-140).
	const std::int64_t finePaid = std::min(fine, account.balance - fee - owed - toll);
	account.balance -= fee + finePaid + toll;
	const auto charge = [&](std::string_view what, const std::string &place, const std::string &to,
	                        std::int64_t credits)
	{
		if (credits > 0)
			world.Events().Emit(
			    World::Activity{
			        .what = what,
			        .companyId = record.companyId,
			        .shipId = travel.shipId,
			        .placeId = place,
			        .toId = to,
			        .credits = -credits});
	};
	charge("docking", travel.venueId, {}, fee);
	PayArrears(world, rules, ship, account);
	charge("fine", record.dockedAt, travel.venueId, finePaid);
	for (std::size_t at = 0; at < jumps.size(); ++at)
		if (admission->back != at)
			charge("toll", jumps[at].gate, jumps[at].arrivalGate, jumps[at].toll);
	for (const Admission::Taken &taken : admission->taken)
		if (taken.bought)
			charge("return-held", taken.bought->gateId, {}, taken.bought->fee);
	if (pInsures && reckoned.Cruises() > 0)
	{
		Underwriting written = underwrite();
		World::Insurance &insurance = registry.get<World::Insurance>(ship);
		insurance.cover.clear();
		insurance.premium = 0;
		if (written.premium > 0 && account.balance >= written.premium)
		{
			account.balance -= written.premium;
			registry
			    .get<World::Account>(rules.identities.Require(Kind::InsurerAccount, World::kInsurerId))
			    .balance += written.premium;
			insurance.cover = std::move(written.cover);
			insurance.premium = written.premium;
			charge("premium", record.dockedAt, travel.venueId, written.premium);
		}
		else if (written.premium > 0)
			world.Events().Emit(
			    World::Activity{
			        .what = "uninsured",
			        .companyId = record.companyId,
			        .shipId = travel.shipId,
			        .toId = travel.venueId});
		if (insurance.when == World::Insure::Once)
			insurance.when = World::Insure::Never;
	}
	destination.balance += fee;
	PayTolls(world, rules, jumps, destination);
	Admit(registry, rules, *admission, ship);
	if (overridden)
		Inflict(
		    world, rules, record.companyId, *Content::DriveOf(rules.content, record.hullId)->override,
		    *overridden, finePaid);
	if (fine > 0)
		World::Judge(
		    world, rules.identities, record.companyId, World::Conduct::Override, fine, travel.venueId);
	if (pMode)
	{
		registry.get<Space::CruiseDrive>(ship) = std::move(burning.drive);
		Burn(registry, ship, burning.burned);
	}
	// A ship the docks hold, or wait for, is released first; one already free clears from where it is.
	const Leg first = registry.all_of<Dock::Docking>(ship) ? Leg::Departing : Leg::Clearing;
	std::vector<std::string> route;
	route.reserve(jumps.size());
	for (const Content::Jump &jump : jumps)
		route.push_back(jump.gate);
	registry.emplace_or_replace<World::Journey>(
	    ship, travel.venueId, first, Failure::None, world.Clock().Step(), burning.burned,
	    travel.override, fine, reckoned.docking, !reckoned.booked,
	    jumps.empty() ? std::string{} : reckoned.target, std::move(route));
	return Result::Succeeded;
}


void Fail(World::Journey &journey, Failure failure)
{
	journey.leg = Leg::Failed;
	journey.failure = failure;
}


// The body its journey's cruise goes to: its next stargate, or its destination's station.
const std::string &TargetOf(const World::Journey &journey)
{
	return journey.gate.empty() ? journey.venueId : journey.gate;
}


// The fuel its admission burnt settled against the course its cruise is prepared to fly from where the
// ship has cleared to (Space::CruiseTravel::Prepare), what that thrusts on the mass admission weighed,
// in whole units: more burnt from the fuel aboard, as far as it goes, its job's share with it, and less
// returned to the tanks and magazine. A ship told it had the fuel is never left short of it by the
// minutes it took to clear (D-203).
void Resettle(
    SimWorld &world, const Rules &rules, entt::entity ship, World::Journey &journey,
    const Space::SettledCruise &settled)
{
	entt::registry &registry = world.Registry();
	const Space::CruiseDrive &drive = registry.get<const Space::CruiseDrive>(ship);

	// A tug burns its own (D-209).
	if (!drive.profile || journey.Towed())
		return;
	const Content::DriveDefinition *pClass =
	    Content::DriveOf(rules.content, registry.get<World::Ship>(ship).hullId);
	JETTISON_VERIFY(pClass != nullptr);
	const World::Fuel &paid = journey.paid;
	World::Fuel burned = Burned(
	    *pClass, settled.pushes,
	    TonnesAboard(registry, rules.identities, rules.content, ship) +
	        ((paid.reactionMass + paid.pellets) / Core::kKilogramsPerTonne),
	    Content::KilogramsPerUnit(Content::PelletItem(rules.content, *pClass)));
	const auto *pFuel = registry.try_get<const World::Fuel>(ship);
	const World::Fuel held = pFuel ? *pFuel : World::Fuel{};
	burned = {
	    std::min(burned.reactionMass, paid.reactionMass + held.reactionMass),
	    std::min(burned.pellets, paid.pellets + held.pellets)};
	Burn(registry, ship, {burned.reactionMass - paid.reactionMass, burned.pellets - paid.pellets});
	journey.paid = burned;
}


// The journey of a ship come out of a stargate set on to the next, or to its destination: the drive's
// crossings there, and the cruise's fuel burnt as a journey's start burns it. False where no lanes lead
// on, or for fuel aboard short of it.
bool SetOn(SimWorld &world, const Rules &rules, entt::entity ship, World::Journey &journey)
{
	entt::registry &registry = world.Registry();
	const Space::StarSystem *pSystem = LiveSystemOf(registry, rules.fleet, ship);
	const auto *pFrame = registry.try_get<Physics::LocalFrame>(ship);
	if (!pSystem || !pFrame)
		return false;
	const std::optional<Itinerary> way = Plan(
	    registry, rules.content, Sim::FrameId(pSystem->name),
	    registry.get<Sim::Transform>(ship).position, pFrame->body, journey.venueId, false, entt::null,
	    journey.route);
	if (!way)
		return false;
	journey.gate = way->jumps.empty() ? std::string{} : way->jumps.front().gate;
	journey.paid = {};
	auto *pDrive = registry.try_get<Space::CruiseDrive>(ship);
	const Content::DriveDefinition *pClass =
	    Content::DriveOf(rules.content, registry.get<World::Ship>(ship).hullId);
	if (!pDrive || !pDrive->profile || !pClass || journey.Towed())
		return true;
	Exclusion exclusion =
	    ExclusionOf(registry, rules.content, *pSystem, *pClass, pFrame->body, TargetOf(journey));
	pDrive->departureClearance = exclusion.departureClearance;
	pDrive->arrivalClearance = exclusion.arrivalClearance;
	pDrive->keepouts = std::move(exclusion.keepouts);
	Result refused = Result::Succeeded;
	const std::optional<Space::SettledCruise> settled =
	    Settle(world, *pSystem, *pDrive, ship, TargetOf(journey), refused);
	if (!settled)
		return false;
	const World::Fuel burned = Burned(
	    *pClass, settled->pushes, TonnesAboard(registry, rules.identities, rules.content, ship),
	    Content::KilogramsPerUnit(Content::PelletItem(rules.content, *pClass)));
	const auto *pFuel = registry.try_get<World::Fuel>(ship);
	const World::Fuel held = pFuel ? *pFuel : World::Fuel{};
	if (held.reactionMass < burned.reactionMass || held.pellets < burned.pellets)
		return false;
	Burn(registry, ship, burned);
	journey.paid = burned;
	return true;
}


// A ship at its journey's stargate: cleared through it, or given a place in its queue, and once cleared
// flown into the ring, which sends it along the lane; asked again if its clearance lapsed. Out at the
// far end, the journey goes on.
void Pass(SimWorld &world, const Rules &rules, entt::entity ship, const Sim::Controller &sender)
{
	entt::registry &registry = world.Registry();
	World::Journey &journey = registry.get<World::Journey>(ship);
	if (registry.all_of<Space::OnLane>(ship))
		return;
	const entt::entity gate =
	    Space::Gates::FindGate(registry, registry.get<const Sim::InFrame>(ship).frame, journey.gate);

	// Through it: out in another system, or by a moongate at another of this one's gates.
	const auto *pFrame = registry.try_get<const Physics::LocalFrame>(ship);
	if (gate == entt::null ||
	    (pFrame && pFrame->body != journey.gate &&
	     Space::Gates::FindGate(registry, registry.get<const Sim::InFrame>(ship).frame, pFrame->body) !=
	         entt::null))
	{
		if (SetOn(world, rules, ship, journey))
			journey.leg = Leg::Clearing;
		else
			Fail(journey, Failure::GateRefused);
		return;
	}
	// A pair out of service blocks it at the gate, everything it paid and holds kept, until the outage
	// ends (L10). One already on its way in holds in the ring, its clearance lapsed (AttachSpace), and
	// is sent from there once it is cleared again.
	if (const entt::entity pair =
	        PairAt(registry, rules.content, registry.get<const Sim::InFrame>(ship).frame, journey.gate);
	    pair != entt::null &&
	    Running(registry) < registry.get<const World::Expedition>(pair).outageUntil)
		return;
	if (!registry.all_of<Space::Transit>(ship))
		world.Apply(Space::RequestTransit{sender, ship, gate});
	const auto *pTransit = registry.try_get<const Space::Transit>(ship);
	if (!pTransit)
		return Fail(journey, Failure::GateRefused);

	// Not on its way in yet, whatever else it was flown to: one made to move off for a ship arriving
	// beside it (Space::CruiseTravel) keeps that place as its destination.
	if (const auto *pFlight = registry.try_get<const Ai::Destination>(ship);
	    pTransit->held && (!pFlight || pFlight->entity != gate))
	{
		Ai::Destination ring;
		ring.entity = gate;
		world.Apply(Ai::SetDestination{sender, ship, std::move(ring)});
	}
}


// The pad asked for at the destination, its station flying the ship in unless its pilot does. A
// booking there begins its visit in its arrival window, and closes Missed past it (L04).
void Ask(
    SimWorld &world, const Rules &rules, World::Journey &journey, entt::entity ship,
    entt::entity station, const Sim::Controller &sender)
{
	entt::registry &registry = world.Registry();
	const std::uint64_t now = world.Clock().Step();
	if (World::Booking *pBooking = Booked(registry, ship, journey.venueId);
	    pBooking && pBooking->state == World::BookingState::Accepted)
	{
		if (now > pBooking->arriveBy)
			World::Close(world, rules.identities, ship, World::BookingOutcome::Missed);
		else
		{
			pBooking->state = World::BookingState::Visit;
			pBooking->queueBy = now + pBooking->queueSteps;
		}
	}
	world.Apply(Dock::RequestBerth{sender, ship, station, !registry.all_of<Sim::Helm>(ship)});
	const auto *docking = registry.try_get<Dock::Docking>(ship);
	if (docking && docking->platform == station)
		journey.leg = Leg::Arriving;
	else if (!World::Admits(registry, rules.identities, rules.content, journey.venueId, ship))
		Fail(journey, Failure::Denied);
	else
	{
		if (Booked(registry, ship, journey.venueId))
			World::Close(world, rules.identities, ship, World::BookingOutcome::Refused);
		Fail(journey, Failure::PadRefused);
	}
}


// The visit's one docking fee, to the venue, as the ship docks (L04): its booking's from what that
// holds, less what its journey paid as it started; or, for one that started booked and lost its booking
// on the way, the fee posted then, from its company, what that lacks owed there.
void TakeDocking(SimWorld &world, const Rules &rules, entt::entity ship, World::Journey &journey)
{
	entt::registry &registry = world.Registry();
	World::Booking *pBooking = Booked(registry, ship, journey.venueId);
	if (pBooking && pBooking->state != World::BookingState::Visit)
		pBooking = nullptr;
	if (!pBooking && journey.dockingPaid)
		return;
	World::Account &venue =
	    registry.get<World::Account>(rules.identities.Require(Kind::VenueAccount, journey.venueId));
	const std::int64_t room = Core::kMaxCredits - venue.balance;
	if (pBooking)
	{
		const std::int64_t credited = journey.dockingPaid ? journey.docking : 0;
		const std::int64_t paid =
		    std::min(std::max(pBooking->docking - credited, std::int64_t{0}), room);
		venue.balance += paid;
		pBooking->taken += paid;
		pBooking->docked = true;
	}
	else
	{
		const std::string &companyId = registry.get<const World::Ship>(ship).companyId;
		World::Account &account =
		    registry.get<World::Account>(rules.identities.Require(Kind::CompanyAccount, companyId));
		const std::int64_t paid = std::min({journey.docking, account.balance, room});
		account.balance -= paid;
		venue.balance += paid;
		if (paid > 0)
			world.Events().Emit(
			    World::Activity{
			        .what = "docking",
			        .companyId = companyId,
			        .shipId = registry.get<const World::Identity>(ship).id,
			        .placeId = journey.venueId,
			        .credits = -paid});
		if (paid < journey.docking)
			Owe(registry, ship, journey.docking - paid, world.Clock().Step());
	}
	journey.dockingPaid = true;
}


// A ship docked past its station's customs (Travel::Search, D-214): the fine for what a search took
// shared evenly among the regions the station serves, or its venue's where it serves none, paid as far
// as its company can and the rest owed, an AI-run polity owed revoking its licence as for an
// override's; and its company marked for it.
void Inspected(SimWorld &world, const Rules &rules, entt::entity ship)
{
	entt::registry &registry = world.Registry();
	const std::int64_t fine = Search(world, rules.identities, rules.fleet, ship);
	const World::Journey &journey = registry.get<const World::Journey>(ship);
	if (!journey.customs || !journey.customs->searched)
		return;
	const std::string companyId = registry.get<const World::Ship>(ship).companyId;
	const std::string venueId = journey.venueId;
	const Content::VenueDefinition *pVenue = Content::FindVenue(rules.content, venueId);
	JETTISON_VERIFY(pVenue != nullptr);
	World::Account &account =
	    registry.get<World::Account>(rules.identities.Require(Kind::CompanyAccount, companyId));
	const std::int64_t before = account.balance;
	std::int64_t credits = before;
	std::vector<std::string> owed;
	const std::size_t shares = pVenue->regions.size();
	for (std::size_t at = 0; at < shares; ++at)
	{
		const std::string &regionId = pVenue->regions[at].regionId;
		const std::string &governorId =
		    registry.get<const World::Region>(rules.identities.Require(Kind::Region, regionId))
		        .governorId;
		if (Levy(
		        registry, rules.identities, companyId, Kind::PublicAccount, regionId, governorId,
		        World::ShareOf(fine, shares, at), credits))
			owed.push_back(governorId);
	}
	if (shares == 0)
	{
		const std::string &operatorId =
		    registry.get<const World::Broker>(rules.identities.Require(Kind::Broker, venueId))
		        .operatorId;
		if (Levy(
		        registry, rules.identities, companyId, Kind::VenueAccount, venueId, operatorId, fine,
		        credits))
			owed.push_back(operatorId);
	}
	account.balance = credits;
	if (credits != before)
		world.Events().Emit(
		    World::Activity{
		        .what = "fine",
		        .companyId = companyId,
		        .shipId = registry.get<const World::Identity>(ship).id,
		        .placeId = venueId,
		        .credits = credits - before});
	for (const std::string &polity : owed)
		if (AiPolity(registry, rules.identities, polity))
			rules.fleet.Revoke(world, companyId, polity);
	World::Judge(world, rules.identities, companyId, World::Conduct::Smuggling, fine, venueId);
}


// The charges of the hull's fee class, as the content authors them.
const Content::ClassChargesTuning &ClassCharges(
    const Content::ContentSet &content, std::string_view hullId)
{
	const auto fees = std::ranges::find(
	    content.tuning.charges.padClasses, Content::FeeClass(content, hullId),
	    &Content::ClassChargesTuning::padClass);
	JETTISON_VERIFY(fees != content.tuning.charges.padClasses.end());
	return *fees;
}


// Help brought to a ship at the venue, charged as a planet's fine is (D-140): shared evenly among the
// regions on the station's planet, by region ID, or its venue's where none are, paid as far as its
// company can but for the credits kept, and the rest owed; raised as an Activity.
void ChargeAid(
    SimWorld &world, const Rules &rules, entt::entity ship, const Content::VenueDefinition &venue,
    std::int64_t due, std::int64_t kept, std::string_view what)
{
	entt::registry &registry = world.Registry();
	const std::string &companyId = registry.get<const World::Ship>(ship).companyId;
	World::Account &account =
	    registry.get<World::Account>(rules.identities.Require(Kind::CompanyAccount, companyId));
	const std::int64_t before = std::max<std::int64_t>(account.balance - kept, 0);
	std::int64_t credits = before;
	const auto regions = RegionsOn(registry, venue.planetId);
	for (std::size_t at = 0; at < regions.size(); ++at)
		(void)Levy(
		    registry, rules.identities, companyId, Kind::PublicAccount, regions[at].first,
		    registry.get<const World::Region>(regions[at].second).governorId,
		    World::ShareOf(due, regions.size(), at), credits);
	if (regions.empty())
		(void)Levy(
		    registry, rules.identities, companyId, Kind::VenueAccount, venue.venueId, venue.operatorId,
		    due, credits);
	account.balance -= before - credits;
	world.Events().Emit(
	    World::Activity{
	        .what = what,
	        .companyId = companyId,
	        .shipId = registry.get<const World::Identity>(ship).id,
	        .placeId = venue.venueId,
	        .credits = credits - before});
}


// A rescued ship docked (D-209): the fee charged (ChargeAid); and the days of air it buys, its tanks
// and cartridges topped up to them.
void Rescued(SimWorld &world, const Rules &rules, entt::entity ship, const World::Journey &journey)
{
	entt::registry &registry = world.Registry();
	const World::Ship &record = registry.get<const World::Ship>(ship);
	const Content::VenueDefinition *pVenue = Content::FindVenue(rules.content, journey.venueId);
	JETTISON_VERIFY(pVenue != nullptr);
	ChargeAid(world, rules, ship, *pVenue, journey.rescueFee, 0, "rescue");

	auto *pLifeSupport = registry.try_get<World::LifeSupport>(ship);
	const Content::ShipClassSpec *pHull = Content::FindHull(rules.content, record.hullId);
	if (!pLifeSupport || !pHull)
		return;
	const auto *pSystems = registry.try_get<const World::Systems>(ship);
	const std::span<const World::Fitting> fitted =
	    pSystems ? std::span<const World::Fitting>{pSystems->fitted}
	             : std::span<const World::Fitting>{};
	const Content::LifeSupportTuning &tuning = rules.content.tuning.lifeSupport;
	const double occupantDays = rules.content.tuning.rescue.airDays *
	                            World::PeopleAboard(registry, *pHull, ship) *
	                            World::DrawShare(rules.content, fitted);
	const auto topUp = [](std::vector<double> &reserve, const std::vector<double> &most, double to)
	{
		double lacking = to - std::accumulate(reserve.begin(), reserve.end(), 0.0);
		for (std::size_t at = 0; at < std::min(reserve.size(), most.size()) && lacking > 0.0; ++at)
		{
			const double added = std::clamp(lacking, 0.0, std::max(0.0, most[at] - reserve[at]));
			reserve[at] += added;
			lacking -= added;
		}
	};
	topUp(
	    pLifeSupport->tanks, World::OxygenTanks(rules.content, *pHull, fitted),
	    occupantDays * tuning.oxygenKilogramsPerOccupantDay);
	topUp(
	    pLifeSupport->cartridges,
	    std::vector<double>(pLifeSupport->cartridges.size(), tuning.cartridgeOccupantDays),
	    occupantDays);
}


// The ship's berth released: it is docked nowhere, and a booked visit there has been served (L04).
void Released(SimWorld &world, const Rules &rules, entt::entity ship)
{
	entt::registry &registry = world.Registry();
	World::Ship &record = registry.get<World::Ship>(ship);
	if (const World::Booking *pBooking = Booked(registry, ship, record.dockedAt);
	    pBooking && pBooking->docked)
		World::Close(world, rules.identities, ship, World::BookingOutcome::Served);
	record.dockedAt.clear();
}


// One transition of the ship's journey, from the engine's state as the step's movement left it
// (docs/world.md, "Transaction boundaries"): the next engine command, applied now and acted on by the
// engine's systems from the next step, and the leg it leads to.
void Advance(SimWorld &world, const Rules &rules, entt::entity ship)
{
	entt::registry &registry = world.Registry();
	World::Journey &journey = registry.get<World::Journey>(ship);
	World::Ship &record = registry.get<World::Ship>(ship);
	const Sim::Controller sender = ControllerOf(record.companyId);
	const entt::entity station = rules.fleet.StationOf(registry, journey.venueId);
	JETTISON_VERIFY(station != entt::null);

	switch (journey.leg)
	{
		case Leg::Departing:
		{
			// Let go short of its way out, the journey ends where the ship is, for its standing policy,
			// or its player, to fly it on.
			const auto *docking = registry.try_get<Dock::Docking>(ship);
			if (!docking)
			{
				// The docks left Dock::LetGo on it as they gave up the release this journey waited for:
				// the stall is in the simulation's state, not the event queue, which is presentation's.
				if (registry.all_of<Dock::LetGo>(ship))
					Fail(journey, Failure::DepartureStalled);
				else
					journey.leg = Leg::Clearing;
			}
			else if (docking->stage != Dock::Stage::Leaving)
			{
				world.Apply(Dock::ReleaseBerth{sender, ship, true});
				docking = registry.try_get<Dock::Docking>(ship);
				if (docking && docking->stage != Dock::Stage::Leaving)
					Fail(journey, Failure::DepartureRefused);
				else
					Released(world, rules, ship);
			}
			return;
		}
		case Leg::Clearing:
		{
			const Space::StarSystem *system = LiveSystemOf(registry, rules.fleet, ship);
			if (!system)
				return Fail(journey, Failure::CruiseRefused);
			if (journey.gate.empty() && Local(registry, system, ship, station))
				return Ask(world, rules, journey, ship, station, sender);

			// Further, navigation flies it, not its pilot (D-155).
			if (registry.all_of<Sim::Helm>(ship))
				Leave(world, ship, sender);
			if (!journey.gate.empty())
			{
				const entt::entity gate =
				    Space::Gates::FindGate(registry, Sim::FrameId(system->name), journey.gate);
				if (gate != entt::null && Near(registry, *system, ship, gate))
				{
					journey.leg = Leg::Transiting;
					return;
				}
			}

			// Within a station's reach, the first venue's in the scenario's order, the system's bodies
			// placed once where physics left them: flown out, or still flying out, its flight planned
			// again only if it lost its way. Steering keeps a destination it has reached, so it is out
			// once it is past.
			const glm::dvec3 at = registry.get<Sim::Transform>(ship).position;
			const std::vector<glm::dvec3> bodies = Space::EvaluateSystem(
			    *system, rules.fleet.Physics().PlacedAt().value_or(world.Clock().Now()));
			const Content::ScenarioDefinition &scenario = Content::SelectedScenario(rules.content);
			for (const Content::VenueDefinition &venue : scenario.venues)
			{
				// Its station looked up only once it is near, the lookup visiting every platform; a
				// port site no company has built has none to clear (L05).
				const int body = venue.systemId == system->name ? system->Find(venue.venueId) : -1;
				if (body < 0 ||
				    !Space::WithinReach(*system, bodies, static_cast<std::size_t>(body), at))
					continue;
				const entt::entity reached = rules.fleet.StationOf(registry, venue.venueId);
				if (reached == entt::null)
					continue;
				if (registry.all_of<Ai::Destination>(ship))
					return;
				std::optional<Ai::Destination> flight = Space::ClearOf(
				    world, rules.fleet.Physics(), *system, ship, reached, TargetOf(journey));
				if (!flight)
					continue;
				world.Apply(Ai::SetDestination{sender, ship, *std::move(flight)});
				if (!registry.all_of<Ai::Destination>(ship))
					Fail(journey, Failure::CruiseRefused);
				return;
			}

			// The cruise checked and settled once, from where it has cleared to, and its fuel settled
			// against that course before it sets out on it.
			const Space::Cruise cruise{sender, ship, TargetOf(journey)};
			Space::Preparation prepared = rules.fleet.Cruises().Prepare(world, cruise);
			if (!prepared.departure)
			{
				world.Events().Emit(
				    Space::CruiseRefused{ship, cruise.body, std::move(prepared.refusal)});
				return Fail(journey, Failure::CruiseRefused);
			}
			Resettle(world, rules, ship, journey, prepared.departure->settled);
			rules.fleet.Cruises().Launch(world, cruise, *std::move(prepared.departure));
			journey.leg = Leg::Cruising;
			return;
		}
		case Leg::Cruising:
			if (registry.all_of<Space::Cruising>(ship))
				return;
			if (!journey.Towed())
				Raid(world, rules.fleet, ship);
			if (journey.gate.empty())
				Ask(world, rules, journey, ship, station, sender);
			else
				journey.leg = Leg::Transiting;
			return;
		case Leg::Transiting: return Pass(world, rules, ship, sender);
		case Leg::Arriving:
		{
			const auto *docking = registry.try_get<Dock::Docking>(ship);
			const World::Booking *pBooking = Booked(registry, ship, journey.venueId);
			const bool visiting = pBooking && pBooking->state == World::BookingState::Visit;
			if (!docking || docking->platform != station)
			{
				if (visiting)
					World::Close(world, rules.identities, ship, World::BookingOutcome::Refused);
				Fail(journey, Failure::PadLost);
			}
			else if (docking->stage == Dock::Stage::Docked)
			{
				record.dockedAt = journey.venueId;
				journey.leg = Leg::Arrived;
				SettleDamage(registry, ship, world.Clock().Step());
				TakeDocking(world, rules, ship, journey);
				if (journey.rescueFee > 0)
					Rescued(world, rules, ship, journey);
				else
					Inspected(world, rules, ship);
				if (const auto *pInsurance = registry.try_get<const World::Insurance>(ship);
				    pInsurance && pInsurance->when == World::Insure::Always)
					(void)PayClaim(world, rules.identities, ship);
			}
			else if (
			    visiting && docking->stage == Dock::Stage::Queued &&
			    world.Clock().Step() > pBooking->queueBy)
			{
				// Never waiting on past its queue window: it gives its place up (L04).
				world.Apply(Dock::ReleaseBerth{sender, ship, true});
				World::Close(world, rules.identities, ship, World::BookingOutcome::TimedOut);
				Fail(journey, Failure::QueueTimeout);
			}
			return;
		}
		case Leg::Arrived:
		case Leg::Failed: return;
	}
}


// The first step a journey under way has to advance in (Jettison::Sim::Quiet): the step its cruise or
// its lane arrives in, as their systems run before this one; none while its ship waits on the docks;
// the next for any other leg.
std::uint64_t AdvanceNext(const SimWorld &world, const Rules &rules)
{
	const entt::registry &registry = world.Registry();
	const std::uint64_t now = world.Clock().Step();
	std::uint64_t next = std::numeric_limits<std::uint64_t>::max();
	for (const auto [ship, journey] : registry.view<const World::Journey>().each())
	{
		if (journey.Ended())
			continue;
		if (journey.leg == Leg::Cruising)
		{
			const auto *cruising = registry.try_get<Space::Cruising>(ship);
			if (!cruising)
				return now;
			next = std::min(next, Jettison::Transit::StepBefore(cruising->arrivalStep));
			continue;
		}
		if (const auto *pLane = registry.try_get<Space::OnLane>(ship))
		{
			next = std::min(next, Jettison::Transit::StepBefore(pLane->arrivalStep));
			continue;
		}
		const auto *docking = registry.try_get<Dock::Docking>(ship);
		if (journey.leg != Leg::Arriving || !docking ||
		    docking->platform != rules.fleet.StationOf(registry, journey.venueId) ||
		    docking->stage == Dock::Stage::Docked)
			return now;

		// A booked ship waiting queued is given up as its queue window ends (L04).
		if (const auto *pBooking = registry.try_get<const World::Booking>(ship);
		    pBooking && pBooking->state == World::BookingState::Visit &&
		    pBooking->venueId == journey.venueId && docking->stage == Dock::Stage::Queued)
			next = std::min(next, pBooking->queueBy + 1);
	}
	return next;
}


// What the ship's transition came to, for the activity log: it left where it was docked, docked or
// failed, its journey's seconds with the last two.
void Report(SimWorld &world, entt::entity ship, const std::string &dockedAt)
{
	const entt::registry &registry = world.Registry();
	const World::Ship &record = registry.get<const World::Ship>(ship);
	const World::Journey &journey = registry.get<const World::Journey>(ship);
	const bool undocked = !dockedAt.empty() && record.dockedAt.empty();
	if (!undocked && !journey.Ended())
		return;
	const bool docked = journey.leg == Leg::Arrived;
	const std::uint64_t ends = world.Clock().Step() + 1;
	world.Events().Emit(
	    World::Activity{
	        .what = undocked ? "undock" : (docked ? "dock" : "journey-failed"),
	        .companyId = record.companyId,
	        .shipId = registry.get<const World::Identity>(ship).id,
	        .placeId = docked ? journey.venueId : dockedAt,
	        .toId = docked ? std::string{} : journey.venueId,
	        .seconds =
	            undocked ? 0.0 : static_cast<double>(ends - journey.started) * world.FixedStep()});
}


// Every journey under way, one transition each, in entity order.
void AdvanceAll(SimWorld &world, const Rules &rules)
{
	std::vector<entt::entity> ships;
	for (const auto [ship, journey] : world.Registry().view<const World::Journey>().each())
		if (!journey.Ended())
			ships.push_back(ship);
	Sim::SortByEntity(ships);
	for (const entt::entity ship : ships)
	{
		const std::string dockedAt = world.Registry().get<const World::Ship>(ship).dockedAt;
		Advance(world, rules, ship);
		Report(world, ship, dockedAt);
	}
}


// Where a tug takes a ship (D-209): the nearest station with a pad its hull fits that admits its
// company, one of its own system before any past a gate, then by the gates on the way and the metres
// cruised, then the scenario's order; and the gates its route enters by. None where no station will do.
struct Haven
{
	std::string venueId;
	std::vector<std::string> route;
};


std::optional<Haven> NearestStation(const SimWorld &world, const Rules &rules, entt::entity ship)
{
	const entt::registry &registry = world.Registry();
	const Space::StarSystem *pSystem = LiveSystemOf(registry, rules.fleet, ship);
	if (!pSystem)
		return std::nullopt;
	const glm::dvec3 here = registry.get<const Sim::Transform>(ship).position;
	const auto *pFrame = registry.try_get<const Physics::LocalFrame>(ship);
	const auto *pCruising = registry.try_get<const Space::Cruising>(ship);
	const std::string body = pFrame ? pFrame->body : (pCruising ? pCruising->carrier : std::string{});
	std::optional<Haven> nearest;
	std::pair<std::size_t, double> least;
	const auto consider = [&](const Content::VenueDefinition &venue)
	{
		const entt::entity station = rules.fleet.StationOf(registry, venue.venueId);
		if (station == entt::null ||
		    !Content::PadFits(
		        rules.content, venue.venueId, registry.get<const World::Ship>(ship).hullId) ||
		    !World::Admits(registry, rules.identities, rules.content, venue.venueId, ship))
			return;
		Haven haven{venue.venueId, {}};
		double metres = 0.0;
		if (venue.systemId == pSystem->name)
			metres = glm::distance(here, registry.get<const Sim::Transform>(station).position);
		else if (
		    const std::optional<Itinerary> way = Plan(
		        registry, rules.content, Sim::FrameId(pSystem->name), here, body, venue.venueId, false,
		        entt::null))
		{
			for (const Content::Jump &jump : way->jumps)
				haven.route.push_back(jump.gate);
			for (const Hop &hop : way->hops)
				metres += hop.metres;
		}
		else
			return;
		if (const std::pair far{haven.route.size(), metres}; !nearest || far < least)
		{
			least = far;
			nearest = std::move(haven);
		}
	};
	const std::vector<Content::VenueDefinition> &venues =
	    Content::SelectedScenario(rules.content).venues;
	for (const Content::VenueDefinition &venue : venues)
		if (venue.systemId == pSystem->name)
			consider(venue);
	if (!nearest)
		for (const Content::VenueDefinition &venue : venues)
			if (venue.systemId != pSystem->name)
				consider(venue);
	return nearest;
}


// The step a ship is next to be looked at for a rescue in: the next once its own oxygen or scrubbing is
// spent, a lane's end first where it is on one; until then one no later than it can run out in; none
// for a ship docked, whose crew have the station's air, one under tow, or one never out of air.
std::optional<std::uint64_t> OutOfAirBy(const SimWorld &world, const Rules &rules, entt::entity ship)
{
	const entt::registry &registry = world.Registry();
	if (!registry.get<const World::Ship>(ship).dockedAt.empty())
		return std::nullopt;
	if (const auto *pJourney = registry.try_get<const World::Journey>(ship);
	    pJourney && pJourney->Towed())
		return std::nullopt;
	const double days = World::AirOf(registry, rules.content, ship).Days();
	if (!std::isfinite(days))
		return std::nullopt;
	const std::uint64_t now = world.Clock().Step();
	if (days > 0.0)
		return now +
		       Jettison::Math::SaturatingCast<std::uint32_t>(std::max(
		           0.0, std::floor(
		                    days * Jettison::Time::kSecondsPerDay / world.FixedStep() * kSurelyDrawn) -
		                    1.0));
	const auto *pLane = registry.try_get<const Space::OnLane>(ship);
	return pLane ? std::max(now, Jettison::Transit::StepBefore(pLane->arrivalStep)) : now;
}


// A ship out of air taken by a tug (D-209), its journey ended where it is and the tug's begun: its
// cruise broken off, its pilot's helm, its flight and its place at a gate given up, brought to rest,
// and towed on the tug's drive to the nearest station (NearestStation). What it paid for the journey
// stays paid, and a protected return it held out of the system is given back as one that leaves another
// way (Admit). One already holding or waiting for a pad is at its station, which the tug sees it on to.
void Rescue(SimWorld &world, const Rules &rules, entt::entity ship)
{
	entt::registry &registry = world.Registry();
	const World::Ship &record = registry.get<const World::Ship>(ship);
	const Sim::Controller sender = ControllerOf(record.companyId);
	auto *pJourney = registry.try_get<World::Journey>(ship);
	const auto *pDocking = registry.try_get<const Dock::Docking>(ship);

	// Still lifting off its pad: as soon as it is clear.
	if (pDocking && pDocking->stage == Dock::Stage::Leaving)
		return;
	const std::int64_t fee = RescueFee(rules.content, record.hullId);
	const bool again = pJourney && pJourney->leg == Leg::Failed && pJourney->rescueFee > 0;
	World::Journey tow;
	if (pDocking && pJourney && pJourney->leg == Leg::Arriving)
	{
		pJourney->rescueFee = fee;
		if (registry.all_of<Sim::Helm>(ship))
			Leave(world, ship, sender);
	}
	else
	{
		const std::optional<Haven> haven = NearestStation(world, rules, ship);
		if (!haven)
			return;
		if (pDocking)
			world.Apply(Dock::ReleaseBerth{sender, ship, true});
		if (registry.all_of<Space::Cruising>(ship))
			world.Apply(Space::BreakOffCruise{sender, ship});
		if (registry.all_of<Sim::Helm>(ship))
			Leave(world, ship, sender);
		if (registry.all_of<Ai::Destination>(ship))
			world.Apply(Ai::ClearDestination{sender, ship});
		if (registry.all_of<Space::Transit>(ship))
			Jettison::Transit::GiveUp<Space::Gate, Space::Transit>(registry, ship);
		registry.emplace_or_replace<Physics::Velocity>(ship);

		tow.venueId = haven->venueId;
		tow.leg = Leg::Clearing;
		tow.started = world.Clock().Step();
		tow.dockingPaid = true;
		tow.gate = haven->route.empty() ? std::string{} : haven->route.front();
		tow.route = haven->route;
		if (pJourney)
			tow.raided = pJourney->raided;
		tow.rescueFee = fee;

		// Beside where it is going it flies in with no cruise, which has to be in that frame.
		const entt::entity target =
		    tow.gate.empty() ? rules.fleet.StationOf(registry, tow.venueId)
		                     : Space::Gates::FindGate(
		                           registry, registry.get<const Sim::InFrame>(ship).frame, tow.gate);
		if (const Space::StarSystem *pSystem = LiveSystemOf(registry, rules.fleet, ship);
		    pSystem && target != entt::null && Near(registry, *pSystem, ship, target))
			registry.emplace_or_replace<Physics::LocalFrame>(
			    ship, registry.get<const Physics::LocalFrame>(target));

		if (auto *pDrive = registry.try_get<Space::CruiseDrive>(ship); pDrive && pDrive->profile)
		{
			pDrive->profile = Profile(
			    *ModeOf(registry, rules.content, ship), kFullThrustBps,
			    rules.content.tuning.rescue.accelerationMilliG);
			pDrive->departureClearance = 0.0;
			pDrive->arrivalClearance = 0.0;
			pDrive->keepouts.clear();
		}
		if (!tow.route.empty())
			ReleaseReturn(registry, rules.identities, rules.content, ship);
		pJourney = &registry.emplace_or_replace<World::Journey>(ship, std::move(tow));
	}

	// Told once, whatever stops the tow on the way: the next step begins another.
	if (again)
		return;
	world.Events().Emit(
	    World::Activity{
	        .what = "tow",
	        .companyId = record.companyId,
	        .shipId = registry.get<const World::Identity>(ship).id,
	        .toId = pJourney->venueId});
}


// Each ship out of air rescued, in entity order.
void RescueAll(SimWorld &world, const Rules &rules)
{
	const std::uint64_t now = world.Clock().Step();
	for (const entt::entity ship : Sim::InEntityOrder<World::LifeSupport>(world.Registry()))
		if (OutOfAirBy(world, rules, ship) == now &&
		    World::AirOf(world.Registry(), rules.content, ship).Days() <= 0.0)
			Rescue(world, rules, ship);
}


// The first step a ship may be out of air in (Jettison::Sim::Quiet), never for one no station will
// take.
std::uint64_t RescueNext(const SimWorld &world, const Rules &rules)
{
	const std::uint64_t now = world.Clock().Step();
	std::uint64_t next = std::numeric_limits<std::uint64_t>::max();
	for (const auto [ship, lifeSupport] : world.Registry().view<const World::LifeSupport>().each())
		if (const std::optional<std::uint64_t> by = OutOfAirBy(world, rules, ship);
		    by && *by < next && (*by > now || NearestStation(world, rules, ship)))
			next = *by;
	return next;
}


// Each contact the step's physics began between a ship's hull and anything else, a sensor's not, bills
// the hull its owner's repair (D-156): both of two ships, each its own. The bill is the hull's, held
// until the ship is docked.
void BillContacts(SimWorld &world, const Rules &rules)
{
	entt::registry &registry = world.Registry();
	for (const Physics::ContactEvent &contact : rules.fleet.Physics().Contacts())
	{
		if (contact.phase != Physics::ContactPhase::Began || contact.sensor)
			continue;
		for (const entt::entity entity : {contact.first, contact.second})
		{
			const auto *pShip = registry.try_get<const World::Ship>(entity);
			if (!pShip)
				continue;
			const Content::ShipClassSpec *pHull = Content::FindHull(rules.content, pShip->hullId);
			JETTISON_VERIFY(pHull != nullptr);
			const std::int64_t bill =
			    RepairBill(rules.content.tuning.damage, pHull->mass.value_or(0.0), contact.speed);
			if (bill == 0)
				continue;
			World::Damage &damage = registry.get_or_emplace<World::Damage>(entity);
			damage.bill = Jettison::Math::SaturatingAdd(damage.bill, bill);

			World::HardContact &told = registry.get_or_emplace<World::HardContact>(entity);
			const std::uint64_t step = world.Clock().Step();
			if (step - told.step > rules.oneContactSteps)
				told = {};
			told = {
			    step, std::max(told.speed, double{contact.speed}),
			    Jettison::Math::SaturatingAdd(told.bill, bill)};
			SettleDamage(registry, entity, world.Clock().Step());
		}
	}
}


// Whether the sender directs the region's governor, and the region: an ungoverned or AI-run one is
// no one's to direct.
Result DirectedRegion(
    const entt::registry &registry, const Rules &rules, const Actor &actor, const std::string &regionId,
    entt::entity &region)
{
	region = rules.identities.Find(Kind::Region, regionId);
	if (region == entt::null)
		return Result::UnknownTarget;
	const std::optional<std::string_view> director =
	    World::DirectorOf(registry, rules.identities, registry.get<const World::Region>(region));
	return !director || director->empty() || *director != actor.id ? Result::NotAuthorised
	                                                               : Result::Succeeded;
}


// SetFines, from the principal directing the region's governor, checked before it writes.
Result FinesSet(SimWorld &world, const Rules &rules, const Actor &actor, const SetFines &set)
{
	entt::registry &registry = world.Registry();
	entt::entity region = entt::null;
	if (const Result directs = DirectedRegion(registry, rules, actor, set.regionId, region);
	    directs != Result::Succeeded)
		return directs;
	if (set.overrideBps < 0)
		return Result::InvalidQuantity;
	if (set.overrideBps > rules.content.tuning.fines.overrideMaxBps)
		return Result::RateTooHigh;
	registry.get_or_emplace<World::Fines>(region).overrideBps = set.overrideBps;
	return Result::Succeeded;
}


// Forgive, from the principal directing the region's governor: the company's debt to the region taken
// off it whole, and kept among the region's last kMostPardons.
Result Forgiven(SimWorld &world, const Rules &rules, const Actor &actor, const Forgive &forgive)
{
	entt::registry &registry = world.Registry();
	entt::entity region = entt::null;
	if (const Result directs = DirectedRegion(registry, rules, actor, forgive.regionId, region);
	    directs != Result::Succeeded)
		return directs;
	const entt::entity company = rules.identities.Find(Kind::Company, forgive.companyId);
	auto *pDebts = company == entt::null ? nullptr : registry.try_get<World::Debts>(company);
	if (!pDebts)
		return Result::UnknownTarget;
	const auto debt = std::ranges::find_if(
	    pDebts->debts, [&](const World::Debt &each)
	    { return each.kind == Kind::PublicAccount && each.id == forgive.regionId; });
	if (debt == pDebts->debts.end())
		return Result::UnknownTarget;
	const std::int64_t credits = debt->owed;
	pDebts->debts.erase(debt);
	if (pDebts->debts.empty())
		registry.remove<World::Debts>(company);
	std::vector<World::Pardon> &pardons = registry.get_or_emplace<World::Fines>(region).pardons;
	pardons.push_back({forgive.companyId, credits, world.Clock().Step()});
	if (pardons.size() > World::kMostPardons)
		pardons.erase(pardons.begin());
	world.Events().Emit(
	    World::Activity{
	        .what = "fine-forgiven",
	        .companyId = forgive.companyId,
	        .placeId = forgive.regionId,
	        .credits = credits});
	return Result::Succeeded;
}


// SetTerms, from the principal directing a private venue's operator, checked before it writes (L04).
Result TermsSet(SimWorld &world, const Rules &rules, const Actor &actor, const SetTerms &set)
{
	entt::registry &registry = world.Registry();
	const Content::VenueDefinition *pVenue = Content::FindVenue(rules.content, set.venueId);
	const entt::entity broker = rules.identities.Find(Kind::Broker, set.venueId);
	const entt::entity market = rules.identities.Find(Kind::Market, set.venueId);
	if (!pVenue || broker == entt::null || market == entt::null)
		return Result::UnknownTarget;
	const entt::entity runBy =
	    rules.identities.Find(Kind::Organisation, registry.get<const World::Broker>(broker).operatorId);
	if (runBy == entt::null)
		return Result::NotAuthorised;
	const std::string &director = registry.get<const World::Organisation>(runBy).principalId;
	if (director.empty() || director != actor.id)
		return Result::NotAuthorised;
	if (pVenue->isPublic)
		return Result::NotBookable;
	const Content::BookingsTuning &tuning = rules.content.tuning.bookings;
	if (set.priorityBps < 0)
		return Result::InvalidQuantity;
	if (set.priorityBps > tuning.maxPriorityBps)
		return Result::RateTooHigh;
	std::vector<std::string> denied = set.denied;
	std::ranges::sort(denied);
	denied.erase(std::ranges::unique(denied).begin(), denied.end());
	for (const std::string &companyId : denied)
		if (rules.identities.Find(Kind::Company, companyId) == entt::null)
			return Result::UnknownTarget;

	// A region's public port keeps basic access whoever runs it (L85, D-048): a premium, but no denial.
	if (!denied.empty() && registry.all_of<World::Operation>(market))
		return Result::NotAuthorised;
	const World::Terms was =
	    World::TermsOf(registry, rules.identities, set.venueId, tuning.priorityBps);
	registry.emplace_or_replace<World::Terms>(
	    market, was.revision + 1, set.priorityBps, std::move(denied));
	return Result::Succeeded;
}


// Book, from the ship's company, checked before it writes (L04).
Result BookingMade(SimWorld &world, const Rules &rules, const Actor &actor, const Book &book)
{
	entt::registry &registry = world.Registry();
	const entt::entity ship = rules.identities.Find(Kind::Ship, book.shipId);
	if (ship == entt::null)
		return Result::UnknownTarget;
	if (!World::Owns(registry, rules.identities, actor.id, ship))
		return Result::NotAuthorised;
	const Content::VenueDefinition *pVenue = Content::FindVenue(rules.content, book.venueId);
	const entt::entity market = rules.identities.Find(Kind::Market, book.venueId);
	if (!pVenue || market == entt::null)
		return Result::UnknownTarget;
	if (pVenue->isPublic)
		return Result::NotBookable;
	if (const auto *pBooking = registry.try_get<const World::Booking>(ship);
	    pBooking && pBooking->Open())
		return Result::AlreadyBooked;

	// A quote of older terms is shown the new ones before anything else is judged by them.
	const Content::BookingsTuning &tuning = rules.content.tuning.bookings;
	const World::Terms terms =
	    World::TermsOf(registry, rules.identities, book.venueId, tuning.priorityBps);
	if (book.revision != terms.revision)
		return Result::StaleRevision;
	if (!World::Admits(registry, rules.identities, rules.content, book.venueId, ship))
		return Result::NotAuthorised;
	const World::Ship &record = registry.get<const World::Ship>(ship);
	if (record.dockedAt == book.venueId)
		return Result::AlreadyThere;
	if (!Content::PadFits(rules.content, book.venueId, record.hullId))
		return Result::NoPadFits;

	// Docking, with the venue's life support in the berth fee where it offers any.
	const Content::ShipClassSpec *pHull = Content::FindHull(rules.content, record.hullId);
	JETTISON_VERIFY(pHull != nullptr);
	const bool lifeSupport = pVenue->lifeSupportCapacity > 0;
	const std::optional<World::BookingPrice> price = World::PriceOf(
	    registry.get<const World::Fees>(market), terms.priorityBps,
	    Content::FeeClass(rules.content, record.hullId), pHull->occupants.value_or(0), lifeSupport,
	    tuning.serviceHours, book.priority);
	if (!price)
		return Result::InvalidQuantity;
	if (price->cap > book.most)
		return Result::StaleRevision;
	World::Account &account =
	    registry.get<World::Account>(rules.identities.Require(Kind::CompanyAccount, record.companyId));
	if (account.balance < price->cap)
		return Result::InsufficientFunds;

	account.balance -= price->cap;
	const std::uint64_t now = world.Clock().Step();
	World::Booking booking;
	booking.venueId = book.venueId;
	booking.companyId = record.companyId;
	booking.priority = book.priority;
	booking.lifeSupport = lifeSupport;
	booking.revision = terms.revision;
	booking.accepted = now;
	booking.arriveBy = now + rules.arrivalSteps;
	booking.queueSteps = rules.queueSteps;
	booking.hours = tuning.serviceHours;
	booking.docking = price->docking;
	booking.perHour = price->perHour;
	booking.cap = price->cap;
	registry.emplace_or_replace<World::Booking>(ship, std::move(booking));
	world.Events().Emit(
	    World::Activity{
	        .what = "booking",
	        .companyId = record.companyId,
	        .shipId = book.shipId,
	        .placeId = book.venueId,
	        .credits = -price->cap});
	return Result::Succeeded;
}


// CancelBooking, from the ship's company, checked before it writes (L04).
Result Cancelled(SimWorld &world, const Rules &rules, const Actor &actor, const CancelBooking &cancel)
{
	entt::registry &registry = world.Registry();
	const entt::entity ship = rules.identities.Find(Kind::Ship, cancel.shipId);
	if (ship == entt::null)
		return Result::UnknownTarget;
	if (!World::Owns(registry, rules.identities, actor.id, ship))
		return Result::NotAuthorised;
	const auto *pBooking = registry.try_get<const World::Booking>(ship);
	if (!pBooking || !pBooking->Open())
		return Result::UnknownTarget;
	World::Close(world, rules.identities, ship, World::BookingOutcome::Cancelled);
	return Result::Succeeded;
}


// LeaveGate, from the ship's company, checked before it writes (L38).
Result GateGivenUp(SimWorld &world, const Rules &rules, const Actor &actor, const LeaveGate &leave)
{
	entt::registry &registry = world.Registry();
	const entt::entity ship = rules.identities.Find(Kind::Ship, leave.shipId);
	if (ship == entt::null)
		return Result::UnknownTarget;
	if (!World::Owns(registry, rules.identities, actor.id, ship))
		return Result::NotAuthorised;
	if (!registry.all_of<Space::Transit>(ship))
		return Result::UnknownTarget;
	world.Apply(
	    Space::ReleaseTransit{ControllerOf(registry.get<const World::Ship>(ship).companyId), ship});

	// Or the journey would ask again next step.
	if (auto *pJourney = registry.try_get<World::Journey>(ship);
	    pJourney && pJourney->leg == Leg::Transiting)
		Fail(*pJourney, Failure::GateLeft);
	return Result::Succeeded;
}


// SetFareScale, from the principal directing the gate's operator, checked before it writes.
Result FareScaleSet(SimWorld &world, const Rules &rules, const Actor &actor, const SetFareScale &set)
{
	entt::registry &registry = world.Registry();
	for (auto [entity, fare] : registry.view<World::GateFare>().each())
	{
		if (fare.gateId != set.gateId)
			continue;
		// A stargate pair's gates no organisation operates are its owner's (L10).
		const entt::entity runBy = fare.operatorId.empty()
		                               ? rules.identities.Find(Kind::Company, fare.companyId)
		                               : rules.identities.Find(Kind::Organisation, fare.operatorId);
		if (runBy == entt::null)
			return Result::NotAuthorised;
		const std::string &director = fare.operatorId.empty()
		                                  ? registry.get<const World::Company>(runBy).principalId
		                                  : registry.get<const World::Organisation>(runBy).principalId;
		if (director.empty() || director != actor.id)
			return Result::NotAuthorised;
		const Content::GateFareTuning &bounds = rules.content.tuning.gateFares;
		if (set.scaleBps < bounds.minBps)
			return Result::InvalidQuantity;
		if (set.scaleBps > (fare.moongate ? bounds.moongateMaxBps : bounds.stargateMaxBps))
			return Result::RateTooHigh;
		fare.scaleBps = set.scaleBps;
		return Result::Succeeded;
	}
	return Result::UnknownTarget;
}

// Helm, from the ship's company, checked before it writes.
Result Helmed(SimWorld &world, const Rules &rules, const Actor &actor, const Helm &helm)
{
	entt::registry &registry = world.Registry();
	const entt::entity ship = rules.identities.Find(Kind::Ship, helm.shipId);
	if (ship == entt::null)
		return Result::UnknownTarget;
	if (!World::Owns(registry, rules.identities, actor.id, ship))
		return Result::NotAuthorised;
	const Sim::Controller pilot = ControllerOf(registry.get<World::Ship>(ship).companyId);
	if (!helm.take)
	{
		if (!AtHelm(registry, ship, pilot))
			return Result::NotAuthorised;
		Leave(world, ship, pilot);
		return Result::Succeeded;
	}
	if (const auto *pJourney = registry.try_get<World::Journey>(ship);
	    pJourney && !pJourney->Ended() && (pJourney->leg != Leg::Arriving || pJourney->Towed()))
		return Result::Travelling;
	world.Apply(Ai::TakeHelm{pilot, ship});
	if (!AtHelm(registry, ship, pilot))
		return Result::NotAuthorised;
	FlownIn(world, ship, false, pilot);
	registry.emplace_or_replace<World::HelmLease>(ship, world.Clock().Step() + rules.leaseSteps);
	return Result::Succeeded;
}


// Fly, from the company at the ship's helm, checked before it writes.
Result Flown(SimWorld &world, const Rules &rules, const Actor &actor, const Fly &fly)
{
	entt::registry &registry = world.Registry();
	const entt::entity ship = rules.identities.Find(Kind::Ship, fly.shipId);
	if (ship == entt::null)
		return Result::UnknownTarget;
	if (!World::Owns(registry, rules.identities, actor.id, ship))
		return Result::NotAuthorised;
	const Sim::Controller pilot = ControllerOf(registry.get<World::Ship>(ship).companyId);
	if (!AtHelm(registry, ship, pilot))
		return Result::NotAuthorised;
	entt::entity reference = entt::null;
	if (!fly.referenceVenueId.empty())
	{
		reference = rules.fleet.StationOf(registry, fly.referenceVenueId);
		if (reference == entt::null ||
		    Sim::FrameOf(registry, reference) != Sim::FrameOf(registry, ship) ||
		    Physics::LocalFrameOf(registry, reference) != Physics::LocalFrameOf(registry, ship))
			return Result::UnknownTarget;
	}
	world.Apply(Physics::SetFlightControls{pilot, ship, ControlsOf(fly, reference)});
	registry.emplace_or_replace<World::HelmLease>(ship, world.Clock().Step() + rules.leaseSteps);
	return Result::Succeeded;
}


// Undock, from the company at the ship's helm, checked before it writes.
// Whether the ship is the actor's in a world with an insurer.
Result Insurable(
    const entt::registry &registry, const Rules &rules, const Actor &actor, entt::entity ship)
{
	if (ship == entt::null ||
	    rules.identities.Find(Kind::InsurerAccount, World::kInsurerId) == entt::null)
		return Result::UnknownTarget;
	return World::Owns(registry, rules.identities, actor.id, ship) ? Result::Succeeded
	                                                               : Result::NotAuthorised;
}


Result InsuranceSet(SimWorld &world, const Rules &rules, const Actor &actor, const SetInsurance &set)
{
	entt::registry &registry = world.Registry();
	const entt::entity ship = rules.identities.Find(Kind::Ship, set.shipId);
	if (const Result refused = Insurable(registry, rules, actor, ship); refused != Result::Succeeded)
		return refused;
	registry.get_or_emplace<World::Insurance>(ship).when = set.when;
	return Result::Succeeded;
}


Result InsuranceClaimed(
    SimWorld &world, const Rules &rules, const Actor &actor, const ClaimInsurance &claim)
{
	const entt::registry &registry = world.Registry();
	const entt::entity ship = rules.identities.Find(Kind::Ship, claim.shipId);
	if (const Result refused = Insurable(registry, rules, actor, ship); refused != Result::Succeeded)
		return refused;
	const auto *pInsurance = registry.try_get<const World::Insurance>(ship);
	if (!pInsurance || pInsurance->claim == 0)
		return Result::UnknownTarget;
	return PayClaim(world, rules.identities, ship) > 0 ? Result::Succeeded : Result::InsufficientFunds;
}


Result FuelCalled(SimWorld &world, const Rules &rules, const Actor &actor, const CallFuel &call)
{
	entt::registry &registry = world.Registry();
	const entt::entity ship = rules.identities.Find(Kind::Ship, call.shipId);
	if (ship == entt::null)
		return Result::UnknownTarget;
	if (!World::Owns(registry, rules.identities, actor.id, ship))
		return Result::NotAuthorised;
	const World::Ship &record = registry.get<const World::Ship>(ship);
	if (record.dockedAt.empty())
		return Result::NotDocked;
	auto *pFuel = registry.try_get<World::Fuel>(ship);
	const std::optional<World::Fuel> tanks =
	    rules.identities.FuelTanks(record, registry.try_get<const World::Systems>(ship));
	const std::optional<FuelCall> brought =
	    pFuel && tanks ? FuelCallOf(rules.content, record.hullId, *pFuel, *tanks) : std::nullopt;
	if (!brought)
		return Result::CapacityExceeded;
	const Content::VenueDefinition *pVenue = Content::FindVenue(rules.content, record.dockedAt);
	JETTISON_VERIFY(pVenue != nullptr);
	*pFuel = brought->fuel;
	ChargeAid(
	    world, rules, ship, *pVenue, brought->credits,
	    ClassCharges(rules.content, record.hullId).dockingFee, "fuel-call");
	return Result::Succeeded;
}


Result Undocked(SimWorld &world, const Rules &rules, const Actor &actor, const Undock &undock)
{
	entt::registry &registry = world.Registry();
	const entt::entity ship = rules.identities.Find(Kind::Ship, undock.shipId);
	if (ship == entt::null)
		return Result::UnknownTarget;
	if (!World::Owns(registry, rules.identities, actor.id, ship))
		return Result::NotAuthorised;
	World::Ship &record = registry.get<World::Ship>(ship);
	const Sim::Controller pilot = ControllerOf(record.companyId);
	if (!AtHelm(registry, ship, pilot))
		return Result::NotAuthorised;
	const auto *pDocking = registry.try_get<Dock::Docking>(ship);
	if (record.dockedAt.empty() || !pDocking || pDocking->stage != Dock::Stage::Docked)
		return Result::NotDocked;
	if (Servicing(registry, ship, world.Clock().Step()))
		return Result::InService;
	const auto *pArrears = registry.try_get<World::Arrears>(ship);
	const std::int64_t owed = pArrears ? pArrears->owed : 0;
	World::Account &account =
	    registry.get<World::Account>(rules.identities.Require(Kind::CompanyAccount, record.companyId));
	if (account.balance < owed)
		return Result::InsufficientFunds;
	if (owed >
	    Core::kMaxCredits -
	        registry.get<World::Account>(rules.identities.Require(Kind::VenueAccount, record.dockedAt))
	            .balance)
		return Result::InvalidQuantity;
	world.Apply(Dock::ReleaseBerth{pilot, ship, false});
	JETTISON_VERIFY(registry.get<Dock::Docking>(ship).stage == Dock::Stage::Leaving);
	PayArrears(world, rules, ship, account);
	world.Events().Emit(
	    World::Activity{
	        .what = "undock",
	        .companyId = record.companyId,
	        .shipId = undock.shipId,
	        .placeId = record.dockedAt});
	Released(world, rules, ship);
	return Result::Succeeded;
}


// Each helm whose lease has run out left, in entity order, the ship holding where it is for its
// standing policy; and a ship whose helm was left another way, by its company taking another,
// handed back.
void Expire(SimWorld &world)
{
	entt::registry &registry = world.Registry();
	const std::uint64_t now = world.Clock().Step();
	std::vector<entt::entity> ships;
	for (const auto [ship, lease] : registry.view<const World::HelmLease>().each())
		if (now >= lease.endsAt || !registry.all_of<Sim::Helm>(ship))
			ships.push_back(ship);
	Sim::SortByEntity(ships);
	for (const entt::entity ship : ships)
		if (registry.all_of<Sim::Helm>(ship))
			Leave(world, ship, {});
		else
			HandBack(world, ship, {});
}


// Gear, from the company at the ship's helm, checked before it writes.
Result Geared(SimWorld &world, const Rules &rules, const Actor &actor, const Gear &gear)
{
	const entt::registry &registry = world.Registry();
	const entt::entity ship = rules.identities.Find(Kind::Ship, gear.shipId);
	if (ship == entt::null)
		return Result::UnknownTarget;
	if (!World::Owns(registry, rules.identities, actor.id, ship) ||
	    !AtHelm(registry, ship, ControllerOf(registry.get<World::Ship>(ship).companyId)))
		return Result::NotAuthorised;
	if (!registry.all_of<Physics::Parts>(ship))
		return Result::UnknownTarget;
	if (const auto *pDocking = registry.try_get<Dock::Docking>(ship);
	    pDocking && pDocking->stage == Dock::Stage::Docked)
		return Result::NotAuthorised;
	(void)Physics::VehicleParts::Drive(world, ship, Content::kGearPart, gear.out ? 1.0 : 0.0);
	return Result::Succeeded;
}


// Where the docks have the ship's gear, or nothing for a ship whose pilot has it or that is there
// already.
std::optional<double> GearDue(
    const entt::registry &registry, entt::entity ship, const Physics::Parts &parts)
{
	const auto *pDocking = registry.try_get<Dock::Docking>(ship);
	const bool docked = pDocking && pDocking->stage == Dock::Stage::Docked;
	if (registry.all_of<Sim::Helm>(ship) && !docked)
		return std::nullopt;
	const bool out = docked || (pDocking && (pDocking->stage == Dock::Stage::Descending ||
	                                         pDocking->stage == Dock::Stage::Leaving));
	const double target = out ? 1.0 : 0.0;
	const Physics::Part *pGear = Physics::FindPart(parts, Content::kGearPart);
	return pGear != nullptr && pGear->target != target ? std::optional{target} : std::nullopt;
}


void WorkGear(SimWorld &world)
{
	const entt::registry &registry = world.Registry();
	for (const entt::entity ship : Sim::InEntityOrder<Physics::Parts>(registry))
		if (const auto target = GearDue(registry, ship, registry.get<Physics::Parts>(ship)))
			(void)Physics::VehicleParts::Drive(world, ship, Content::kGearPart, *target);
}


// This step while any gear is not where the docks have it, else none (Jettison::Sim::Quiet).
std::uint64_t WorkGearNext(const SimWorld &world)
{
	const entt::registry &registry = world.Registry();
	for (const auto [ship, parts] : registry.view<const Physics::Parts>().each())
		if (GearDue(registry, ship, parts))
			return world.Clock().Step();
	return std::numeric_limits<std::uint64_t>::max();
}


// The docks' rule for a clamp (Jettison::Dock::Control): a ship stands on its gear.
bool ClampsShip(const SimWorld &world, entt::entity ship)
{
	return GearOut(world.Registry(), ship);
}


// The first step a lease runs out in (Jettison::Sim::Quiet).
std::uint64_t ExpireNext(const SimWorld &world)
{
	const entt::registry &registry = world.Registry();
	std::uint64_t next = std::numeric_limits<std::uint64_t>::max();
	for (const auto [ship, lease] : registry.view<const World::HelmLease>().each())
		next = std::min(next, registry.all_of<Sim::Helm>(ship) ? lease.endsAt : world.Clock().Step());
	return next;
}
} // namespace


void ReleaseReturn(
    entt::registry &registry, const World::Identities &identities, const Content::ContentSet &content,
    entt::entity ship)
{
	const std::string &shipId = registry.get<const World::Identity>(ship).id;
	for (const auto [pair, expedition] : registry.view<World::Expedition>().each())
	{
		const auto right = std::ranges::find(expedition.returns, shipId, &World::PairReturn::shipId);
		if (right == expedition.returns.end())
			continue;
		const World::PairReturn released = *right;
		expedition.returns.erase(right);
		registry
		    .get<World::Account>(identities.Require(
		        Kind::CompanyAccount, registry.get<const World::Ship>(ship).companyId))
		    .balance += released.fee;
		MoveTotes(
		    registry.get_or_emplace<World::Stock>(StoreOf(identities, pair, expedition)),
		    expedition.venueId, content.tuning.expeditions.crossing.itemId, released.totes, true);
		return;
	}
}


std::int64_t RepairBill(const Content::DamageTuning &tuning, double kilograms, float closingSpeed)
{
	const auto rounded = [](double value)
	{ return Jettison::Math::SaturatingCast<std::int64_t>(std::round(value)); };
	const std::int64_t excess = rounded(static_cast<double>(closingSpeed) * kMillimetresPerMetre) -
	                            rounded(tuning.safeSpeed * kMillimetresPerMetre);
	if (excess <= 0)
		return 0;
	const std::optional<std::int64_t> rate = Jettison::Math::MulDiv(
	    rounded(kilograms), tuning.creditsPerTonneSpeedSquared, 1, Jettison::Math::Round::Down);
	const std::optional<std::int64_t> square =
	    Jettison::Math::MulDiv(excess, excess, 1, Jettison::Math::Round::Down);
	if (!rate || !square)
		return Core::kMaxCredits;
	return Jettison::Math::MulDiv(
	           *rate, *square, kKilogramsPerTonne * kSquareMillimetresPerSquareMetre,
	           Jettison::Math::Round::HalfUp)
	    .value_or(Core::kMaxCredits);
}


std::int64_t RescueFee(const Content::ContentSet &content, std::string_view hullId)
{
	// At least a credit, as World::Journey tells a tow by its fee.
	return std::max<std::int64_t>(
	    1, Jettison::Math::MulDiv(
	           ClassCharges(content, hullId).dockingFee, content.tuning.rescue.dockingFees, 1,
	           Jettison::Math::Round::Down)
	           .value_or(Core::kMaxCredits));
}


std::optional<FuelCall> FuelCallOf(
    const Content::ContentSet &content, std::string_view hullId, const World::Fuel &fuel,
    const World::Fuel &tanks)
{
	const Content::DriveDefinition *pDrive = Content::DriveOf(content, hullId);
	const double share = content.tuning.rescue.fuelShare;
	if (!pDrive || fuel.pellets >= share * tanks.pellets)
		return std::nullopt;
	FuelCall call{fuel, 0};
	double worth = 0.0;
	const auto fill = [&](const Core::ItemNode &item, double &held, double most)
	{
		const double kilogramsPerUnit = Content::KilogramsPerUnit(item);
		double units = std::max(0.0, share * most - held) / kilogramsPerUnit;
		if (item.unitType != Core::TradeUnit::Kilogram)
			units = std::ceil(units);
		held = std::min(most, held + units * kilogramsPerUnit);
		worth += units * Core::BasePrice(item.basePrice).value().ToDouble();
	};
	fill(Content::PelletItem(content, *pDrive), call.fuel.pellets, tanks.pellets);
	if (const Core::ItemNode *pMass =
	        Content::FindItem(content, content.tuning.fuel.reactionMassItemId))
		fill(*pMass, call.fuel.reactionMass, tanks.reactionMass);
	call.credits = Jettison::Math::SaturatingAdd(
	    RescueFee(content, hullId), Jettison::Math::SaturatingCast<std::int64_t>(std::ceil(worth)));
	return call;
}


void RegisterTypes()
{
	static const bool registered = []
	{
		World::RegisterTypes();
		Command::RegisterTypes();
		Sim::RegisterTypes();
		Dock::RegisterTypes();
		Space::RegisterTypes();
		using namespace Jettison::Reflect;
		RegisterType<Travel>("Manifest.Travel.Travel")
		    .Field<&Travel::shipId>("shipId", Attribute::Saved)
		    .Field<&Travel::venueId>("venueId", Attribute::Saved)
		    .Field<&Travel::thrustBps>("thrustBps", Attribute::Saved)
		    .Field<&Travel::accelerationMilliG>("accelerationMilliG", Attribute::Saved)
		    .Field<&Travel::override>("override", Attribute::Saved);
		RegisterType<SetFareScale>("Manifest.Travel.SetFareScale")
		    .Field<&SetFareScale::gateId>("gateId", Attribute::Saved)
		    .Field<&SetFareScale::scaleBps>("scaleBps", Attribute::Saved);
		RegisterCustomsTypes();
		RegisterPassengerCommandTypes();
		RegisterType<SetFines>("Manifest.Travel.SetFines")
		    .Field<&SetFines::regionId>("regionId", Attribute::Saved)
		    .Field<&SetFines::overrideBps>("overrideBps", Attribute::Saved);
		RegisterType<Forgive>("Manifest.Travel.Forgive")
		    .Field<&Forgive::regionId>("regionId", Attribute::Saved)
		    .Field<&Forgive::companyId>("companyId", Attribute::Saved);
		RegisterType<Helm>("Manifest.Travel.Helm")
		    .Field<&Helm::shipId>("shipId", Attribute::Saved)
		    .Field<&Helm::take>("take", Attribute::Saved);
		RegisterType<Fly>("Manifest.Travel.Fly")
		    .Field<&Fly::shipId>("shipId", Attribute::Saved)
		    .Field<&Fly::linear>("linear", Attribute::Saved)
		    .Field<&Fly::angular>("angular", Attribute::Saved)
		    .Field<&Fly::assist>("assist", Attribute::Saved)
		    .Field<&Fly::referenceVenueId>("referenceVenueId", Attribute::Saved);
		RegisterType<Undock>("Manifest.Travel.Undock")
		    .Field<&Undock::shipId>("shipId", Attribute::Saved);
		RegisterType<Gear>("Manifest.Travel.Gear")
		    .Field<&Gear::shipId>("shipId", Attribute::Saved)
		    .Field<&Gear::out>("out", Attribute::Saved);
		RegisterType<SetInsurance>("Manifest.Travel.SetInsurance")
		    .Field<&SetInsurance::shipId>("shipId", Attribute::Saved)
		    .Field<&SetInsurance::when>("when", Attribute::Saved);
		RegisterType<ClaimInsurance>("Manifest.Travel.ClaimInsurance")
		    .Field<&ClaimInsurance::shipId>("shipId", Attribute::Saved);
		RegisterType<CallFuel>("Manifest.Travel.CallFuel")
		    .Field<&CallFuel::shipId>("shipId", Attribute::Saved);
		RegisterType<SetTerms>("Manifest.Travel.SetTerms")
		    .Field<&SetTerms::venueId>("venueId", Attribute::Saved)
		    .Field<&SetTerms::priorityBps>("priorityBps", Attribute::Saved)
		    .Field<&SetTerms::denied>("denied", Attribute::Saved);
		RegisterType<Book>("Manifest.Travel.Book")
		    .Field<&Book::shipId>("shipId", Attribute::Saved)
		    .Field<&Book::venueId>("venueId", Attribute::Saved)
		    .Field<&Book::priority>("priority", Attribute::Saved)
		    .Field<&Book::revision>("revision", Attribute::Saved)
		    .Field<&Book::most>("most", Attribute::Saved);
		RegisterType<LeaveGate>("Manifest.Travel.LeaveGate")
		    .Field<&LeaveGate::shipId>("shipId", Attribute::Saved);
		RegisterType<CancelBooking>("Manifest.Travel.CancelBooking")
		    .Field<&CancelBooking::shipId>("shipId", Attribute::Saved);
		return true;
	}();
	(void)registered;
}


Physics::Thrust Fired(const entt::registry &registry, entt::entity ship)
{
	const auto *pThrust =
	    registry.valid(ship) ? registry.try_get<const Physics::Thrust>(ship) : nullptr;
	return pThrust && !registry.all_of<Physics::OnRails>(ship) ? *pThrust : Physics::Thrust{};
}


std::array<std::int8_t, 3> InSteps(const glm::vec3 &shares)
{
	std::array<std::int8_t, 3> steps{};
	for (glm::length_t axis = 0; axis < shares.length(); ++axis)
		if (!std::isnan(shares[axis]))
			steps[static_cast<std::size_t>(axis)] = static_cast<std::int8_t>(
			    std::round(std::clamp(shares[axis], -1.0f, 1.0f) * static_cast<float>(kFullSteps)));
	return steps;
}


glm::vec3 OfSteps(const std::array<std::int8_t, 3> &steps)
{
	glm::vec3 shares{0.0f};
	for (glm::length_t axis = 0; axis < shares.length(); ++axis)
		shares[axis] =
		    static_cast<float>(std::max<int>(steps[static_cast<std::size_t>(axis)], -kFullSteps)) /
		    static_cast<float>(kFullSteps);
	return shares;
}


Physics::FlightControls ControlsOf(const Fly &fly, entt::entity reference)
{
	return {OfSteps(fly.linear), OfSteps(fly.angular), fly.assist, reference};
}


std::uint32_t MostMilliG(const Jettison::Transit::MotionProfile &mode)
{
	const double milliG = std::clamp(
	    static_cast<double>(mode.sustainedAcceleration) / kStandardGravity * kMilliGPerG, 0.0,
	    static_cast<double>(std::numeric_limits<std::uint32_t>::max()));
	return static_cast<std::uint32_t>(std::lround(milliG));
}


Jettison::Transit::MotionProfile Profile(
    const Jettison::Transit::MotionProfile &mode, std::uint32_t thrustBps,
    std::uint32_t accelerationMilliG)
{
	const auto acceleration = static_cast<float>(accelerationMilliG * kStandardGravity / kMilliGPerG);
	Jettison::Transit::MotionProfile profile =
	    accelerationMilliG >= MostMilliG(mode)
	        ? mode
	        : Jettison::Transit::MotionProfile{acceleration, 0.0f, acceleration, {}};
	profile.thrustShare =
	    thrustBps < kFullThrustBps
	        ? std::optional{static_cast<float>(thrustBps) / static_cast<float>(kFullThrustBps)}
	        : std::nullopt;
	return profile;
}


World::Fuel Burned(
    const Content::DriveDefinition &drive, std::span<const Space::CruisePush> pushes, double tonnes,
    double pelletKilogramsPerUnit)
{
	double kms = 0.0;
	double pelletKms = 0.0;
	for (const auto &[acceleration, seconds] : pushes)
	{
		const double change = acceleration * seconds / Core::kMetresPerKilometre;
		const double g = acceleration / kStandardGravity;
		double factor = 1.0;
		for (int power = 0; g > 1.0 && power < drive.curveExponent; ++power)
			factor *= g;
		kms += change;
		pelletKms += change * factor;
	}
	const auto grams = [](double kilograms)
	{ return std::ceil(kilograms * Core::kGramsPerKilogram) / Core::kGramsPerKilogram; };
	const double pellets =
	    grams(tonnes * pelletKms * drive.pelletMilligramsPerTonneKms / kMilligramsPerKilogram);
	return {
	    drive.exhaustKms ? grams(tonnes * kms * Core::kKilogramsPerTonne / *drive.exhaustKms) : 0.0,
	    pelletKilogramsPerUnit > 1.0
	        ? std::ceil(pellets / pelletKilogramsPerUnit) * pelletKilogramsPerUnit
	        : pellets};
}


Exclusion ExclusionOf(
    const entt::registry &registry, const Content::ContentSet &content, const Space::StarSystem &system,
    const Content::DriveDefinition &drive, std::string_view from, std::string_view to)
{
	const double reach = Space::CruiseTravel::kStationReach;
	if (!drive.bodyExclusionRadius && !(drive.exclusionRadius > reach))
		return {};
	const Content::ScenarioDefinition &scenario = Content::SelectedScenario(content);
	const auto populated = [&](const Space::Body &body)
	{
		return (body.kind == Space::BodyKind::Planet || body.kind == Space::BodyKind::Moon) &&
		       std::ranges::any_of(
		           scenario.regions, [&](const Content::RegionDefinition &region)
		           { return region.planetId == body.name && region.population > 0.0; });
	};
	const auto farthest = [](const Space::Body &body)
	{ return body.orbit.semiMajorAxis * (1.0 + body.orbit.eccentricity); };

	Exclusion exclusion;
	const auto keep = [&](const std::string &body, double radius)
	{
		if (std::ranges::find(exclusion.keepouts, body, &Space::Keepout::body) ==
		    exclusion.keepouts.end())
			exclusion.keepouts.push_back({body, radius});
	};

	// Each end's body, the ball about it and its spheres, and the clearance out of the ball.
	const auto end = [&](std::string_view name)
	{
		const Space::Body *pStation = Space::FindBody(system, registry, name);
		if (!pStation)
			return 0.0;
		const Space::Body &station = *pStation;

		// By name, as a gate site has no index in the system as content has it.
		const bool orbiting =
		    (station.kind == Space::BodyKind::Station || station.kind == Space::BodyKind::JumpPoint) &&
		    !station.parent.empty();
		const int at = system.Find(orbiting ? station.parent : station.name);
		if (at < 0)
			return 0.0;
		const Space::Body &body = system.bodies[static_cast<std::size_t>(at)];
		double ball = 0.0;
		if (drive.bodyExclusionRadius && populated(body))
		{
			ball = body.radius + *drive.bodyExclusionRadius;
			keep(body.name, ball);
		}
		for (const Space::Body &other : system.bodies)
			if (other.kind == Space::BodyKind::Station && other.parentIndex == at)
			{
				ball = std::max(ball, farthest(other) + drive.exclusionRadius);
				keep(other.name, drive.exclusionRadius);
			}
		if (!drive.bodyExclusionRadius)
			return drive.exclusionRadius - reach;
		return ball + (orbiting ? farthest(station) : 0.0);
	};
	exclusion.departureClearance = end(from);
	exclusion.arrivalClearance = end(to);
	if (drive.bodyExclusionRadius)
		for (const Space::Body &body : system.bodies)
			if (populated(body))
				keep(body.name, body.radius + *drive.bodyExclusionRadius);
	return exclusion;
}


double TonnesAboard(
    const entt::registry &registry, const World::Identities &identities,
    const Content::ContentSet &content, entt::entity ship)
{
	const World::Ship &record = registry.get<World::Ship>(ship);
	const Content::FuelTuning &tuning = content.tuning.fuel;
	const Content::ShipClassSpec *pHull = Content::FindHull(content, record.hullId);
	JETTISON_VERIFY(pHull != nullptr);
	double kilograms = pHull->mass.value_or(0.0) +
	                   (World::PeopleAboard(registry, *pHull, ship) * tuning.occupantKilograms);
	if (const auto *pFuel = registry.try_get<World::Fuel>(ship))
		kilograms += pFuel->reactionMass + pFuel->pellets;
	if (const std::optional<World::Fuel> tanks =
	        identities.FuelTanks(record, registry.try_get<World::Systems>(ship)))
		kilograms += tanks->reactionMass * tuning.tankTonnesPerTonne;
	// The oxygen tanks its Life Support adds; the hull's own are in its mass.
	if (const auto *pSystems = registry.try_get<World::Systems>(ship))
		kilograms += static_cast<double>(
		                 World::OxygenTanks(content, *pHull, pSystems->fitted).size() -
		                 pHull->oxygenTanks.value_or(std::vector<double>{}).size()) *
		             pHull->oxygenTankMass;
	const auto item = [&content](std::string_view itemId) -> const Core::ItemNode &
	{
		const Core::ItemNode *pItem = Content::FindItem(content, itemId);
		JETTISON_VERIFY(pItem != nullptr);
		return *pItem;
	};
	const auto weigh = [&](const std::vector<World::Lot> &lots)
	{
		for (const World::Lot &lot : lots)
		{
			const Core::ItemNode &each = item(lot.itemId);
			kilograms += static_cast<double>(lot.totes) * Content::PackedKilogramsPerCubicMetre(each) *
			             Content::CubicMetresPerTote(each);
		}
	};
	weigh(World::FreightAboard(registry, registry.get<const World::Identity>(ship).id));
	if (const auto *pCargo = registry.try_get<World::Cargo>(ship))
	{
		weigh(pCargo->lots);
		for (const World::Opened &opened : pCargo->opened)
		{
			const Core::ItemNode &each = item(opened.itemId);
			kilograms +=
			    opened.quantity * Content::PackedKilogramsPerCubicMetre(each) / each.unitsPerCubicMetre;
		}
	}
	return kilograms / Core::kKilogramsPerTonne;
}


Sim::Controller ControllerOf(std::string_view companyId)
{
	const std::optional<std::uint64_t> slot = World::IssuedNumber(Kind::Company, companyId);
	if (!slot || *slot == 0 || *slot > std::numeric_limits<std::uint32_t>::max())
		throw std::invalid_argument{
		    std::format("'{}' is not a company's ID, Company<n> with n a slot", companyId)};
	return {Sim::ControllerKind::Player, static_cast<std::uint32_t>(*slot)};
}


entt::entity StationOf(
    const entt::registry &registry, const Content::ContentSet &content, std::string_view venueId)
{
	const Content::VenueDefinition *pVenue = Content::FindVenue(content, venueId);
	if (!pVenue)
		return entt::null;
	const std::uint64_t frame = Sim::FrameId(pVenue->systemId);
	for (const auto [station, held, rails, inSystem] :
	     registry.view<const Dock::Platform, const Physics::OnRails, const Sim::InFrame>().each())
		if (inSystem.frame == frame && rails.body == venueId)
			return station;
	return entt::null;
}


std::optional<Itinerary> Plan(
    const entt::registry &registry, const Content::ContentSet &content, std::uint64_t system,
    const glm::dvec3 &from, std::string_view body, std::string_view venueId, bool direct,
    entt::entity ship, std::span<const std::string> route)
{
	const auto at = std::ranges::find(
	    content.systems, system, [](const Space::StarSystem &each) { return Sim::FrameId(each.name); });
	const Content::VenueDefinition *pVenue = Content::FindVenue(content, venueId);
	const entt::entity station = StationOf(registry, content, venueId);
	if (at == content.systems.end() || !pVenue || station == entt::null)
		return std::nullopt;
	Itinerary way;
	Hop hop{&*at, std::string{body}, std::string{venueId}, 0.0, from};
	glm::dvec3 left = from;
	const bool within = at->name == pVenue->systemId;
	const std::optional<std::vector<Content::Jump>> jumps =
	    within && direct
	        ? std::nullopt
	        : Content::RouteOver(
	              content, registry, static_cast<std::size_t>(at - content.systems.begin()), body,
	              venueId, TakesOf(registry, content, ship, route));
	if (!jumps && !within)
		return std::nullopt;
	if (jumps)
	{
		way.jumps = *jumps;
		for (Content::Jump &jump : way.jumps)
		{
			const Space::StarSystem &arrived = content.systems[jump.arrivalSystem];
			const entt::entity gate =
			    Space::Gates::FindGate(registry, Sim::FrameId(hop.pSystem->name), jump.gate);
			const entt::entity far =
			    Space::Gates::FindGate(registry, Sim::FrameId(arrived.name), jump.arrivalGate);
			const auto *pFare =
			    gate == entt::null ? nullptr : registry.try_get<const World::GateFare>(gate);
			if (!pFare || far == entt::null)
				return std::nullopt;
			hop.to = jump.gate;
			hop.metres = glm::distance(left, registry.get<const Sim::Transform>(gate).position);
			way.hops.push_back(hop);
			hop = {&arrived, jump.arrivalGate, std::string{venueId}};
			left = registry.get<const Sim::Transform>(far).position;
			hop.left = left;
			if (jump.system == jump.arrivalSystem)
			{
				const std::optional<Space::Exit> exit =
				    Space::ExitThrough(content.galaxy, registry, jump.system, jump.gate);
				JETTISON_VERIFY(exit);
				const Space::Passage passage = Space::PassageOf(
				    content.galaxy, *exit, jump.system,
				    glm::distance(registry.get<const Sim::Transform>(gate).position, left));
				jump.transitSeconds = passage.seconds;
				jump.toll = passage.toll;
			}
			jump.toll = jump.toll * pFare->scaleBps / Core::kWholeBps;
		}
	}
	hop.metres = glm::distance(left, registry.get<const Sim::Transform>(station).position);
	way.hops.push_back(std::move(hop));
	return way;
}


std::optional<Space::CruiseEstimate> Estimated(
    const entt::registry &registry, const Hop &hop, const Space::CruiseDrive &drive, double now)
{
	if (!hop.pSystem)
		return std::nullopt;
	const auto known = [&](const std::string &name) -> std::string_view
	{
		const Space::Body *pSite =
		    hop.pSystem->Find(name) < 0 ? Space::FindBody(*hop.pSystem, registry, name) : nullptr;
		return pSite ? pSite->parent : name;
	};
	return Space::EstimateCruise(*hop.pSystem, drive, hop.left, known(hop.from), known(hop.to), now);
}


std::optional<std::int64_t> OverrideFine(
    const SimWorld &world, const World::Identities &identities, const Content::ContentSet &content,
    entt::entity ship, std::string_view venueId)
{
	const std::optional<Overridden> overridden = OverrideOf(world, identities, content, ship, venueId);
	return overridden ? std::optional{overridden->fine} : std::nullopt;
}


std::vector<Trip> Trips(
    const SimWorld &world, const World::Identities &identities, const Fleet &fleet, const Actor &actor,
    const Travel &burn, std::string_view only)
{
	const entt::registry &registry = world.Registry();
	const Content::ContentSet &content = fleet.Content();
	std::vector<Trip> trips;
	const entt::entity ship = identities.Find(Kind::Ship, burn.shipId);
	if (ship == entt::null || !World::Owns(registry, identities, actor.id, ship))
		return trips;
	const World::Ship &record = registry.get<const World::Ship>(ship);
	const Space::StarSystem *pSystem = LiveSystemOf(registry, fleet, ship);

	// The planet it is at: its berth's, or its frame's station's or body's in space.
	const auto *pFrame = registry.try_get<const Physics::LocalFrame>(ship);
	const std::string &body = !record.dockedAt.empty() || !pFrame ? record.dockedAt : pFrame->body;
	const Content::VenueDefinition *pAt = Content::FindVenue(content, body);
	const std::string &planet = pAt ? pAt->planetId : body;
	const Jettison::Transit::MotionProfile *pMode = ModeOf(registry, content, ship);
	const auto *pInsurance = registry.try_get<const World::Insurance>(ship);
	for (const Content::VenueDefinition &venue : Content::SelectedScenario(content).venues)
	{
		if ((!only.empty() && venue.venueId != only) || venue.venueId == record.dockedAt ||
		    fleet.StationOf(registry, venue.venueId) == entt::null)
			continue;
		Trip &trip = trips.emplace_back();
		trip.venueId = venue.venueId;
		trip.systemId = venue.systemId;
		trip.planetId = venue.planetId;
		if (!pSystem || pSystem->name != venue.systemId)
			trip.reach = Reach::Beyond;
		else
			trip.reach =
			    !venue.planetId.empty() && venue.planetId == planet ? Reach::Planet : Reach::System;
		Travel travel = burn;
		travel.venueId = venue.venueId;
		Reckoning reckoned;
		trip.result = Reckon(world, identities, fleet, actor, travel, reckoned);
		trip.jumps = static_cast<std::uint32_t>(reckoned.jumps.size());
		trip.charges = reckoned.fee + reckoned.owed + reckoned.toll + reckoned.Fine();
		trip.customs = RiskAt(world, identities, fleet, ship, venue.venueId);
		for (const Content::Jump &jump : reckoned.jumps)
		{
			trip.gates.push_back(jump.gate);
			trip.seconds += jump.transitSeconds;
		}

		// One short of its charges is still told what it would burn.
		if ((trip.result != Result::Succeeded && trip.result != Result::InsufficientFunds) ||
		    reckoned.local)
			continue;
		const Underwriting written = Underwrite(world, identities, fleet, ship, reckoned.Cruises());
		trip.raidBps = written.raidBps;
		trip.premium = written.premium;
		trip.insured = pInsurance && pInsurance->when != World::Insure::Never && written.premium > 0 &&
		               registry.get<const World::Account>(reckoned.payer).balance - trip.charges >=
		                   written.premium;
		if (!pMode)
		{
			if (const auto *pDrive = registry.try_get<const Space::CruiseDrive>(ship); pDrive)
				trip.seconds += Space::CruiseSeconds(*pDrive, reckoned.metres);
			continue;
		}
		if (travel.accelerationMilliG > MostMilliG(*pMode))
		{
			trip.result = Result::InvalidQuantity;
			continue;
		}
		const auto *pFuel = registry.try_get<const World::Fuel>(ship);
		Refuelling refuelled{pFuel ? *pFuel : World::Fuel{}, 0.0};
		if (!record.dockedAt.empty())
			refuelled =
			    fleet
			        .Refuelled(
			            world, ship,
			            trip.charges +
			                (pInsurance && pInsurance->when != World::Insure::Never ? trip.premium : 0))
			        .value_or(refuelled);
		Burning burning;
		const Result flown = BurnOf(
		    world, content, travel, reckoned, *pMode,
		    TonnesAboard(registry, identities, content, ship) + refuelled.tonnes, burning);
		trip.needed = burning.needed;
		trip.left = {
		    std::max(0.0, refuelled.fuel.reactionMass - burning.needed.reactionMass),
		    std::max(0.0, refuelled.fuel.pellets - burning.needed.pellets)};
		trip.seconds += burning.seconds;
		if (trip.result == Result::Succeeded)
			trip.result = flown != Result::Succeeded               ? flown
			              : Covers(refuelled.fuel, burning.needed) ? Result::Succeeded
			                                                       : Result::InsufficientFuel;
	}
	return trips;
}


Trip FastestTrip(
    const SimWorld &world, const World::Identities &identities, const Fleet &fleet, const Actor &actor,
    entt::entity ship, const std::string &venueId)
{
	const entt::registry &registry = world.Registry();
	Travel burn{registry.get<const World::Identity>(ship).id, venueId};
	if (const Jettison::Transit::MotionProfile *pMode = ModeOf(registry, fleet.Content(), ship))
		burn.accelerationMilliG = MostMilliG(*pMode);
	std::vector<Trip> trips = Trips(world, identities, fleet, actor, burn, venueId);
	if (!trips.empty())
		return std::move(trips.front());
	Trip none;
	none.venueId = venueId;
	none.result = Result::UnknownTarget;
	return none;
}


entt::entity Fleet::FreePad(
    const entt::registry &registry, std::string_view venueId, std::string_view hullId) const
{
	const entt::entity station = StationOf(registry, venueId);
	const Dock::VehicleDefinition *pHull = m_docks.FindVehicle(Content::RegistryName(hullId));
	if (station == entt::null || !pHull)
		return entt::null;
	return m_docks.FreeBerth(registry, registry.get<Dock::Platform>(station), *pHull);
}


void Fleet::Embody(
    SimWorld &world, entt::entity ship, entt::entity station, std::string_view hullId,
    std::string_view companyId) const
{
	entt::registry &registry = world.Registry();
	const std::string hull = Content::RegistryName(hullId);

	// Made to be parked, so with its gear out; the parts give its body the shape of that in its first
	// step. Content holds a scenario's starter hull to having a mass.
	const Content::ShipClassSpec *pSpec = Content::FindHull(m_content, hullId);
	JETTISON_VERIFY(pSpec != nullptr && pSpec->mass);
	registry.emplace<Sim::Transform>(ship, registry.get<Sim::Transform>(station));
	registry.emplace<Sim::InFrame>(ship, registry.get<Sim::InFrame>(station).frame);
	registry.emplace<Physics::LocalFrame>(ship, registry.get<Physics::OnRails>(station).body);
	Physics::Body body{
	    Physics::BodyKind::Dynamic, Dock::Docks::VehicleShape(hull), static_cast<float>(*pSpec->mass)};
	body.continuous = true;
	registry.emplace<Physics::Body>(ship, body);
	if (m_content.gear.contains(hull))
		registry.emplace<Physics::Parts>(
		    ship, Physics::Parts{hull, {{std::string{Content::kGearPart}, 1.0, 1.0}}});
	registry.emplace<Physics::Velocity>(ship);
	registry.emplace<Physics::Handling>(ship);
	registry.emplace<Physics::FlightControls>(ship, Physics::FlightControls{{}, {}, true, station});
	registry.emplace<Dock::Vehicle>(ship, hull);
	registry.emplace<Space::CruiseDrive>(ship, m_content.drives.at(hull));
	registry.emplace<Ai::Steered>(ship);
	registry.emplace<Sim::ControlledBy>(ship, ControllerOf(companyId));
}


void Fleet::Park(
    SimWorld &world, entt::entity ship, entt::entity pad, std::string_view hullId,
    std::string_view companyId) const
{
	Embody(world, ship, world.Registry().get<Dock::Berth>(pad).platform, hullId, companyId);
	m_docks.Park(world, ship, pad);
}


const Physics::Part *GearOf(const entt::registry &registry, entt::entity ship)
{
	const auto *pParts = registry.try_get<Physics::Parts>(ship);
	return pParts != nullptr ? Physics::FindPart(*pParts, Content::kGearPart) : nullptr;
}


bool GearOut(const entt::registry &registry, entt::entity ship)
{
	const Physics::Part *pGear = GearOf(registry, ship);
	return pGear == nullptr || Physics::StateOf(*pGear) == Physics::PartState::Out;
}


Fleet AttachSpace(SimWorld &world, const Content::ContentSet &content)
{
	if (!content.scenarios.contains(content.scenario))
		throw std::invalid_argument{"the content set has no scenario selected"};
	RegisterTypes();
	world.RegisterComponent<Sim::Transform>();
	world.RegisterComponent<Sim::InFrame>();
	world.RegisterComponent<Sim::ControlledBy>();
	Ai::Helm::Attach(world);
	Physics::PhysicsWorld &physics = Physics::PhysicsWorld::Attach(world, kPhysicsSettings);
	Physics::VehicleParts &parts = Physics::VehicleParts::Attach(world, physics);
	Ai::Steering::Attach(world, physics, Jettison::Spatial::FrameIndices::Attach(world));
	Dock::Docks &docks = Dock::Docks::Attach(world, physics);
	docks.SetControl({.admit = {}, .rank = {}, .clamp = &ClampsShip});
	Space::LaneTravel &lanes = Space::LaneTravel::Attach(world, physics);
	Space::CruiseTravel &cruises = Space::CruiseTravel::Attach(world, physics);

	// No toll rule: a journey pays its tolls as it starts. A pair's gates are out of service through
	// its outage (L10).
	Space::Gates &gates = Space::Gates::Attach(world, physics, lanes);
	gates.SetServiceRule(
	    [&content](const entt::registry &registry, entt::entity gate)
	    {
		    const entt::entity pair = PairAt(
		        registry, content, registry.get<const Sim::InFrame>(gate).frame,
		        registry.get<const Space::Gate>(gate).jumpPoint);
		    return pair == entt::null ||
		           Running(registry) >= registry.get<const World::Expedition>(pair).outageUntil;
	    });
	lanes.SetGalaxy(content.galaxy);
	for (const auto &[name, padClass] : content.padClasses)
		docks.DefineBerthClass(name, padClass);
	for (const auto &[name, hull] : content.dockHulls)
		docks.DefineVehicle(name, hull);
	for (const auto &[name, gear] : content.gear)
	{
		physics.DefineShape(gear.shape, Content::HullWithoutGear(content.dockHulls.at(name), gear));
		parts.Define(name, gear);
	}
	for (const auto &[name, layout] : content.layouts)
		docks.DefineLayout(name, Content::WithPoles(layout, content.padClasses));
	Space::StarSystems systems;
	for (const Space::StarSystem &system : content.systems)
	{
		Space::DefineStarSystem(physics, system);
		lanes.DefineStarSystem(system);
		cruises.DefineStarSystem(system);
		gates.DefineStarSystem(system);
		systems.Define(system);
	}

	// The gate sites expeditions add while the world runs (L11).
	Space::AttachGateSites(world, physics, std::move(systems));
	return {docks, physics, gates, cruises, content};
}


Fleet &Register(
    SimWorld &world, Command::Requests &requests, World::Identities &identities,
    const Content::ContentSet &content)
{
	auto rules = std::make_shared<Rules>(
	    identities, content, AttachSpace(world, content),
	    Jettison::Time::StepsFor(kHelmLeaseSeconds, world.FixedStep(), Jettison::Time::StepRounding::Up)
	        .value(),
	    Jettison::Time::StepsFor(
	        kOneContactSeconds, world.FixedStep(), Jettison::Time::StepRounding::Up)
	        .value());
	requests.Register<Travel>(
	    std::string{kTravel}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const Travel &travel)
	    { return Started(target, *rules, actor, travel); });
	requests.Register<SetFareScale>(
	    std::string{kSetFareScale}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const SetFareScale &set)
	    { return FareScaleSet(target, *rules, actor, set); });
	requests.Register<SetFines>(
	    std::string{kSetFines}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const SetFines &set)
	    { return FinesSet(target, *rules, actor, set); });
	RegisterCustoms(requests, identities, content);
	requests.Register<Forgive>(
	    std::string{kForgive}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const Forgive &forgive)
	    { return Forgiven(target, *rules, actor, forgive); });
	requests.Register<Helm>(
	    std::string{kHelm}, kHelmVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const Helm &helm)
	    { return Helmed(target, *rules, actor, helm); });
	requests.Register<Fly>(
	    std::string{kFly}, kHelmVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const Fly &fly)
	    { return Flown(target, *rules, actor, fly); });
	requests.Register<Undock>(
	    std::string{kUndock}, kHelmVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const Undock &undock)
	    { return Undocked(target, *rules, actor, undock); });
	requests.Register<Gear>(
	    std::string{kGear}, kHelmVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const Gear &gear)
	    { return Geared(target, *rules, actor, gear); });
	requests.Register<SetInsurance>(
	    std::string{kSetInsurance}, kInsuranceVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const SetInsurance &set)
	    { return InsuranceSet(target, *rules, actor, set); });
	requests.Register<ClaimInsurance>(
	    std::string{kClaimInsurance}, kInsuranceVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const ClaimInsurance &claim)
	    { return InsuranceClaimed(target, *rules, actor, claim); });
	requests.Register<CallFuel>(
	    std::string{kCallFuel}, kCallFuelVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const CallFuel &call)
	    { return FuelCalled(target, *rules, actor, call); });
	requests.Register<SetTerms>(
	    std::string{kSetTerms}, kBookingVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const SetTerms &set)
	    { return TermsSet(target, *rules, actor, set); });
	requests.Register<Book>(
	    std::string{kBook}, kBookingVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const Book &book)
	    { return BookingMade(target, *rules, actor, book); });
	requests.Register<LeaveGate>(
	    std::string{kLeaveGate}, kLeaveGateVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const LeaveGate &leave)
	    { return GateGivenUp(target, *rules, actor, leave); });
	requests.Register<CancelBooking>(
	    std::string{kCancelBooking}, kBookingVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const CancelBooking &cancel)
	    { return Cancelled(target, *rules, actor, cancel); });

	// Every ordinary arrival passes the game's admission and rank; Docks::Park, the initial state's,
	// asks neither (L04).
	const auto stepsOf = [&world](double hours)
	{
		return Jettison::Time::StepsFor(
		           hours * static_cast<double>(Jettison::Time::kSecondsPerHour), world.FixedStep(),
		           Jettison::Time::StepRounding::Up)
		    .value();
	};
	rules->arrivalSteps = stepsOf(content.tuning.bookings.arrivalHours);
	rules->queueSteps = stepsOf(content.tuning.bookings.queueHours);
	rules->fleet.Docks().SetControl(
	    {.admit = [rules](const SimWorld &target, const Dock::RequestBerth &request)
	     { return Admit(target, *rules, request); },
	     .rank = [](const SimWorld &target, entt::entity platform, entt::entity ship)
	     { return Rank(target, platform, ship); },
	     .clamp = &ClampsShip});
	using Jettison::Ecs::Access;
	world.RegisterSystem(
	    {.name = std::string{kSystem},
	     .phase = Jettison::Ecs::TickPhase::Simulation,
	     // Nothing declared (Ecs::Access): the engine commands it applies reach into the docks, the
	     // lanes and cruise, their caches among them (Space::StarSystems).
	     .access = {},
	     .after =
	         {std::string{Dock::Docks::kSystemName}, std::string{Space::CruiseTravel::kSystemName},
	          std::string{Space::Gates::kSystemName}},
	     .run = [rules, &world](entt::registry &, double) { AdvanceAll(world, *rules); }},
	    {.next = [rules](const SimWorld &target) { return AdvanceNext(target, *rules); }});
	world.RegisterSystem(
	    {.name = std::string{kHelmSystem},
	     .phase = Jettison::Ecs::TickPhase::Simulation,
	     // Nothing declared: LeaveHelm hands the ship to the docks' approach, as the travel system's
	     // commands do.
	     .access = {},
	     .after = {std::string{kSystem}},
	     .run = [&world](entt::registry &, double) { Expire(world); }},
	    {.next = [](const SimWorld &target) { return ExpireNext(target); }});

	world.RegisterSystem(
	    {.name = std::string{kRescueSystem},
	     .phase = Jettison::Ecs::TickPhase::Simulation,
	     // Nothing declared, for the travel system's reasons.
	     .access = {},
	     .after = {std::string{kHelmSystem}},
	     .run = [rules, &world](entt::registry &, double) { RescueAll(world, *rules); }},
	    {.next = [rules](const SimWorld &target) { return RescueNext(target, *rules); }});

	world.RegisterSystem(
	    {.name = std::string{kGearSystem},
	     .phase = Jettison::Ecs::TickPhase::Simulation,
	     .access = Access::Of<Dock::Docking, Sim::Helm>().Writing<Physics::Parts>(),
	     .after = {std::string{kHelmSystem}, std::string{kRescueSystem}},
	     .run = [&world](entt::registry &, double) { WorkGear(world); },
	     .before = {std::string{kPassengerSystem}}},
	    {.next = [](const SimWorld &target) { return WorkGearNext(target); }});

	RegisterPassengers(world, requests, identities, rules->fleet);

	// Nothing to bill in a step physics is quiet in, as it begins no contact then.
	world.RegisterSystem(
	    {.name = std::string{kDamageSystem},
	     .phase = Jettison::Ecs::TickPhase::Simulation,
	     .access =
	         Access::Of<World::Ship>().Writing<World::Damage, World::Arrears, World::HardContact>(),
	     .after =
	         {std::string{Physics::PhysicsWorld::kSystemName}, std::string{kSystem},
	          std::string{kPassengerSystem}},
	     .run = [rules, &world](entt::registry &, double) { BillContacts(world, *rules); }},
	    {.next = [](const SimWorld &) { return std::numeric_limits<std::uint64_t>::max(); }});
	return rules->fleet;
}


entt::entity OpenStation(SimWorld &world, const Fleet &fleet, const Content::VenueDefinition &venue)
{
	return fleet.Docks().MakePlatform(world, Sim::FrameId(venue.systemId), venue.venueId, venue.layout);
}


void OpenStations(SimWorld &world, const Fleet &fleet)
{
	const Content::ContentSet &content = fleet.Content();
	const Content::ScenarioDefinition &scenario = Content::SelectedScenario(content);
	for (const Content::VenueDefinition &venue : scenario.venues)
	{
		if (fleet.StationOf(world.Registry(), venue.venueId) != entt::null)
			throw std::invalid_argument{std::format("the world already has '{}'", venue.venueId)};

		// A port site's station is made as a company builds it (L05).
		if (venue.site.empty())
			(void)OpenStation(world, fleet, venue);
	}

	// None where no lane leads through them, as each is moved every step.
	if (content.galaxy.lanes.empty())
		return;
	for (const Space::StarSystem &system : content.systems)
		fleet.Gates().MakeGates(world, Sim::FrameId(system.name));
	const auto planetOf = [&](const std::string &planetId) -> const Content::PlanetDefinition &
	{ return *std::ranges::find(scenario.planets, planetId, &Content::PlanetDefinition::planetId); };
	for (const Content::LaneDefinition &lane : scenario.lanes)
	{
		const Content::PlanetDefinition &from = planetOf(lane.fromPlanetId);
		const Content::PlanetDefinition &to = planetOf(lane.toPlanetId);
		for (const auto &[gateId, pPlanet] :
		     {std::pair{lane.fromGate, &from}, std::pair{lane.toGate, &to}})
			world.Registry().emplace<World::GateFare>(
			    Space::Gates::FindGate(world.Registry(), Sim::FrameId(pPlanet->systemId), gateId),
			    gateId, pPlanet->gateOperatorId, from.systemId == to.systemId);
	}
}
} // namespace Manifest::Travel
