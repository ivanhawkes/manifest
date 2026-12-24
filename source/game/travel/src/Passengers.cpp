#include <manifest/travel/Passengers.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <numeric>
#include <optional>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

#include <jettison/core/Assert.h>
#include <jettison/math/Random.h>
#include <jettison/profile/Profile.h>
#include <jettison/reflect/Reflect.h>
#include <jettison/sim/Order.h>
#include <jettison/sim/Snapshot.h>
#include <jettison/time/FixedStep.h>

#include <manifest/config/SimulationConfig.h>
#include <manifest/content/Definitions.h>
#include <manifest/types/Units.h>
#include <manifest/world/LifeSupport.h>
#include <manifest/world/Periods.h>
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
using World::Kind;
using World::Party;

constexpr auto kSecondsPerDay = static_cast<double>(Jettison::Time::kSecondsPerDay);

struct Rules
{
	World::Identities &identities;
	const Fleet &fleet;
	std::uint64_t hourSteps{0};
	std::uint64_t lateSteps{0};


	const Content::PassengerTuning &Tuning() const
	{
		return fleet.Content().tuning.passengers;
	}
};


// Credits the account. What a fare pays out or gives back was the world's already, so only a balance
// near the limit overflows, an invariant breach that stops the step rather than wrap.
void Credit(
    entt::registry &registry, const Rules &rules, Kind kind, const std::string &id, std::int64_t amount)
{
	std::int64_t &balance = registry.get<World::Account>(rules.identities.Require(kind, id)).balance;
	if (amount > Core::kMaxCredits - balance)
		throw std::overflow_error{"a passenger's fare exceeds its account"};
	balance += amount;
}


const Party *Find(const World::Parties *pParties, std::string_view partyId)
{
	if (!pParties)
		return nullptr;
	const auto at = std::ranges::find(pParties->parties, partyId, &Party::partyId);
	return at == pParties->parties.end() ? nullptr : &*at;
}


// The party taken out of those the entity holds, and the list with its last; none when it is not there.
std::optional<Party> Take(entt::registry &registry, entt::entity holder, std::string_view partyId)
{
	auto *pParties = registry.try_get<World::Parties>(holder);
	if (!pParties)
		return std::nullopt;
	const auto at = std::ranges::find(pParties->parties, partyId, &Party::partyId);
	if (at == pParties->parties.end())
		return std::nullopt;
	Party taken = std::move(*at);
	pParties->parties.erase(at);
	if (pParties->parties.empty())
		registry.remove<World::Parties>(holder);
	return taken;
}


bool VenueOpen(const entt::registry &registry, const Rules &rules, const std::string &venueId)
{
	const entt::entity broker = rules.identities.Find(Kind::Broker, venueId);
	return broker != entt::null && !registry.get<const World::Broker>(broker).operatorId.empty();
}


// The party leaves the ship where it is docked: where it is going it pays what its fare has come to by
// now, and anywhere else nothing, the rest its region's again. Told on its journey unless it was put
// off.
void Alight(
    SimWorld &world, const Rules &rules, entt::entity ship, const std::string &partyId,
    bool putOff = false)
{
	entt::registry &registry = world.Registry();
	const std::optional<Party> party = Take(registry, ship, partyId);
	JETTISON_VERIFY(party);
	const World::Ship &record = registry.get<const World::Ship>(ship);
	const std::uint64_t now = world.Clock().Step();
	const bool arrived = record.dockedAt == party->destinationId;
	const std::int64_t paid = arrived ? World::FareAt(*party, now, rules.lateSteps) : 0;
	Credit(registry, rules, Kind::CompanyAccount, record.companyId, paid);
	Credit(registry, rules, Kind::HouseholdAccount, party->regionId, party->fare - paid);
	if (auto *pJourney = registry.try_get<World::Journey>(ship); pJourney && !putOff)
	{
		pJourney->alighted += party->people;
		pJourney->fares += paid;
	}
	world.Events().Emit(
	    World::Activity{
	        .what = arrived ? "fare" : "passengers-put-off",
	        .companyId = record.companyId,
	        .shipId = registry.get<const World::Identity>(ship).id,
	        .placeId = record.dockedAt,
	        .toId = party->destinationId,
	        .credits = paid});

	// No fault of the ship's company when the station they want is gone, or will not have it.
	const bool refused =
	    !VenueOpen(registry, rules, party->destinationId) ||
	    !World::Admits(registry, rules.identities, rules.fleet.Content(), party->destinationId, ship);
	if (arrived ? now <= party->due : !refused)
		World::Judge(
		    world, rules.identities, record.companyId,
		    arrived ? World::Conduct::PassengersBrought : World::Conduct::PassengersFailed, party->fare,
		    party->regionId);
}


// A docked ship of the actor's company, not setting out, or why it is none.
Result Docked(
    const entt::registry &registry, const Rules &rules, const Actor &actor, const std::string &shipId,
    entt::entity &ship)
{
	ship = rules.identities.Find(Kind::Ship, shipId);
	if (ship == entt::null)
		return Result::UnknownTarget;
	if (!World::Owns(registry, rules.identities, actor.id, ship))
		return Result::NotAuthorised;
	if (registry.get<const World::Ship>(ship).dockedAt.empty())
		return Result::NotDocked;
	return World::SettingOut(registry, ship) ? Result::Travelling : Result::Succeeded;
}


// Why the party is not among those waiting where the ship is.
Result Missing(const entt::registry &registry, const Rules &rules, const std::string &partyId)
{
	for (const auto [entity, sales, waiting] :
	     registry.view<const World::Sales, const World::Parties>().each())
		if (Find(&waiting, partyId))
			return Result::WrongVenue;
	const std::uint64_t number = World::IssuedNumber(Kind::Party, partyId).value_or(0);
	return number > 0 && number <= rules.identities.LastIssued(Kind::Party) ? Result::Closed
	                                                                        : Result::UnknownTarget;
}


// Whether the ship's air would last everyone, these people too, the time and passengers.airSpareDays
// more. A ship that carries no one keeps no air for anyone.
bool Breathes(
    const entt::registry &registry, const Rules &rules, entt::entity ship, std::uint32_t people,
    double seconds)
{
	const Content::ContentSet &content = rules.fleet.Content();
	const Content::ShipClassSpec *pHull =
	    Content::FindHull(content, registry.get<const World::Ship>(ship).hullId);
	const auto *pLifeSupport = registry.try_get<const World::LifeSupport>(ship);
	if (!pHull || !pLifeSupport || pHull->occupants.value_or(0) == 0)
		return false;
	const auto *pSystems = registry.try_get<const World::Systems>(ship);
	return World::AirOf(
	           content, *pHull,
	           pSystems ? std::span<const World::Fitting>{pSystems->fitted}
	                    : std::span<const World::Fitting>{},
	           *pLifeSupport, World::PassengersAboard(registry, ship) + people)
	           .Days() >= seconds / kSecondsPerDay + rules.Tuning().airSpareDays;
}


Result Boards(SimWorld &world, const Rules &rules, const Actor &actor, const Board &board)
{
	entt::registry &registry = world.Registry();
	entt::entity ship = entt::null;
	if (const Result docked = Docked(registry, rules, actor, board.shipId, ship);
	    docked != Result::Succeeded)
		return docked;
	const std::string &venueId = registry.get<const World::Ship>(ship).dockedAt;
	const entt::entity market = rules.identities.Require(Kind::Market, venueId);
	const Party *pParty = Find(registry.try_get<const World::Parties>(market), board.partyId);
	if (!pParty)
		return Missing(registry, rules, board.partyId);
	if (const auto *pPolicy = registry.try_get<const World::Policy>(ship); pPolicy && pPolicy->enabled)
		return Result::OnPolicy;
	const Trip trip =
	    FastestTrip(world, rules.identities, rules.fleet, actor, ship, pParty->destinationId);
	if (trip.result != Result::Succeeded && trip.result != Result::InsufficientFunds &&
	    trip.result != Result::InsufficientFuel)
		return trip.result;
	if (rules.identities.FreeLitres(registry, ship) <
	    pParty->people * World::kPassengerTotes * Core::kLitresPerTote)
		return Result::CapacityExceeded;
	if (!Breathes(registry, rules, ship, pParty->people, trip.seconds))
		return Result::InsufficientAir;

	std::optional<Party> party = Take(registry, market, board.partyId);
	registry.get_or_emplace<World::Parties>(ship).parties.push_back(*std::move(party));
	return Result::Succeeded;
}


Result PutsOff(SimWorld &world, const Rules &rules, const Actor &actor, const PutOff &put)
{
	const entt::registry &registry = world.Registry();
	entt::entity ship = entt::null;
	if (const Result docked = Docked(registry, rules, actor, put.shipId, ship);
	    docked != Result::Succeeded)
		return docked;
	if (!Find(registry.try_get<const World::Parties>(ship), put.partyId))
		return Result::UnknownTarget;
	Alight(world, rules, ship, put.partyId, true);
	return Result::Succeeded;
}


// One of the weights' places, each as likely as its weight; the last of no weight at all.
std::size_t Drawn(Jettison::Math::Random &random, std::span<const int> weights)
{
	int at = random.Range(0, std::max(std::accumulate(weights.begin(), weights.end(), 0) - 1, 0));
	std::size_t place = 0;
	while (place + 1 < weights.size() && at >= weights[place])
		at -= weights[place++];
	return place;
}


// Where a party at the venue wants to go: about its planet, elsewhere in its star system or past a
// gate, as likely as the tuning has each, and any open station there alike. None where there is none.
const Content::VenueDefinition *Wanted(
    const entt::registry &registry, const Rules &rules, const Content::VenueDefinition &from,
    Jettison::Math::Random &random)
{
	std::array<std::vector<const Content::VenueDefinition *>, kReachCount> within;
	for (const Content::VenueDefinition &venue :
	     Content::SelectedScenario(rules.fleet.Content()).venues)
	{
		if (venue.venueId == from.venueId || !VenueOpen(registry, rules, venue.venueId))
			continue;
		const Reach reach = venue.systemId != from.systemId ? Reach::Beyond
		                    : !venue.planetId.empty() && venue.planetId == from.planetId
		                        ? Reach::Planet
		                        : Reach::System;
		within[static_cast<std::size_t>(reach)].push_back(&venue);
	}
	const Content::PassengerTuning &tuning = rules.Tuning();
	std::array<int, kReachCount> weights{tuning.planetWeight, tuning.systemWeight, tuning.beyondWeight};
	for (std::size_t reach = 0; reach < kReachCount; ++reach)
		if (within[reach].empty())
			weights[reach] = 0;
	if (std::accumulate(weights.begin(), weights.end(), 0) == 0)
		return nullptr;
	const std::vector<const Content::VenueDefinition *> &to = within[Drawn(random, weights)];
	return to[static_cast<std::size_t>(random.Range(0, static_cast<std::int32_t>(to.size()) - 1))];
}


// The hours a ship at one g, turning over half way, would take by the way between the stations now, its
// lanes' transits with them: what a fare and a deadline are reckoned by, whoever flies it. None where
// no way leads.
std::optional<double> WayHours(
    const entt::registry &registry, const Rules &rules, const Content::VenueDefinition &from,
    std::string_view to)
{
	const entt::entity station = rules.fleet.StationOf(registry, from.venueId);
	if (station == entt::null)
		return std::nullopt;
	const std::optional<Itinerary> way = Plan(
	    registry, rules.fleet.Content(), Jettison::Sim::FrameId(from.systemId),
	    registry.get<const Jettison::Sim::Transform>(station).position, from.venueId, to);
	if (!way)
		return std::nullopt;
	double seconds = 0.0;
	for (const Hop &hop : way->hops)
		seconds += 2.0 * std::sqrt(hop.metres / kStandardGravity);
	for (const Content::Jump &jump : way->jumps)
		seconds += jump.transitSeconds;
	return seconds / static_cast<double>(Jettison::Time::kSecondsPerHour);
}


// Another party at the venue, if the people of the region drawn have the fare: it is taken from them
// now. Nobody when they have not, or no way leads where they would go.
void List(
    SimWorld &world, const Rules &rules, const Content::VenueDefinition &venue, entt::entity market,
    Jettison::Math::Random &random)
{
	entt::registry &registry = world.Registry();
	const Content::PassengerTuning &tuning = rules.Tuning();
	const Content::VenueDefinition *pTo = Wanted(registry, rules, venue, random);
	if (!pTo)
		return;
	const std::string &regionId = venue
	                                  .regions[static_cast<std::size_t>(random.Range(
	                                      0, static_cast<std::int32_t>(venue.regions.size()) - 1))]
	                                  .regionId;
	const auto people = static_cast<std::uint32_t>(Drawn(random, tuning.sizes) + 1);
	const entt::entity region = rules.identities.Require(Kind::Region, regionId);
	if (registry.get<const World::Region>(region).population < people)
		return;
	const std::optional<double> hours = WayHours(registry, rules, venue, pTo->venueId);
	if (!hours)
		return;
	const std::int64_t fare = people * (tuning.farePerPerson +
	                                    std::llround(static_cast<double>(tuning.farePerHour) * *hours));
	std::int64_t &households =
	    registry.get<World::Account>(rules.identities.Require(Kind::HouseholdAccount, regionId))
	        .balance;
	if (fare > households / Core::kWholeBps * tuning.householdBps)
		return;

	households -= fare;
	const std::uint64_t until = world.Clock().Step() + tuning.waitHours * rules.hourSteps;
	registry.get_or_emplace<World::Parties>(market).parties.push_back(
	    {.partyId = rules.identities.MustIssue(Kind::Party),
	     .regionId = regionId,
	     .originId = venue.venueId,
	     .destinationId = pTo->venueId,
	     .people = people,
	     .fare = fare,
	     .until = until,
	     .due = until + static_cast<std::uint64_t>(std::llround(
	                        (tuning.dueHours + tuning.dueTimes * *hours) *
	                        static_cast<double>(rules.hourSteps)))});
}


void Run(SimWorld &world, const Rules &rules)
{
	ZoneScopedN("Manifest.Travel.Passengers");
	entt::registry &registry = world.Registry();
	const std::uint64_t now = world.Clock().Step();
	std::vector<std::pair<entt::entity, std::string>> leaving;
	for (const entt::entity ship : Jettison::Sim::InEntityOrder<World::Parties>(registry))
	{
		const auto *pShip = registry.try_get<const World::Ship>(ship);
		if (!pShip || pShip->dockedAt.empty())
			continue;
		for (const Party &party : registry.get<const World::Parties>(ship).parties)
			if (party.destinationId == pShip->dockedAt || party.due + rules.lateSteps <= now)
				leaving.emplace_back(ship, party.partyId);
	}
	for (const auto &[ship, partyId] : leaving)
		Alight(world, rules, ship, partyId);

	if (!Content::SelectedScenario(rules.fleet.Content()).passengers ||
	    !World::EndsPeriod(now, rules.hourSteps))
		return;
	const Content::PassengerTuning &tuning = rules.Tuning();
	for (const Content::VenueDefinition &venue :
	     Content::SelectedScenario(rules.fleet.Content()).venues)
	{
		if (venue.regions.empty() || !VenueOpen(registry, rules, venue.venueId))
			continue;
		const entt::entity market = rules.identities.Require(Kind::Market, venue.venueId);
		std::size_t waiting = 0;
		if (const auto *pWaiting = registry.try_get<const World::Parties>(market))
		{
			std::vector<std::string> gone;
			for (const Party &party : pWaiting->parties)
				if (party.until <= now)
					gone.push_back(party.partyId);
			waiting = pWaiting->parties.size() - gone.size();
			for (const std::string &partyId : gone)
				if (const std::optional<Party> party = Take(registry, market, partyId))
					Credit(registry, rules, Kind::HouseholdAccount, party->regionId, party->fare);
		}

		// Someone is always about to want a ride where nobody waits.
		auto random = Jettison::Math::Random::FromKeys(now, entt::to_integral(market));
		if (waiting == 0 || (waiting < tuning.mostWaiting &&
		                     random.Range(0, static_cast<std::int32_t>(tuning.hoursBetween) - 1) == 0))
			List(world, rules, venue, market, random);
	}
}


// The first step it has work in (Jettison::Sim::Quiet): the step a party may leave its docked ship, and
// each hour's last where parties are listed.
std::uint64_t RunNext(const SimWorld &world, const Rules &rules)
{
	const std::uint64_t now = world.Clock().Step();
	std::uint64_t next = Content::SelectedScenario(rules.fleet.Content()).passengers
	                         ? World::LastStepOf(now, rules.hourSteps)
	                         : std::numeric_limits<std::uint64_t>::max();
	for (const auto [entity, ship, aboard] :
	     world.Registry().view<const World::Ship, const World::Parties>().each())
		for (const Party &party : aboard.parties)
			if (!ship.dockedAt.empty())
				next = std::min(
				    next, party.destinationId == ship.dockedAt
				              ? now
				              : std::max(now, party.due + rules.lateSteps));
	return next;
}
} // namespace


void RegisterPassengerCommandTypes()
{
	using namespace Jettison::Reflect;
	RegisterType<Board>("Manifest.Travel.Board")
	    .Field<&Board::partyId>("partyId", Attribute::Saved)
	    .Field<&Board::shipId>("shipId", Attribute::Saved);
	RegisterType<PutOff>("Manifest.Travel.PutOff")
	    .Field<&PutOff::partyId>("partyId", Attribute::Saved)
	    .Field<&PutOff::shipId>("shipId", Attribute::Saved);
}


void RegisterPassengers(
    SimWorld &world, Command::Requests &requests, World::Identities &identities, const Fleet &fleet)
{
	const Content::TuningDefinition &tuning = fleet.Content().tuning;
	const std::uint64_t hourSteps =
	    World::PeriodsOf(world.FixedStep(), tuning.economy.intervalSeconds).hourSteps;
	const auto rules = std::make_shared<const Rules>(
	    identities, fleet, hourSteps, tuning.passengers.lateHours * hourSteps);
	requests.Register<Board>(
	    std::string{kBoard}, kPassengersVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const Board &board)
	    { return Boards(target, *rules, actor, board); });
	requests.Register<PutOff>(
	    std::string{kPutOff}, kPassengersVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const PutOff &put)
	    { return PutsOff(target, *rules, actor, put); });
	world.RegisterSystem(
	    {.name = std::string{kPassengerSystem},
	     .phase = Jettison::Ecs::TickPhase::Simulation,
	     .access = Jettison::Ecs::Access{},
	     .after = {std::string{kRescueSystem}},
	     .run = [rules, &world](entt::registry &, double) { Run(world, *rules); }},
	    {.next = [rules](const SimWorld &target) { return RunNext(target, *rules); }});
}
} // namespace Manifest::Travel
