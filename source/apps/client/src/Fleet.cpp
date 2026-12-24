#include <manifest/client/Fleet.h>

#include <algorithm>
#include <cmath>
#include <string_view>

#include <jettison/reflect/Reflect.h>
#include <jettison/time/FixedStep.h>

#include <manifest/client/HelmReadout.h>
#include <manifest/world/LifeSupport.h>

namespace Manifest::Client
{
namespace
{
constexpr double kFull = 100.0;


// The whole percent of its tank a store fills; a server's numbers, so one that is none reads as
// nothing.
std::int64_t PercentOf(double held, double most)
{
	return held > 0.0 && most > 0.0 && std::isfinite(held / most)
	           ? std::llround(std::min(held / most, 1.0) * kFull)
	           : 0;
}


void ShowJourney(FleetRow &row, const Query::ShipView &ship, double step)
{
	const World::Journey &journey = *ship.journey;
	row.state = journey.Towed() ? kTowed : kUnderWay;
	row.placeId = journey.venueId;
	row.leg = Jettison::Reflect::EnumName(journey.leg);
	row.lanes = static_cast<std::uint64_t>(
	    journey.route.end() - std::ranges::find(journey.route, journey.gate));
	row.timed = ship.legEnds > 0;
	if (!row.timed)
		return;
	const double seconds = static_cast<double>(ship.legEnds) * step;
	row.endsDay = static_cast<std::uint64_t>(seconds / Jettison::Time::kSecondsPerDay) + 1;
	row.endsMinutes = static_cast<std::int64_t>(
	    std::fmod(seconds, Jettison::Time::kSecondsPerDay) / Jettison::Time::kSecondsPerMinute);
}
} // namespace


FleetScreen MakeFleet(
    const Query::Snapshot &snapshot, std::span<const ShipRow> rows, const Content::ContentSet *pContent,
    double step)
{
	FleetScreen screen;
	if (snapshot.companies.empty())
		return screen;
	for (const Query::ShipView &ship : snapshot.companies.front().ships)
	{
		const auto shown = std::ranges::find(rows, ship.shipId, &ShipRow::shipId);
		if (shown == rows.end())
			continue;
		FleetRow &row = screen.ships.emplace_back();
		row.shipId = ship.shipId;
		row.displayName = ship.displayName;
		row.hullId = ship.hullId;
		row.chosen = shown->chosen;
		row.aboard = shown->aboard;
		row.hold = ship.hold;
		row.bookedAt = shown->bookedAt;
		row.passengers = shown->passengers;
		row.policy = ship.policy && ship.policy->enabled;
		if (row.policy)
			row.duty = ship.route                                              ? kOnRoute
			           : ship.job && ship.job->phase == World::Phase::Scouting ? kScouting
			                                                                   : kTrading;
		row.reactionPercent = PercentOf(ship.fuel.reactionMass, ship.fuelTanks.reactionMass);
		row.pelletsPercent = PercentOf(ship.fuel.pellets, ship.fuelTanks.pellets);

		// At its pad what it owes has its repairs among it.
		row.bill = std::clamp<std::int64_t>(std::max(ship.owed, ship.repairs), 0, Core::kMaxCredits);
		if (!ship.dockedAt.empty())
		{
			row.state = kDocked;
			row.placeId = ship.dockedAt;
		}
		else if (ship.journey && !ship.journey->Ended())
			ShowJourney(row, ship, step);
		else
			row.state = kHolding;
		if (const Content::ShipClassSpec *pHull =
		        pContent != nullptr ? Content::FindHull(*pContent, ship.hullId) : nullptr;
		    pHull != nullptr && pHull->occupants.value_or(0) > 0)
		{
			const double days =
			    World::AirOf(
			        *pContent, *pHull, ship.systems, ship.lifeSupport, World::PeopleOf(ship.passengers))
			        .Days();
			row.peopled = std::isfinite(days);
			row.airDays = row.peopled ? std::max(days, 0.0) : 0.0;
		}
		for (const Query::FreightView &view : snapshot.freight)
			if (view.freight.state == World::TenderState::Awarded && view.freight.shipId == ship.shipId)
				row.freight.push_back(
				    {view.freight.destinationId, view.freight.totes, view.freight.delivered});

		const auto needs = [&row](bool needed, std::string_view what)
		{
			if (needed)
				row.needs.emplace_back(what);
		};
		const auto low = [](double held, double most)
		{ return most > 0.0 && !(held >= most * kLowShare); };
		const bool journeying = row.state == kUnderWay || row.state == kTowed;
		needs(row.peopled && row.state != kTowed && row.airDays < kLowOxygenDays, kNeedsAir);
		needs(
		    !journeying && (low(ship.fuel.reactionMass, ship.fuelTanks.reactionMass) ||
		                    low(ship.fuel.pellets, ship.fuelTanks.pellets)),
		    kNeedsFuel);
		needs(row.bill > 0, kNeedsPaying);
		needs(
		    !journeying && std::ranges::any_of(
		                       row.passengers, [](const PassengerRow &party) { return party.soon; }),
		    kNeedsLanding);
		needs(
		    row.state == kDocked && !row.policy && row.freight.empty() && row.passengers.empty() &&
		        row.hold > 0 &&
		        static_cast<double>(row.aboard) >= static_cast<double>(row.hold) * kFullHold,
		    kNeedsOrders);
	}
	return screen;
}


void RegisterFleetTypes()
{
	using namespace Jettison::Reflect;
	constexpr Attribute kSaved = Attribute::Saved;
	RegisterType<FleetLoad>("Manifest.Client.FleetLoad")
	    .Field<&FleetLoad::destinationId>("destinationId", kSaved)
	    .Field<&FleetLoad::totes>("totes", kSaved)
	    .Field<&FleetLoad::delivered>("delivered", kSaved);
	RegisterType<FleetRow>("Manifest.Client.FleetRow")
	    .Field<&FleetRow::shipId>("shipId", kSaved)
	    .Field<&FleetRow::displayName>("displayName", kSaved)
	    .Field<&FleetRow::hullId>("hullId", kSaved)
	    .Field<&FleetRow::chosen>("chosen", kSaved)
	    .Field<&FleetRow::state>("state", kSaved)
	    .Field<&FleetRow::placeId>("placeId", kSaved)
	    .Field<&FleetRow::leg>("leg", kSaved)
	    .Field<&FleetRow::lanes>("lanes", kSaved)
	    .Field<&FleetRow::timed>("timed", kSaved)
	    .Field<&FleetRow::endsDay>("endsDay", kSaved)
	    .Field<&FleetRow::endsMinutes>("endsMinutes", kSaved)
	    .Field<&FleetRow::aboard>("aboard", kSaved)
	    .Field<&FleetRow::hold>("hold", kSaved)
	    .Field<&FleetRow::reactionPercent>("reactionPercent", kSaved)
	    .Field<&FleetRow::pelletsPercent>("pelletsPercent", kSaved)
	    .Field<&FleetRow::peopled>("peopled", kSaved)
	    .Field<&FleetRow::airDays>("airDays", kSaved)
	    .Field<&FleetRow::bill>("bill", kSaved)
	    .Field<&FleetRow::policy>("policy", kSaved)
	    .Field<&FleetRow::duty>("duty", kSaved)
	    .Field<&FleetRow::bookedAt>("bookedAt", kSaved)
	    .Field<&FleetRow::freight>("freight", kSaved)
	    .Field<&FleetRow::passengers>("passengers", kSaved)
	    .Field<&FleetRow::needs>("needs", kSaved);
	RegisterType<FleetScreen>("Manifest.Client.FleetScreen")
	    .Field<&FleetScreen::ships>("ships", kSaved)
	    .Field<&FleetScreen::large>("large", kSaved);
}
} // namespace Manifest::Client
