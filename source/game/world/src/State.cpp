#include <manifest/world/State.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <iterator>
#include <tuple>

#include <jettison/core/Sorted.h>
#include <jettison/math/Integer.h>
#include <jettison/reflect/Reflect.h>

#include <manifest/world/Customs.h>
#include <manifest/world/Identities.h>
#include <manifest/world/Passengers.h>
#include <manifest/world/Social.h>

namespace Manifest::World
{
Kind AccountOf(Kind owner)
{
	switch (owner)
	{
		case Kind::Broker: return Kind::BrokerAccount;
		case Kind::Employer: return Kind::EmployerAccount;
		case Kind::Household: return Kind::HouseholdAccount;
		default: return Kind::CompanyAccount;
	}
}


std::optional<std::string> Broken(const Stock &stock)
{
	for (std::size_t at = 0; at < stock.holdings.size(); ++at)
	{
		const Holding &holding = stock.holdings[at];
		if (holding.venueId.empty() || holding.itemId.empty())
			return "a holding names no venue or item";
		if (holding.available == 0 && holding.reserved == 0)
			return std::format("the holding of '{}' at '{}' is empty", holding.itemId, holding.venueId);
		if (holding.available > Core::kMaxWarehouseTotes ||
		    holding.reserved > Core::kMaxWarehouseTotes - holding.available)
			return std::format(
			    "the holding of '{}' at '{}' is over a warehouse's {} totes", holding.itemId,
			    holding.venueId, Core::kMaxWarehouseTotes);
		if (at > 0 && KeyOf(stock.holdings[at - 1]) >= KeyOf(holding))
			return "the holdings are out of order or held twice";
	}
	for (std::size_t at = 0; at < stock.loose.size(); ++at)
	{
		const Loose &loose = stock.loose[at];
		if (loose.venueId.empty() || loose.itemId.empty() || !std::isfinite(loose.quantity) ||
		    loose.quantity <= 0.0)
			return "a loose good names no venue or item, or is nothing";
		if (at > 0 && std::tie(stock.loose[at - 1].venueId, stock.loose[at - 1].itemId) >=
		                  std::tie(loose.venueId, loose.itemId))
			return "the loose goods are out of order or held twice";
	}
	return std::nullopt;
}


std::optional<std::string> Broken(const Cargo &cargo)
{
	// What a hold carries at the smallest container: a load that knows the hull holds it to its volume
	// (Identities::Prepare).
	constexpr std::uint64_t kMost = Core::kMaxHoldTotes * Core::kLitresPerTote;
	std::uint64_t carried = 0;
	for (std::size_t at = 0; at < cargo.lots.size(); ++at)
	{
		const Lot &lot = cargo.lots[at];
		if (lot.itemId.empty() || lot.totes == 0)
			return "a lot names no item or holds no tote";
		if (lot.totes > kMost - carried)
			return std::format("the lots are over a hold's {} litres", kMost);
		carried += lot.totes;
		if (at > 0 && cargo.lots[at - 1].itemId >= lot.itemId)
			return "the lots are out of order or held twice";
	}
	for (std::size_t at = 0; at < cargo.opened.size(); ++at)
	{
		const Opened &opened = cargo.opened[at];
		if (opened.itemId.empty() || !std::isfinite(opened.quantity) || opened.quantity <= 0.0)
			return "an opened tote names no item or holds nothing";
		if (carried == kMost)
			return std::format("the lots and opened totes are over a hold's {} litres", kMost);
		++carried;
		if (at > 0 && cargo.opened[at - 1].itemId >= opened.itemId)
			return "the opened totes are out of order or opened twice";
	}
	return std::nullopt;
}


std::optional<std::string> Broken(const Order &order)
{
	if ((order.ownerKind != Kind::Company && order.ownerKind != Kind::Broker &&
	     order.ownerKind != Kind::Employer && order.ownerKind != Kind::Household) ||
	    order.ownerId.empty() || order.venueId.empty() || order.itemId.empty())
		return "an order names no company or broker, venue or item";
	if (order.limit <= 0 || order.feeBps < 0 || order.feeBps > Core::kWholeBps || order.sequence == 0)
		return std::format("order {} has no price, fee or place in the book", order.sequence);
	if (order.remaining == 0 || order.remaining > order.totes || order.totes > Core::kMaxWarehouseTotes)
		return std::format("order {} has nothing left or more than it was placed for", order.sequence);

	// A buy reserves at least a credit for each tote it may still fill (Trade::PerTote).
	if (order.escrow < 0 || (order.side == Side::Sell && order.escrow != 0) ||
	    (order.side == Side::Buy && order.escrow < static_cast<std::int64_t>(order.remaining)))
		return std::format("order {} holds escrow it cannot", order.sequence);
	if (order.consigned &&
	    (order.side != Side::Sell || order.ownerKind != Kind::Company || order.expiresStep != 0))
		return std::format(
		    "order {} is a consignment that is not a company's sell with no expiry", order.sequence);
	return std::nullopt;
}


std::optional<std::string> Broken(const Region &region)
{
	if (!std::isfinite(region.fatigue) || region.fatigue < 0.0 || region.fatigue > 1.0)
		return "a region's fatigue is not in [0, 1]";
	if (region.quotaBps < Core::kWholeBps)
		return "a region's quota is below the normal rate";
	if (region.minimumWageBps < Core::kWholeBps)
		return "a region's minimum wage is below the normal wage";
	if (region.basicIncome < 0)
		return "a region's basic income is below 0";
	if (region.wageTaxBps < 0 || region.wageTaxBps > Core::kWholeBps)
		return "a region's wage-tax rate is not a share of its wages";
	if (!std::isfinite(region.corruption) || region.corruption < 0.0 || region.corruption > 1.0)
		return "a region's corruption is not in [0, 1]";
	return std::nullopt;
}


std::optional<std::string> Broken(const GateFare &fare)
{
	if (fare.scaleBps <= 0)
		return "a gate's fare scale is not above 0";
	return std::nullopt;
}


std::optional<std::string> Broken(const Damage &damage)
{
	if (damage.bill <= 0)
		return "a ship's damage bill is not above 0";
	return std::nullopt;
}


// Goods on the ground or on their way that no owner can have: of no venue or item, none of them or past
// a warehouse's, or out of order.
bool Unhaulable(const std::vector<Hauled> &goods)
{
	return std::ranges::any_of(
	           goods,
	           [](const Hauled &each)
	           {
		           return each.venueId.empty() || each.itemId.empty() ||
		                  (each.ground == 0 && each.moving == 0) ||
		                  each.ground > Core::kMaxWarehouseTotes ||
		                  each.moving > Core::kMaxWarehouseTotes - each.ground;
	           }) ||
	       std::ranges::adjacent_find(
	           goods, [](const Hauled &one, const Hauled &next)
	           { return HauledKeyOf(one) >= HauledKeyOf(next); }) != goods.end();
}


std::optional<std::string> Broken(const Production &production)
{
	if (Unhaulable(production.made) || Unhaulable(production.store))
		return "a production's goods on the ground are none, too many or out of order";
	if (production.taxCarry < 0)
		return "a production's tax carry is below 0";
	if (production.taxCarry >= Core::kWholeBps)
		return "a production's tax carry is a withheld credit or more";
	if (production.wageBps < Core::kWholeBps || production.recentWages < 0)
		return "a production's wage is below the normal one, or the wages it paid are below 0";
	for (auto each = production.opened.begin(); each != production.opened.end(); ++each)
		if (each->itemId.empty() || !std::isfinite(each->quantity) || each->quantity <= 0.0 ||
		    (each != production.opened.begin() && std::prev(each)->itemId >= each->itemId))
			return "a production's opened totes are not each of one item, above 0, in name order";
	for (std::size_t at = 0; at < production.batches.size(); ++at)
	{
		const Batch &batch = production.batches[at];
		if (batch.venueId.empty() || batch.itemId.empty() || batch.totes == 0 ||
		    batch.totes > Core::kMaxWarehouseTotes)
			return "a batch names no venue or item, or makes no tote or more than a warehouse holds";
		if (!std::isfinite(batch.duration) || batch.duration <= 0.0 || !std::isfinite(batch.progress) ||
		    batch.progress < 0.0 || batch.progress > batch.duration)
			return std::format(
			    "the batch of '{}' at '{}' has no duration or progress past it", batch.itemId,
			    batch.venueId);
		if (batch.wages < 0 || batch.paid < 0 || batch.paid > batch.wages)
			return std::format(
			    "the batch of '{}' at '{}' has paid more than its wages", batch.itemId, batch.venueId);
		if (at > 0 && std::tie(production.batches[at - 1].venueId, production.batches[at - 1].itemId) >=
		                  std::tie(batch.venueId, batch.itemId))
			return "the batches are out of order or under way twice";
	}
	return std::nullopt;
}


std::optional<std::string> Broken(const Pantry &pantry)
{
	if (Unhaulable(pantry.store))
		return "a pantry's goods on the ground are none, too many or out of order";
	for (const Opened &opened : pantry.opened)
		if (opened.itemId.empty() || !std::isfinite(opened.quantity) || opened.quantity <= 0.0)
			return "an opened tote names no item or holds nothing";
	const auto share = [](double value) { return value >= 0.0 && value <= 1.0; };
	for (const ClassHome &home : pantry.classes)
		if (!std::isfinite(home.funds) || home.funds < 0.0 || !std::isfinite(home.saved) ||
		    home.saved < 0.0 || !share(home.possessions) || !share(home.lately))
			return "a class's funds or savings are below 0 or its possessions not in [0, 1]";
	for (const Unmet &unmet : pantry.unmet)
		if (unmet.needId.empty() || !std::isfinite(unmet.quantity) || unmet.quantity < 0.0)
			return "an unmet need names no need or is below 0";
	for (const Unmet &unmet : pantry.unmet)
		if (!std::isfinite(unmet.pressure) || unmet.pressure < 0.0 || unmet.pressure > 1.0)
			return "a need's pressure is not in [0, 1]";
	if (!std::isfinite(pantry.severity) || pantry.severity < 0.0 || pantry.severity > 1.0)
		return "a pantry's severity is not in [0, 1]";
	return std::nullopt;
}


std::optional<std::string> Broken(const Systems &systems)
{
	for (std::size_t at = 0; at < systems.fitted.size(); ++at)
	{
		const Fitting &fitting = systems.fitted[at];
		if (fitting.skillId.empty())
			return "a system names no skill";
		if (fitting.tier < 1)
			return std::format("the system '{}' is fitted at tier {}", fitting.skillId, fitting.tier);
		if (at > 0 && systems.fitted[at - 1].skillId >= fitting.skillId)
			return "the systems are out of order or fitted twice";
	}
	return std::nullopt;
}


std::optional<std::string> Broken(const LifeSupport &lifeSupport)
{
	for (const std::vector<double> *const reserve : {&lifeSupport.tanks, &lifeSupport.cartridges})
		for (const double left : *reserve)
			if (!std::isfinite(left) || left < 0.0)
				return "a tank or a cartridge holds less than nothing, or no number";
	return std::nullopt;
}


std::optional<std::string> Broken(const Fuel &fuel)
{
	for (const double held : {fuel.reactionMass, fuel.pellets})
		if (!std::isfinite(held) || held < 0.0)
			return "a ship's fuel is less than nothing, or no number";
	return std::nullopt;
}


std::optional<std::string> Broken(const Journey &journey)
{
	for (const double paid : {journey.paid.reactionMass, journey.paid.pellets})
		if (!std::isfinite(paid) || paid < 0.0)
			return "a journey's fuel paid is less than nothing, or no number";
	if (journey.fine < 0 || journey.docking < 0 || journey.rescueFee < 0 || journey.fares < 0)
		return "a journey's fine, fares, docking fee or rescue's is less than nothing";
	if (journey.customs &&
	    (journey.customs->fine < 0 || journey.customs->searched == journey.customs->taken.empty()))
		return "a journey's search fined less than nothing, or took what no search did";
	return std::nullopt;
}


std::optional<std::string> Broken(const Sales &sales)
{
	for (std::size_t at = 0; at < sales.recent.size(); ++at)
	{
		const Sold &sold = sales.recent[at];
		if (sold.itemId.empty() || (sold.bought == 0 && sold.sold == 0))
			return "a sale names no item or sold no tote";
		if (at > 0 && std::tie(sales.recent[at - 1].step, sales.recent[at - 1].itemId) >=
		                  std::tie(sold.step, sold.itemId))
			return "the recent sales are out of order or listed twice";
	}
	for (std::size_t at = 0; at < sales.last.size(); ++at)
	{
		const LastSale &last = sales.last[at];
		if (last.itemId.empty() || last.price <= 0)
			return "a last sale names no item or price";
		if (at > 0 && sales.last[at - 1].itemId >= last.itemId)
			return "the last sales are out of order or listed twice";
	}
	return std::nullopt;
}


std::optional<std::string> Broken(const Report &report)
{
	if (report.venueId.empty() || report.since > report.observed)
		return "a market report names no venue, or its window starts after it was observed";
	for (const Line &line : report.lines)
	{
		const auto levels = [](const std::vector<Level> &side, auto better)
		{
			return side.size() <= kReportLevels &&
			       std::ranges::all_of(
			           side, [](const Level &level) { return level.price > 0 && level.totes > 0; }) &&
			       std::ranges::adjacent_find(
			           side, [&](const Level &a, const Level &b)
			           { return !better(a.price, b.price); }) == side.end();
		};
		if (line.itemId.empty() || !levels(line.bids, std::greater{}) ||
		    !levels(line.asks, std::less{}) || line.lastPrice < 0 || line.lastStep > report.observed)
			return std::format("the report of '{}' has a good of no item or price", report.venueId);
	}
	return std::nullopt;
}


std::optional<std::string> Broken(const Reports &reports)
{
	for (const std::vector<Report> *pEach : {&reports.reports, &reports.older})
		for (const Report &report : *pEach)
			if (std::optional<std::string> problem = Broken(report))
				return problem;
	if (std::ranges::adjacent_find(reports.reports, std::greater_equal{}, &Report::venueId) !=
	        reports.reports.end() ||
	    !std::ranges::is_sorted(reports.older, {}, &Report::venueId))
		return "the market reports are out of order or held twice";
	return std::nullopt;
}


std::optional<std::string> Broken(const BoughtReports &bought)
{
	for (const Report &report : bought.reports)
	{
		if (std::optional<std::string> problem = Broken(report))
			return problem;
		if (report.source != Source::Bought)
			return "a bought report is not of source Bought";
	}
	if (std::ranges::adjacent_find(bought.reports, std::greater_equal{}, &Report::venueId) !=
	    bought.reports.end())
		return "the bought reports are out of order or held twice";
	return std::nullopt;
}


std::optional<std::string> Broken(const Fees &fees)
{
	if (fees.berthPerOccupantHour < 0 || fees.arrearsRateBps < 0 || fees.upgradeShareBps < 0 ||
	    fees.shipShareBps < 0 || fees.handlingBps < 0 || fees.haulBps < 0)
		return "a venue's fee is below 0";
	for (auto each = fees.classes.begin(); each != fees.classes.end(); ++each)
	{
		if (each->padClass.empty() || each->docking < 0 || each->berthPerHour < 0)
			return "a venue's fee is of no pad class or below 0";
		if (each != fees.classes.begin() && std::prev(each)->padClass >= each->padClass)
			return "a venue's fees are not each of one pad class, in name order";
	}
	return std::nullopt;
}


const Holding *Find(
    std::span<const Holding> holdings, std::string_view venueId, std::string_view itemId)
{
	return Jettison::Core::FindSorted(holdings, HoldingKey{venueId, itemId}, KeyOf);
}


double Aboard(const Cargo &cargo, std::string_view itemId, double perTote)
{
	double aboard = 0.0;
	if (const auto opened = std::ranges::find(cargo.opened, itemId, &Opened::itemId);
	    opened != cargo.opened.end())
		aboard = opened->quantity;
	if (const auto lot = std::ranges::find(cargo.lots, itemId, &Lot::itemId); lot != cargo.lots.end())
		aboard += static_cast<double>(lot->totes) * perTote;
	return aboard;
}


bool Operational(const Facilities &facilities, Content::FacilityKind kind)
{
	return std::ranges::any_of(
	    facilities.facilities,
	    [&](const Facility &facility) { return facility.kind == kind && facility.operational; });
}


const ClassFees *Find(const Fees &fees, std::string_view padClass)
{
	const auto found = std::ranges::find(fees.classes, padClass, &ClassFees::padClass);
	return found == fees.classes.end() ? nullptr : &*found;
}

std::optional<std::string> Broken(const Booking &booking)
{
	if (booking.venueId.empty() || booking.companyId.empty())
		return "a booking names no venue or company";
	if (booking.docking < 0 || booking.perHour < 0 || booking.taken < 0)
		return "a booking's charge is below 0";
	const std::optional<std::int64_t> stay =
	    Jettison::Math::MulDiv(booking.perHour, booking.hours, 1, Jettison::Math::Round::Down);
	if (!stay || *stay > Core::kMaxCredits - booking.docking || booking.cap != booking.docking + *stay)
		return "a booking's cap is not its docking fee and its hours' berth fees";
	if (booking.taken > booking.cap || booking.served > booking.hours)
		return "a booking has taken more than its cap or served more than its hours";
	if ((booking.state == BookingState::Closed) != (booking.outcome != BookingOutcome::None))
		return "a booking's outcome does not match its state";
	if (booking.state == BookingState::Accepted && (booking.docked || booking.taken != 0))
		return "a booking not yet visited has taken a charge";
	return std::nullopt;
}


std::optional<std::string> Broken(const Terms &terms)
{
	if (terms.priorityBps < 0)
		return "a venue's priority premium is below 0";
	for (auto each = terms.denied.begin(); each != terms.denied.end(); ++each)
		if (each->empty() || (each != terms.denied.begin() && *std::prev(each) >= *each))
			return "a venue's denied companies are not each named once, in name order";
	return std::nullopt;
}


std::optional<std::string> Broken(const Construction &construction)
{
	const bool working = construction.phase != PortPhase::Gathering;
	if (construction.companyId.empty() || construction.deadline <= construction.started ||
	    construction.reserved < 0 ||
	    (construction.phase == PortPhase::Built && construction.reserved != 0) ||
	    (working
	         ? construction.begun < construction.started || construction.begun >= construction.deadline
	         : construction.begun != 0))
		return "a port's construction is no company's, ends before it starts, holds below 0 or holds "
		       "credits once built, or began its work outside its time";
	return std::nullopt;
}


std::optional<std::string> Broken(const Operation &operation)
{
	const auto share = [](int bps) { return bps >= 1 && bps <= static_cast<int>(Core::kWholeBps); };
	for (auto each = operation.bids.begin(); each != operation.bids.end(); ++each)
		if (each->companyId.empty() || !share(each->shareBps) ||
		    (each != operation.bids.begin() && std::prev(each)->companyId >= each->companyId))
			return "a port's operating bids are not each a company's once, in ID order, of a share in "
			       "basis points";
	const bool run = !operation.companyId.empty();
	if ((operation.bidClose == 0 && !operation.bids.empty()) || (run && operation.bidClose != 0))
		return "a port's operation holds bids with no tender open, or is tendered while it is run";
	if (run ? !share(operation.shareBps) || operation.security < 0 || operation.due < 0 ||
	              operation.termEnd <= operation.awarded
	        : operation.shareBps != 0 || operation.security != 0 || operation.due != 0 ||
	              operation.awarded != 0 || operation.termEnd != 0)
		return "a port's operator owes no share, holds below 0, or its term ends before it starts; or "
		       "its region runs it with an operator's terms";
	return std::nullopt;
}


namespace
{
// Whether the lots name each item once, in item order.
bool InItemOrder(const std::vector<Lot> &lots)
{
	return std::ranges::adjacent_find(
	           lots, [](const Lot &a, const Lot &b) { return a.itemId >= b.itemId; }) == lots.end();
}


// Whether the lots are each above 0, each item once, in item order.
bool Ordered(const std::vector<Lot> &lots)
{
	return InItemOrder(lots) && std::ranges::all_of(lots, [](const Lot &lot) { return lot.totes > 0; });
}
} // namespace


std::optional<std::string> Broken(const Deposits &deposits)
{
	if (!InItemOrder(deposits.reserves) || deposits.frontier != (deposits.termMilliseconds > 0) ||
	    std::ranges::any_of(deposits.reserves, [](const Lot &lot) { return lot.itemId.empty(); }))
		return "a region's reserves name no item, or an item twice or out of order, or it has a "
		       "concession's term and is not on the frontier, or none and is";
	return std::nullopt;
}


std::optional<std::string> Broken(const Concession &concession)
{
	if (!IssuedNumber(Kind::Concession, concession.id) || concession.planetId.empty() ||
	    concession.regionId.empty() || concession.companyId.empty() ||
	    concession.termMilliseconds == 0 ||
	    concession.remainingMilliseconds > concession.termMilliseconds || concession.revision == 0 ||
	    !std::ranges::is_sorted(concession.scope) ||
	    std::ranges::adjacent_find(concession.scope) != concession.scope.end())
		return "a concession has no issued ID, names no planet, region or company, has no term or more "
		       "of it left than "
		       "it was granted, no revision, or a scope out of order";
	return std::nullopt;
}


std::optional<std::string> Broken(const Extraction &extraction)
{
	if (extraction.companyId.empty() || extraction.regionId.empty() || extraction.venueId.empty() ||
	    !Ordered(extraction.surface) || !Ordered(extraction.transit) ||
	    extraction.received > extraction.extracted ||
	    (extraction.phase == ExtractionPhase::Gathering && extraction.robots > 0) ||
	    (extraction.phase != ExtractionPhase::Working &&
	     (!extraction.surface.empty() || !extraction.transit.empty() || extraction.idle)))
		return "an extraction names no company, region or venue, holds empty lots or lots out of "
		       "order, has received more than it extracted, has robots before it works, or holds or "
		       "idles while not working";
	return std::nullopt;
}


std::optional<std::string> Broken(const Expedition &expedition)
{
	const bool launched = expedition.phase >= ExpeditionPhase::InFlight;
	const bool arrived = expedition.phase >= ExpeditionPhase::Commissioning;
	if (expedition.companyId.empty() == expedition.regionId.empty() || expedition.venueId.empty() ||
	    expedition.jumpPoint.empty() || expedition.targetSystemId.empty() ||
	    expedition.targetJumpPoint.empty() || expedition.reserved < 0 || expedition.deadline == 0 ||
	    (expedition.phase == ExpeditionPhase::Cancelled && expedition.reserved > 0) ||
	    (launched ? expedition.reserved > 0 || expedition.convention == 0 ||
	                    expedition.flightMilliseconds == 0
	              : expedition.launchedAt > 0 || expedition.flightMilliseconds > 0 ||
	                    expedition.commissioningMilliseconds > 0 || expedition.convention != 0) ||
	    (arrived && expedition.arrivedAt != expedition.launchedAt + expedition.flightMilliseconds) ||
	    (!arrived && expedition.arrivedAt > 0))
		return "an expedition names not one of a company and a region, or no origin or target, has no "
		       "deadline, holds credits other than before its launch or cancellation, or has launch or "
		       "arrival terms other than once launched or arrived";
	if (!std::ranges::all_of(expedition.banned, [](const std::string &id) { return !id.empty(); }) ||
	    std::ranges::adjacent_find(expedition.banned, std::ranges::greater_equal{}) !=
	        expedition.banned.end() ||
	    (!launched && expedition.outageUntil > 0))
		return "an expedition's bans are not companies in name order, each once, or it has an outage "
		       "before its launch";
	const auto returnBroken = [&](const PairReturn &right)
	{
		return right.shipId.empty() || right.fee < 0 || right.totes == 0 ||
		       (right.gateId != expedition.jumpPoint && right.gateId != expedition.targetJumpPoint);
	};
	if ((expedition.phase != ExpeditionPhase::Open && !expedition.returns.empty()) ||
	    std::ranges::any_of(expedition.returns, returnBroken) ||
	    std::ranges::adjacent_find(
	        expedition.returns, std::ranges::greater_equal{}, &PairReturn::shipId) !=
	        expedition.returns.end())
		return "an expedition's returns are not each a ship's, once in name order, through one of its "
		       "gates, holding a fare of 0 or more and supplies, of an open pair";
	return std::nullopt;
}


std::optional<std::string> Broken(const Colony &colony)
{
	const bool gathering = colony.phase == ColonyPhase::Gathering;
	if (colony.companyId.empty() || colony.regionId.empty() || colony.displayName.empty() ||
	    (gathering && (!colony.unmet.empty() || colony.terraformedDays > 0 || colony.shortDays > 0 ||
	                   colony.portlessDays > 0 || colony.people != 0.0 || colony.deposit < 0 ||
	                   colony.deadline == 0)) ||
	    !std::isfinite(colony.people) || colony.people < 0.0 ||
	    (!gathering && (colony.deposit != 0 || colony.deadline != 0)))
		return "a colony names no company, region or name, counts unmet needs, short days, "
		       "portless days, people "
		       "or terraforming before it is founded, counts no finite people of 0 or more, or holds a "
		       "deposit or deadline other than while it gathers";
	return std::nullopt;
}


std::optional<BookingPrice> PriceOf(
    const Fees &fees, int priorityBps, std::string_view padClass, std::int64_t occupants,
    bool lifeSupport, std::uint32_t hours, PriorityClass priority)
{
	using Jettison::Math::MulDiv;
	using Jettison::Math::Round;
	const ClassFees *pClass = Find(fees, padClass);
	if (pClass == nullptr)
		return std::nullopt;

	// Each part, and each sum, held within the ledger's credits.
	const auto sum = [](std::int64_t a, std::optional<std::int64_t> b) -> std::optional<std::int64_t>
	{
		if (!b || *b < 0 || *b > Core::kMaxCredits || a > Core::kMaxCredits - *b)
			return std::nullopt;
		return a + *b;
	};
	const std::optional<std::int64_t> perHour =
	    sum(pClass->berthPerHour,
	        lifeSupport ? MulDiv(fees.berthPerOccupantHour, occupants, 1, Round::Down) : 0);
	if (!perHour)
		return std::nullopt;
	const std::optional<std::int64_t> standard =
	    sum(pClass->docking, MulDiv(*perHour, hours, 1, Round::Down));
	if (!standard)
		return std::nullopt;
	const std::optional<std::int64_t> premium =
	    priority == PriorityClass::Priority ? MulDiv(*standard, priorityBps, Core::kWholeBps, Round::Up)
	                                        : std::optional<std::int64_t>{0};
	const std::optional<std::int64_t> docking = sum(pClass->docking, premium);
	const std::optional<std::int64_t> cap = sum(*standard, premium);
	if (!docking || !cap)
		return std::nullopt;
	return BookingPrice{*docking, *perHour, *cap};
}


std::int64_t ShareOf(std::int64_t whole, std::size_t count, std::size_t at)
{
	if (count == 0)
		return 0;
	const auto parts = static_cast<std::int64_t>(count);
	return whole / parts + (at == 0 ? whole % parts : 0);
}


std::int64_t Share(std::int64_t whole, std::uint64_t n, std::uint64_t t)
{
	if (n >= t || whole <= 0)
		return n >= t ? whole : 0;
	return Jettison::Math::MulDiv(
	           whole, static_cast<std::int64_t>(n), static_cast<std::int64_t>(t),
	           Jettison::Math::Round::Up)
	    .value();
}


void LeaveLot(Job &job, std::string_view itemId, std::uint64_t totes)
{
	if (job.totes == 0 || job.itemId != itemId || totes == 0)
		return;
	const std::uint64_t left = std::min(totes, job.totes);
	job.cost -= Share(job.cost, left, job.totes);
	job.charges -= Share(job.charges, left, job.totes);
	job.totes -= left;
	if (job.totes == 0)
		job = Job{};
}


void ReconcileLot(Job &job, const Cargo &cargo)
{
	const auto lot = std::ranges::find(cargo.lots, job.itemId, &Lot::itemId);
	const std::uint64_t sealed = lot == cargo.lots.end() ? 0 : lot->totes;
	if (job.totes > sealed)
		LeaveLot(job, std::string{job.itemId}, job.totes - sealed);
}


std::optional<std::string> Broken(const Arrears &arrears)
{
	if (arrears.owed <= 0)
		return "a ship's arrears are not above 0";
	if (arrears.carry < 0 || arrears.carry >= kRateYear)
		return "a ship's arrears carry a part of a credit outside [0, 1)";
	return std::nullopt;
}


void Accrue(std::int64_t &owed, std::int64_t &carry, int rateBps)
{
	const std::int64_t part = owed % kRateYear * rateBps + carry;
	const std::int64_t interest = owed / kRateYear * rateBps + part / kRateYear;
	owed = Jettison::Math::SaturatingAdd(owed, interest);
	carry = part % kRateYear;
}


std::int64_t Owed(const Borrowing &borrowing)
{
	std::int64_t owed = 0;
	for (const CreditLine &line : borrowing.lines)
		owed = Jettison::Math::SaturatingAdd(owed, line.owed);
	return owed;
}


void Repaid(CreditLine &line, std::int64_t credits)
{
	line.owed -= credits;
	if (line.owed == 0)
		line = {.companyId = std::move(line.companyId), .limit = line.limit, .rateBps = line.rateBps};
}


void Tidy(entt::registry &registry, entt::entity region)
{
	Borrowing &borrowing = registry.get<Borrowing>(region);
	std::erase_if(
	    borrowing.lines, [](const CreditLine &line) { return line.limit == 0 && line.owed == 0; });
	if (Owed(borrowing) == 0)
		borrowing.taxCarry = 0;
	if (borrowing.lines.empty())
		registry.remove<Borrowing>(region);
}


std::optional<std::string> Broken(const Borrowing &borrowing)
{
	if (borrowing.lines.empty() || borrowing.lines.size() > kMostCreditLines)
		return "a region borrows from no company, or from more than may lend it";
	if (borrowing.taxCarry < 0 || borrowing.taxCarry >= Core::kWholeBps)
		return "a region's debts carry a part of a credit of its tax outside [0, 1)";
	for (auto line = borrowing.lines.begin(); line != borrowing.lines.end(); ++line)
	{
		if (line->limit < 0 || line->rateBps < 0 || line->owed < 0 || line->most < 0 ||
		    line->carry < 0 || line->carry >= kRateYear)
			return "a region's credit has a limit, rate or debt below 0, or carries a part of a credit "
			       "outside [0, 1)";
		if (line->owed == 0 && (line->limit == 0 || line->carry != 0 || line->since != 0 ||
		                        line->most != 0 || line->defaulted))
			return "a region's credit is withdrawn, or in default, with nothing owed";
		if (std::any_of(
		        borrowing.lines.begin(), line,
		        [&](const CreditLine &earlier) { return earlier.companyId == line->companyId; }))
			return "a company lends a region twice";
	}
	return std::nullopt;
}


std::optional<std::string> Broken(const Fines &fines)
{
	if (fines.overrideBps < 0)
		return "a region's fine is less than nothing";
	if (fines.pardons.size() > kMostPardons)
		return "a region remembers more forgiven fines than it keeps";
	for (const Pardon &pardon : fines.pardons)
		if (pardon.credits <= 0)
			return "a fine forgiven is not above 0";
	return std::nullopt;
}


std::optional<std::string> Broken(const Debts &debts)
{
	for (auto debt = debts.debts.begin(); debt != debts.debts.end(); ++debt)
	{
		if (debt->kind != Kind::VenueAccount && debt->kind != Kind::PublicAccount)
			return "a fine is owed to neither a venue nor a region";
		if (debt->owed <= 0 || debt->carry < 0 || debt->carry >= kRateYear)
			return "a fine owed is not above 0, or carries a part of a credit outside [0, 1)";
		if (std::any_of(
		        debts.debts.begin(), debt, [&](const Debt &earlier)
		        { return earlier.kind == debt->kind && earlier.id == debt->id; }))
			return "fines are owed to one account twice";
	}
	return std::nullopt;
}


std::optional<std::string> Broken(const Policy &policy)
{
	if (policy.targetProfit < 0 || policy.lossAllowance < 0 || policy.influence < 0)
		return "a policy's target, allowance or influence is below 0";
	if (policy.thrustBps > kFullThrustBps)
		return "a policy's thrust is past full";
	return std::nullopt;
}


std::optional<std::string> Broken(const StandingRoute &route)
{
	const std::vector<RouteStop> &stops = route.stops;
	if (stops.size() < 2 || stops.size() > kMostRouteStops)
		return std::format("a standing route's stops are not 2 to {}", kMostRouteStops);
	if (std::ranges::all_of(
	        stops, [&](const RouteStop &stop) { return stop.venueId == stops.front().venueId; }))
		return "a standing route's stops are all at one venue";
	for (const RouteStop &stop : stops)
	{
		if (stop.venueId.empty() || stop.itemId.empty() || stop.price <= 0)
			return "a standing route's stop names no venue or item, or its price is not above 0";
		if (stop.side == Side::Buy ? stop.totes == 0 || stop.totes > Core::kMaxWarehouseTotes
		                           : stop.totes != 0)
			return "a standing route buys no totes or more than a warehouse, or sells a number of them";
	}
	if (route.next >= stops.size() || route.idle > stops.size())
		return "a standing route is past its stops";
	return std::nullopt;
}


std::optional<std::string> Broken(const Scouted &scouted)
{
	for (auto each = scouted.venues.begin(); each != scouted.venues.end(); ++each)
		if (each->venueId.empty() ||
		    (each != scouted.venues.begin() && std::prev(each)->venueId >= each->venueId))
			return "a company's scouted markets are not each of one venue, in name order";
	return std::nullopt;
}


std::optional<std::string> Broken(const Development &development)
{
	if (development.limit < 0)
		return "a development policy's limit is below 0";
	return std::nullopt;
}


std::optional<std::string> Broken(const Job &job)
{
	if (job.cost < 0 || job.charges < 0 || job.allowanceSpent < 0)
		return "a job's lot costs, is charged or has spent less than nothing";
	if (job.totes == 0 &&
	    (job.cost != 0 || job.charges != 0 || job.allowanceSpent != 0 || job.cutLosses))
		return "a job with no lot has its cost, charges or allowance";
	if ((job.phase == Phase::Blocked) != (job.blockage != Blockage::None))
		return "a job is blocked with no reason, or has one and is not blocked";
	const bool buying = job.phase == Phase::ToSource || job.phase == Phase::Buying;
	const bool selling = job.phase == Phase::ToDestination || job.phase == Phase::Selling;
	if ((buying || selling) && (job.itemId.empty() || job.destinationId.empty()))
		return "a job under way names no item or destination";
	if (buying && (job.sourceId.empty() || job.totes != 0))
		return "a job buying names no source or already has its lot";
	if (selling && job.totes == 0)
		return "a job selling has no lot";
	if (job.totes > 0 && job.itemId.empty())
		return "a job's lot names no item";
	if ((job.phase == Phase::ToStop || job.phase == Phase::Scouting) &&
	    (job.destinationId.empty() || job.totes != 0))
		return "a job flying with no lot has one, or names no destination";
	if (!std::isfinite(job.oxygenKilograms) || !std::isfinite(job.cartridgeDays) ||
	    job.oxygenKilograms < 0.0 || job.cartridgeDays < 0.0 ||
	    (job.totes == 0 && (job.oxygenKilograms != 0.0 || job.cartridgeDays != 0.0)))
		return "a job's life support drawn is below 0, not finite, or of no lot";
	if (job.thrustBps == 0 || job.thrustBps > kFullThrustBps)
		return "a job's thrust is not above 0 or is past full";
	if (!std::isfinite(job.reactionMassKilograms) || !std::isfinite(job.pelletKilograms) ||
	    job.reactionMassKilograms < 0.0 || job.pelletKilograms < 0.0 ||
	    (job.totes == 0 && (job.reactionMassKilograms != 0.0 || job.pelletKilograms != 0.0)))
		return "a job's fuel burned is below 0, not finite, or of no lot";
	return std::nullopt;
}


std::optional<std::string> Broken(const Paid &paid)
{
	for (auto each = paid.prices.begin(); each != paid.prices.end(); ++each)
	{
		if (each->itemId.empty() || each->price <= 0)
			return "a company's last price is of no item or not above 0";
		if (each != paid.prices.begin() && std::prev(each)->itemId >= each->itemId)
			return "a company's last prices are not each of one item, in name order";
	}
	return std::nullopt;
}


const PaidPrice *Find(const Paid &paid, std::string_view itemId)
{
	return Jettison::Core::FindSorted(paid.prices, itemId, &PaidPrice::itemId);
}


std::optional<std::string> Broken(const Knowledge &knowledge)
{
	for (auto each = knowledge.skills.begin(); each != knowledge.skills.end(); ++each)
		if (each->skillId.empty() || each->rank < 1 || !std::isfinite(each->kept) || each->kept < 0.0 ||
		    each->kept > 1.0 ||
		    (each != knowledge.skills.begin() && std::prev(each)->skillId >= each->skillId))
			return "a region's skills are not each named once, in name order, at a rank from 1 "
			       "kept up from 0 to 1";
	for (auto each = knowledge.recipes.begin(); each != knowledge.recipes.end(); ++each)
		if (each->empty() || (each != knowledge.recipes.begin() && *std::prev(each) >= *each))
			return "a region's recipes are not each named once, in name order";
	return std::nullopt;
}


const SkillRank *Find(const Knowledge &knowledge, std::string_view skillId)
{
	return Jettison::Core::FindSorted(knowledge.skills, skillId, &SkillRank::skillId);
}


int RankOf(const Knowledge &knowledge, std::string_view skillId)
{
	const SkillRank *pSkill = Find(knowledge, skillId);
	return pSkill == nullptr ? 0 : pSkill->rank;
}


std::optional<std::string> Broken(const Facilities &facilities)
{
	for (auto each = facilities.facilities.begin(); each != facilities.facilities.end(); ++each)
		if (each->facilityId.empty() ||
		    (each != facilities.facilities.begin() && std::prev(each)->facilityId >= each->facilityId))
			return "a region's facilities are not each named once, in name order";
	return std::nullopt;
}


std::optional<std::string> Broken(const Grid &grid)
{
	const auto megawatts = [](double value) { return std::isfinite(value) && value >= 0.0; };
	const auto share = [](double value) { return value >= 0.0 && value <= 1.0; };
	if (!megawatts(grid.capacity) || !megawatts(grid.made) || !megawatts(grid.drawn) ||
	    !share(grid.households) || !share(grid.industry) || !share(grid.dataCentres))
		return "a region's power is below 0, or serves a share outside 0 to 1";
	return std::nullopt;
}


std::optional<std::string> Broken(const Compute &compute)
{
	const auto exaflops = [](double value) { return std::isfinite(value) && value >= 0.0; };
	const auto share = [](double value) { return value >= 0.0 && value <= 1.0; };
	if (!exaflops(compute.capacity) || !exaflops(compute.made) || !exaflops(compute.wanted) ||
	    !share(compute.capability))
		return "a region's compute is below 0, or its AI capability outside 0 to 1";
	return std::nullopt;
}


std::optional<std::string> Broken(const Project &project)
{
	if (project.regionId.empty() || project.projectId.empty())
		return "a project names no region or no project";
	if (project.phase == ProjectPhase::Tendering && project.worked != 0)
		return "a project is worked before its inputs are consumed";
	if (Unhaulable(project.store))
		return "a project's goods on the ground are none, too many or out of order";
	return std::nullopt;
}


namespace
{
// What a tender and a freight, named by their kind, are held to alike: their terms, and the steps and
// award of their state, the winner's company among them.
template <typename Contract>
std::optional<std::string> BrokenLife(
    const Contract &contract, const std::string &winner, std::string_view kind)
{
	if (contract.totes == 0 || contract.totes > Core::kMaxWarehouseTotes || contract.budget <= 0 ||
	    contract.deliveryDays == 0)
		return std::format(
		    "a {}'s totes, budget or delivery window is not above 0, or its totes past a warehouse's",
		    kind);
	if (contract.bidClose <= contract.published)
		return std::format("a {}'s bids close before it is published", kind);
	const bool closed = contract.state != TenderState::Open && contract.state != TenderState::Awarded;
	if (closed == (contract.closed == 0) || (closed && contract.closed < contract.published))
		return std::format("a {} closes before it is published, or is open with a close", kind);

	// Awarded, or its contract ended: the award is posted for the record.
	const bool awarded = contract.state == TenderState::Awarded ||
	                     contract.state == TenderState::Fulfilled ||
	                     contract.state == TenderState::Defaulted;
	if (awarded != (contract.award == Award::Lowest || contract.award == Award::PastUnbonded) ||
	    (contract.state == TenderState::Unawarded) !=
	        (contract.award == Award::NoBids || contract.award == Award::Unbonded))
		return std::format("a {}'s award is not its state's", kind);
	if (awarded ? winner.empty() || contract.price < 1 || contract.price > contract.budget ||
	                  contract.bond < 0 || contract.deliveryClose <= contract.bidClose
	            : !winner.empty() || contract.price != 0 || contract.bond != 0 ||
	                  contract.deliveryClose != 0)
		return std::format(
		    "a {}'s award names no company, a price past its budget or a bond below 0, or one not "
		    "awarded names one",
		    kind);
	if (contract.delivered > (awarded ? contract.totes : 0) ||
	    (contract.state == TenderState::Fulfilled) != (awarded && contract.delivered == contract.totes))
		return std::format(
		    "a {} is delivered more than its totes or before its award, or is fulfilled other than "
		    "when "
		    "every tote is delivered",
		    kind);
	return std::nullopt;
}
} // namespace


std::optional<std::string> Broken(const Tender &tender)
{
	if (tender.regionId.empty() || tender.itemId.empty() || tender.venueId.empty() ||
	    tender.projectId.empty() == tender.needId.empty())
		return "a tender names no region, item or venue, or not one of a project and a need";
	return BrokenLife(tender, tender.companyId, "tender");
}


namespace
{
std::int64_t PaidFor(std::int64_t price, std::uint64_t delivered, std::uint64_t totes)
{
	if (totes == 0)
		return 0;
	return Jettison::Math::MulDiv(
	           price, static_cast<std::int64_t>(delivered), static_cast<std::int64_t>(totes),
	           Jettison::Math::Round::HalfUp)
	    .value();
}
} // namespace


std::int64_t Owed(const Tender &tender)
{
	return PaidFor(tender.price, tender.delivered, tender.totes);
}


std::int64_t Owed(const Freight &freight)
{
	return PaidFor(freight.price, freight.delivered, freight.totes);
}


std::vector<Lot> FreightAboard(const entt::registry &registry, std::string_view shipId)
{
	std::map<std::string_view, std::uint64_t> totes;
	for (const auto [entity, freight] : registry.view<const Freight>().each())
		if (freight.state == TenderState::Awarded && freight.shipId == shipId && freight.Aboard() > 0)
			totes[freight.itemId] += freight.Aboard();
	std::vector<Lot> lots;
	lots.reserve(totes.size());
	for (const auto &[itemId, held] : totes)
		lots.push_back({std::string{itemId}, held});
	return lots;
}


std::optional<std::string> Broken(const Freight &freight)
{
	if (freight.companyId.empty() || freight.itemId.empty() || freight.originId.empty() ||
	    freight.destinationId.empty() || freight.originId == freight.destinationId)
		return "a freight names no company or item, or an origin that is not another venue than its "
		       "destination";
	if (std::optional<std::string> problem = BrokenLife(freight, freight.carrierId, "freight"))
		return problem;
	if (freight.collected > freight.totes || freight.delivered > freight.collected ||
	    freight.raided > freight.collected - freight.delivered ||
	    freight.shipId.empty() != (freight.collected == 0) ||
	    (freight.collected > 0 && freight.carrierId.empty()))
		return "a freight is collected more than its totes or before its award, delivered or raided "
		       "more "
		       "than collected, or names a ship before a collection";
	return std::nullopt;
}


std::optional<std::string> Broken(const Insurance &insurance)
{
	if (insurance.premium < 0 || insurance.claim < 0 ||
	    std::ranges::any_of(
	        insurance.cover, [](const CoveredLot &lot)
	        { return lot.itemId.empty() || lot.totes == 0 || lot.value < 0; }))
		return "an insurance covers no item or totes, or a value, premium or claim below 0";
	return std::nullopt;
}


std::optional<std::string> Broken(const Warrant &warrant)
{
	if (warrant.holderId.empty() || warrant.venueId.empty() || warrant.itemId.empty() ||
	    warrant.totes == 0 || warrant.totes > Core::kMaxWarehouseTotes || warrant.price < 0 ||
	    warrant.price > Core::kMaxCredits)
		return "a warehouse receipt names no holder, venue or item, holds no totes or more than a "
		       "warehouse, or asks a price below 0 or past an account's";
	return std::nullopt;
}


std::optional<std::string> Broken(const Forward &forward)
{
	if ((forward.sellerId.empty() && forward.buyerId.empty()) || forward.sellerId == forward.buyerId ||
	    forward.venueId.empty() || forward.itemId.empty() || forward.totes == 0 ||
	    forward.totes > Core::kMaxWarehouseTotes || forward.price < 1 ||
	    forward.price > Core::kMaxCredits || forward.margin < 1 || forward.margin > forward.price)
		return "a forward contract names neither side or one company as both, no venue or item, holds "
		       "no "
		       "totes or more than a warehouse, or a price or margin below 1 or past its price's";
	return std::nullopt;
}


std::optional<std::string> Broken(const Auction &auction)
{
	if (auction.debtorId.empty() || auction.venueId.empty() || auction.itemId.empty() ||
	    auction.totes == 0 || auction.totes > Core::kMaxWarehouseTotes || auction.owed < 0 ||
	    auction.owed > Core::kMaxCredits || auction.bidderId.empty() != (auction.bid == 0) ||
	    auction.bid < 0 || auction.bid > Core::kMaxCredits || auction.least <= auction.bid)
		return "an auction names no debtor, venue or item, holds no totes or more than a warehouse, "
		       "owes credits out of range, or has a bid with no bidder, or one not under the least "
		       "next";
	return std::nullopt;
}


std::optional<std::string> Broken(const Loan &loan)
{
	if (loan.borrowerId.empty() || loan.warrantId.empty() || loan.lenderId == loan.borrowerId ||
	    loan.principal < 1 || loan.interest < 0 || loan.principal > Core::kMaxCredits - loan.interest ||
	    loan.days == 0 || loan.lenderId.empty() != (loan.dueStep == 0))
		return "a loan names no borrower or receipt or its borrower as its lender, has a principal "
		       "below "
		       "1, an interest below 0 or both past an account's, no days, or is due and not lent";
	return std::nullopt;
}


std::optional<std::string> Broken(const Bid &bid)
{
	if (bid.tenderId.empty() || bid.companyId.empty() || bid.total < 1 || bid.revision == 0)
		return "a bid names no tender or company, or has a total below a credit or no revision";
	if (bid.influence < 0)
		return "a bid's influence is below 0";
	return std::nullopt;
}


std::string BidId(std::string_view tenderId, std::string_view companyId)
{
	return std::format("{}/{}", tenderId, companyId);
}


std::string ProjectId(std::string_view regionId, std::string_view projectId)
{
	return std::format("{}:{}", regionId, projectId);
}


void RegisterTypes()
{
	static const bool registered = []
	{
		Content::RegisterTypes();
		using namespace Jettison::Reflect;
		constexpr Attribute kSaved = Attribute::Saved;

		RegisterEnum<Kind>("Manifest.World.Kind")
		    .Value<Kind::Principal>("Principal")
		    .Value<Kind::Company>("Company")
		    .Value<Kind::Organisation>("Organisation")
		    .Value<Kind::Region>("Region")
		    .Value<Kind::CompanyAccount>("CompanyAccount")
		    .Value<Kind::PublicAccount>("PublicAccount")
		    .Value<Kind::HouseholdAccount>("HouseholdAccount")
		    .Value<Kind::Ship>("Ship")
		    .Value<Kind::Broker>("Broker")
		    .Value<Kind::BrokerAccount>("BrokerAccount")
		    .Value<Kind::VenueAccount>("VenueAccount")
		    .Value<Kind::Order>("Order")
		    .Value<Kind::Employer>("Employer")
		    .Value<Kind::EmployerAccount>("EmployerAccount")
		    .Value<Kind::Household>("Household")
		    .Value<Kind::Market>("Market")
		    .Value<Kind::Project>("Project")
		    .Value<Kind::Tender>("Tender")
		    .Value<Kind::TenderAccount>("TenderAccount")
		    .Value<Kind::Bid>("Bid")
		    .Value<Kind::BondAccount>("BondAccount")
		    .Value<Kind::Concession>("Concession")
		    .Value<Kind::Extraction>("Extraction")
		    .Value<Kind::Clock>("Clock")
		    .Value<Kind::Colony>("Colony")
		    .Value<Kind::Expedition>("Expedition")
		    .Value<Kind::Freight>("Freight")
		    .Value<Kind::Warrant>("Warrant")
		    .Value<Kind::Forward>("Forward")
		    .Value<Kind::Auction>("Auction")
		    .Value<Kind::Loan>("Loan")
		    .Value<Kind::InsurerAccount>("InsurerAccount")
		    .Value<Kind::Party>("Party")
		    .ExpectCount(kKindCount);
		RegisterType<Identity>("Manifest.World.Identity")
		    .Field<&Identity::kind>("kind", kSaved)
		    .Field<&Identity::id>("id", kSaved);
		RegisterType<Principal>("Manifest.World.Principal")
		    .Field<&Principal::displayName>("displayName", kSaved)
		    .Field<&Principal::npc>("npc", kSaved);
		RegisterType<Company>("Manifest.World.Company")
		    .Field<&Company::principalId>("principalId", kSaved)
		    .Field<&Company::displayName>("displayName", kSaved);
		RegisterType<Organisation>("Manifest.World.Organisation")
		    .Field<&Organisation::kind>("kind", kSaved)
		    .Field<&Organisation::displayName>("displayName", kSaved)
		    .Field<&Organisation::principalId>("principalId", kSaved);
		RegisterType<Region>("Manifest.World.Region")
		    .Field<&Region::planetId>("planetId", kSaved)
		    .Field<&Region::civilisationId>("civilisationId", kSaved)
		    .Field<&Region::governorId>("governorId", kSaved)
		    .Field<&Region::population>("population", kSaved)
		    .Field<&Region::health>("health", kSaved)
		    .Field<&Region::happiness>("happiness", kSaved)
		    .Field<&Region::wageTaxBps>("wageTaxBps", kSaved)
		    .Field<&Region::minimumWageBps>("minimumWageBps", kSaved)
		    .Field<&Region::quotaBps>("quotaBps", kSaved)
		    .Field<&Region::fatigue>("fatigue", kSaved)
		    .Field<&Region::basicIncomeOn>("basicIncomeOn", kSaved)
		    .Field<&Region::basicIncome>("basicIncome", kSaved)
		    .Field<&Region::corruption>("corruption", kSaved);
		RegisterType<GateFare>("Manifest.World.GateFare")
		    .Field<&GateFare::gateId>("gateId", kSaved)
		    .Field<&GateFare::operatorId>("operatorId", kSaved)
		    .Field<&GateFare::moongate>("moongate", kSaved)
		    .Field<&GateFare::scaleBps>("scaleBps", kSaved)
		    .Field<&GateFare::companyId>("companyId", kSaved);
		RegisterType<HelmLease>("Manifest.World.HelmLease").Field<&HelmLease::endsAt>("endsAt", kSaved);
		RegisterType<Damage>("Manifest.World.Damage").Field<&Damage::bill>("bill", kSaved);
		RegisterType<HardContact>("Manifest.World.HardContact")
		    .Field<&HardContact::step>("step", kSaved)
		    .Field<&HardContact::speed>("speed", kSaved)
		    .Field<&HardContact::bill>("bill", kSaved);
		RegisterType<Account>("Manifest.World.Account").Field<&Account::balance>("balance", kSaved);
		RegisterType<Ship>("Manifest.World.Ship")
		    .Field<&Ship::companyId>("companyId", kSaved)
		    .Field<&Ship::hullId>("hullId", kSaved)
		    .Field<&Ship::dockedAt>("dockedAt", kSaved)
		    .Field<&Ship::displayName>("displayName", kSaved)
		    .Field<&Ship::nameLocked>("nameLocked", kSaved);
		RegisterEnum<Leg>("Manifest.World.Leg")
		    .Value<Leg::Departing>("Departing")
		    .Value<Leg::Clearing>("Clearing")
		    .Value<Leg::Cruising>("Cruising")
		    .Value<Leg::Transiting>("Transiting")
		    .Value<Leg::Arriving>("Arriving")
		    .Value<Leg::Arrived>("Arrived")
		    .Value<Leg::Failed>("Failed")
		    .ExpectCount(kLegCount);
		RegisterEnum<Failure>("Manifest.World.Failure")
		    .Value<Failure::None>("None")
		    .Value<Failure::DepartureRefused>("DepartureRefused")
		    .Value<Failure::CruiseRefused>("CruiseRefused")
		    .Value<Failure::PadRefused>("PadRefused")
		    .Value<Failure::PadLost>("PadLost")
		    .Value<Failure::GateRefused>("GateRefused")
		    .Value<Failure::DepartureStalled>("DepartureStalled")
		    .Value<Failure::Denied>("Denied")
		    .Value<Failure::QueueTimeout>("QueueTimeout")
		    .Value<Failure::GateLeft>("GateLeft")
		    .ExpectCount(kFailureCount);
		RegisterType<Fuel>("Manifest.World.Fuel")
		    .Field<&Fuel::reactionMass>("reactionMass", kSaved)
		    .Field<&Fuel::pellets>("pellets", kSaved);
		RegisterType<Licences>("Manifest.World.Licences")
		    .Field<&Licences::polities>("polities", kSaved);
		RegisterType<Claims>("Manifest.World.Claims").Field<&Claims::grants>("grants", kSaved);
		RegisterType<Customs>("Manifest.World.Customs")
		    .Field<&Customs::searched>("searched", kSaved)
		    .Field<&Customs::taken>("taken", kSaved)
		    .Field<&Customs::fine>("fine", kSaved);
		RegisterType<Journey>("Manifest.World.Journey")
		    .Field<&Journey::venueId>("venueId", kSaved)
		    .Field<&Journey::leg>("leg", kSaved)
		    .Field<&Journey::failure>("failure", kSaved)
		    .Field<&Journey::started>("started", kSaved)
		    .Field<&Journey::paid>("paid", kSaved)
		    .Field<&Journey::override>("override", kSaved)
		    .Field<&Journey::fine>("fine", kSaved)
		    .Field<&Journey::docking>("docking", kSaved)
		    .Field<&Journey::dockingPaid>("dockingPaid", kSaved)
		    .Field<&Journey::gate>("gate", kSaved)
		    .Field<&Journey::route>("route", kSaved)
		    .Field<&Journey::raided>("raided", kSaved)
		    .Field<&Journey::customs>("customs", kSaved)
		    .Field<&Journey::rescueFee>("rescueFee", kSaved)
		    .Field<&Journey::alighted>("alighted", kSaved)
		    .Field<&Journey::fares>("fares", kSaved);
		RegisterType<Holding>("Manifest.World.Holding")
		    .Field<&Holding::venueId>("venueId", kSaved)
		    .Field<&Holding::itemId>("itemId", kSaved)
		    .Field<&Holding::available>("available", kSaved)
		    .Field<&Holding::reserved>("reserved", kSaved);
		RegisterType<Hauled>("Manifest.World.Hauled")
		    .Field<&Hauled::venueId>("venueId", kSaved)
		    .Field<&Hauled::itemId>("itemId", kSaved)
		    .Field<&Hauled::ground>("ground", kSaved)
		    .Field<&Hauled::moving>("moving", kSaved);
		RegisterType<Haulage>("Manifest.World.Haulage")
		    .Field<&Haulage::capacity>("capacity", kSaved)
		    .Field<&Haulage::up>("up", kSaved)
		    .Field<&Haulage::down>("down", kSaved)
		    .Field<&Haulage::waiting>("waiting", kSaved);
		RegisterType<Loose>("Manifest.World.Loose")
		    .Field<&Loose::venueId>("venueId", kSaved)
		    .Field<&Loose::itemId>("itemId", kSaved)
		    .Field<&Loose::quantity>("quantity", kSaved);
		RegisterType<Stock>("Manifest.World.Stock")
		    .Field<&Stock::holdings>("holdings", kSaved)
		    .Field<&Stock::loose>("loose", kSaved);
		RegisterType<Lot>("Manifest.World.Lot")
		    .Field<&Lot::itemId>("itemId", kSaved)
		    .Field<&Lot::totes>("totes", kSaved);
		RegisterType<Opened>("Manifest.World.Opened")
		    .Field<&Opened::itemId>("itemId", kSaved)
		    .Field<&Opened::quantity>("quantity", kSaved);
		RegisterType<Cargo>("Manifest.World.Cargo")
		    .Field<&Cargo::lots>("lots", kSaved)
		    .Field<&Cargo::opened>("opened", kSaved);
		RegisterType<Fitting>("Manifest.World.Fitting")
		    .Field<&Fitting::skillId>("skillId", kSaved)
		    .Field<&Fitting::tier>("tier", kSaved);
		RegisterType<Systems>("Manifest.World.Systems").Field<&Systems::fitted>("fitted", kSaved);
		RegisterType<LifeSupport>("Manifest.World.LifeSupport")
		    .Field<&LifeSupport::tanks>("tanks", kSaved)
		    .Field<&LifeSupport::cartridges>("cartridges", kSaved)
		    .Field<&LifeSupport::connectedTo>("connectedTo", kSaved)
		    .Field<&LifeSupport::servicedUntil>("servicedUntil", kSaved);
		RegisterEnum<Insure>("Manifest.World.Insure")
		    .Value<Insure::Never>("Never")
		    .Value<Insure::Once>("Once")
		    .Value<Insure::Always>("Always")
		    .ExpectCount(kInsureCount);
		RegisterType<CoveredLot>("Manifest.World.CoveredLot")
		    .Field<&CoveredLot::itemId>("itemId", kSaved)
		    .Field<&CoveredLot::totes>("totes", kSaved)
		    .Field<&CoveredLot::value>("value", kSaved);
		RegisterType<Insurance>("Manifest.World.Insurance")
		    .Field<&Insurance::when>("when", kSaved)
		    .Field<&Insurance::cover>("cover", kSaved)
		    .Field<&Insurance::premium>("premium", kSaved)
		    .Field<&Insurance::claim>("claim", kSaved);
		RegisterType<Refuel>("Manifest.World.Refuel").Field<&Refuel::enabled>("enabled", kSaved);
		RegisterType<Broker>("Manifest.World.Broker").Field<&Broker::operatorId>("operatorId", kSaved);
		RegisterEnum<Side>("Manifest.World.Side")
		    .Value<Side::Buy>("Buy")
		    .Value<Side::Sell>("Sell")
		    .ExpectCount(kSideCount);
		RegisterType<Order>("Manifest.World.Order")
		    .Field<&Order::ownerKind>("ownerKind", kSaved)
		    .Field<&Order::ownerId>("ownerId", kSaved)
		    .Field<&Order::venueId>("venueId", kSaved)
		    .Field<&Order::itemId>("itemId", kSaved)
		    .Field<&Order::side>("side", kSaved)
		    .Field<&Order::limit>("limit", kSaved)
		    .Field<&Order::totes>("totes", kSaved)
		    .Field<&Order::remaining>("remaining", kSaved)
		    .Field<&Order::escrow>("escrow", kSaved)
		    .Field<&Order::feeBps>("feeBps", kSaved)
		    .Field<&Order::sequence>("sequence", kSaved)
		    .Field<&Order::expiresStep>("expiresStep", kSaved)
		    .Field<&Order::request>("request", kSaved)
		    .Field<&Order::consigned>("consigned", kSaved);
		RegisterType<Batch>("Manifest.World.Batch")
		    .Field<&Batch::venueId>("venueId", kSaved)
		    .Field<&Batch::itemId>("itemId", kSaved)
		    .Field<&Batch::totes>("totes", kSaved)
		    .Field<&Batch::duration>("duration", kSaved)
		    .Field<&Batch::progress>("progress", kSaved)
		    .Field<&Batch::wages>("wages", kSaved)
		    .Field<&Batch::paid>("paid", kSaved);
		RegisterType<Production>("Manifest.World.Production")
		    .Field<&Production::batches>("batches", kSaved)
		    .Field<&Production::taxCarry>("taxCarry", kSaved)
		    .Field<&Production::opened>("opened", kSaved)
		    .Field<&Production::wageBps>("wageBps", kSaved)
		    .Field<&Production::strikeEndsStep>("strikeEndsStep", kSaved)
		    .Field<&Production::recentGains>("recentGains", kSaved)
		    .Field<&Production::recentWages>("recentWages", kSaved)
		    .Field<&Production::made>("made", kSaved)
		    .Field<&Production::store>("store", kSaved);
		RegisterType<Unmet>("Manifest.World.Unmet")
		    .Field<&Unmet::needId>("needId", kSaved)
		    .Field<&Unmet::quantity>("quantity", kSaved)
		    .Field<&Unmet::pressure>("pressure", kSaved);
		RegisterType<ClassHome>("Manifest.World.ClassHome")
		    .Field<&ClassHome::funds>("funds", kSaved)
		    .Field<&ClassHome::possessions>("possessions", kSaved)
		    .Field<&ClassHome::lately>("lately", kSaved)
		    .Field<&ClassHome::saved>("saved", kSaved);
		RegisterType<Pantry>("Manifest.World.Pantry")
		    .Field<&Pantry::opened>("opened", kSaved)
		    .Field<&Pantry::classes>("classes", kSaved)
		    .Field<&Pantry::unmet>("unmet", kSaved)
		    .Field<&Pantry::severity>("severity", kSaved)
		    .Field<&Pantry::shortIntervals>("shortIntervals", kSaved)
		    .Field<&Pantry::store>("store", kSaved);
		RegisterType<Sold>("Manifest.World.Sold")
		    .Field<&Sold::step>("step", kSaved)
		    .Field<&Sold::itemId>("itemId", kSaved)
		    .Field<&Sold::bought>("bought", kSaved)
		    .Field<&Sold::sold>("sold", kSaved);
		RegisterType<LastSale>("Manifest.World.LastSale")
		    .Field<&LastSale::itemId>("itemId", kSaved)
		    .Field<&LastSale::step>("step", kSaved)
		    .Field<&LastSale::price>("price", kSaved);
		RegisterType<Sales>("Manifest.World.Sales")
		    .Field<&Sales::recent>("recent", kSaved)
		    .Field<&Sales::last>("last", kSaved);
		RegisterEnum<CorruptionBand>("Manifest.World.CorruptionBand")
		    .Value<CorruptionBand::Clean>("Clean")
		    .Value<CorruptionBand::Low>("Low")
		    .Value<CorruptionBand::Moderate>("Moderate")
		    .Value<CorruptionBand::High>("High")
		    .Value<CorruptionBand::Rampant>("Rampant")
		    .ExpectCount(kCorruptionBandCount);
		RegisterEnum<Source>("Manifest.World.Source")
		    .Value<Source::Docked>("Docked")
		    .Value<Source::Published>("Published")
		    .Value<Source::Bought>("Bought")
		    .ExpectCount(kSourceCount);
		RegisterType<Level>("Manifest.World.Level")
		    .Field<&Level::price>("price", kSaved)
		    .Field<&Level::totes>("totes", kSaved);
		RegisterType<Line>("Manifest.World.Line")
		    .Field<&Line::itemId>("itemId", kSaved)
		    .Field<&Line::bids>("bids", kSaved)
		    .Field<&Line::asks>("asks", kSaved)
		    .Field<&Line::bought>("bought", kSaved)
		    .Field<&Line::sold>("sold", kSaved)
		    .Field<&Line::boughtDay>("boughtDay", kSaved)
		    .Field<&Line::soldDay>("soldDay", kSaved)
		    .Field<&Line::lastStep>("lastStep", kSaved)
		    .Field<&Line::lastPrice>("lastPrice", kSaved);
		RegisterType<Report>("Manifest.World.Report")
		    .Field<&Report::venueId>("venueId", kSaved)
		    .Field<&Report::source>("source", kSaved)
		    .Field<&Report::observed>("observed", kSaved)
		    .Field<&Report::since>("since", kSaved)
		    .Field<&Report::lines>("lines", kSaved)
		    .Field<&Report::system>("system", kSaved);
		RegisterType<BoughtReports>("Manifest.World.BoughtReports")
		    .Field<&BoughtReports::reports>("reports", kSaved);
		RegisterType<Reports>("Manifest.World.Reports")
		    .Field<&Reports::reports>("reports", kSaved)
		    .Field<&Reports::pending>("pending", kSaved)
		    .Field<&Reports::older>("older", kSaved)
		    .Field<&Reports::windowSteps>("windowSteps", kSaved);
		RegisterType<ClassFees>("Manifest.World.ClassFees")
		    .Field<&ClassFees::padClass>("padClass", kSaved)
		    .Field<&ClassFees::docking>("docking", kSaved)
		    .Field<&ClassFees::berthPerHour>("berthPerHour", kSaved);
		RegisterType<Fees>("Manifest.World.Fees")
		    .Field<&Fees::classes>("classes", kSaved)
		    .Field<&Fees::berthPerOccupantHour>("berthPerOccupantHour", kSaved)
		    .Field<&Fees::arrearsRateBps>("arrearsRateBps", kSaved)
		    .Field<&Fees::upgradeShareBps>("upgradeShareBps", kSaved)
		    .Field<&Fees::shipShareBps>("shipShareBps", kSaved)
		    .Field<&Fees::handlingBps>("handlingBps", kSaved)
		    .Field<&Fees::haulBps>("haulBps", kSaved);
		RegisterType<Pricing>("Manifest.World.Pricing").Field<&Pricing::levelBps>("levelBps", kSaved);
		RegisterType<Arrears>("Manifest.World.Arrears")
		    .Field<&Arrears::owed>("owed", kSaved)
		    .Field<&Arrears::carry>("carry", kSaved)
		    .Field<&Arrears::since>("since", kSaved);
		RegisterEnum<PriorityClass>("Manifest.World.PriorityClass")
		    .Value<PriorityClass::Standard>("Standard")
		    .Value<PriorityClass::Priority>("Priority")
		    .ExpectCount(kPriorityClassCount);
		RegisterEnum<BookingState>("Manifest.World.BookingState")
		    .Value<BookingState::Accepted>("Accepted")
		    .Value<BookingState::Visit>("Visit")
		    .Value<BookingState::Closed>("Closed")
		    .ExpectCount(kBookingStateCount);
		RegisterEnum<BookingOutcome>("Manifest.World.BookingOutcome")
		    .Value<BookingOutcome::None>("None")
		    .Value<BookingOutcome::Served>("Served")
		    .Value<BookingOutcome::Cancelled>("Cancelled")
		    .Value<BookingOutcome::Missed>("Missed")
		    .Value<BookingOutcome::Refused>("Refused")
		    .Value<BookingOutcome::TimedOut>("TimedOut")
		    .Value<BookingOutcome::Breached>("Breached")
		    .ExpectCount(kBookingOutcomeCount);
		RegisterType<Booking>("Manifest.World.Booking")
		    .Field<&Booking::venueId>("venueId", kSaved)
		    .Field<&Booking::companyId>("companyId", kSaved)
		    .Field<&Booking::state>("state", kSaved)
		    .Field<&Booking::outcome>("outcome", kSaved)
		    .Field<&Booking::priority>("priority", kSaved)
		    .Field<&Booking::lifeSupport>("lifeSupport", kSaved)
		    .Field<&Booking::revision>("revision", kSaved)
		    .Field<&Booking::accepted>("accepted", kSaved)
		    .Field<&Booking::arriveBy>("arriveBy", kSaved)
		    .Field<&Booking::queueSteps>("queueSteps", kSaved)
		    .Field<&Booking::queueBy>("queueBy", kSaved)
		    .Field<&Booking::hours>("hours", kSaved)
		    .Field<&Booking::served>("served", kSaved)
		    .Field<&Booking::docked>("docked", kSaved)
		    .Field<&Booking::docking>("docking", kSaved)
		    .Field<&Booking::perHour>("perHour", kSaved)
		    .Field<&Booking::cap>("cap", kSaved)
		    .Field<&Booking::taken>("taken", kSaved);
		RegisterType<Terms>("Manifest.World.Terms")
		    .Field<&Terms::revision>("revision", kSaved)
		    .Field<&Terms::priorityBps>("priorityBps", kSaved)
		    .Field<&Terms::denied>("denied", kSaved);
		RegisterEnum<PortPhase>("Manifest.World.PortPhase")
		    .Value<PortPhase::Gathering>("Gathering")
		    .Value<PortPhase::Working>("Working")
		    .Value<PortPhase::Built>("Built")
		    .ExpectCount(kPortPhaseCount);
		RegisterType<Construction>("Manifest.World.Construction")
		    .Field<&Construction::companyId>("companyId", kSaved)
		    .Field<&Construction::operatorId>("operatorId", kSaved)
		    .Field<&Construction::phase>("phase", kSaved)
		    .Field<&Construction::started>("started", kSaved)
		    .Field<&Construction::deadline>("deadline", kSaved)
		    .Field<&Construction::begun>("begun", kSaved)
		    .Field<&Construction::reserved>("reserved", kSaved);
		RegisterType<OperatingBid>("Manifest.World.OperatingBid")
		    .Field<&OperatingBid::companyId>("companyId", kSaved)
		    .Field<&OperatingBid::operatorId>("operatorId", kSaved)
		    .Field<&OperatingBid::shareBps>("shareBps", kSaved)
		    .Field<&OperatingBid::step>("step", kSaved)
		    .Field<&OperatingBid::order>("order", kSaved);
		RegisterType<Operation>("Manifest.World.Operation")
		    .Field<&Operation::bidClose>("bidClose", kSaved)
		    .Field<&Operation::bids>("bids", kSaved)
		    .Field<&Operation::companyId>("companyId", kSaved)
		    .Field<&Operation::shareBps>("shareBps", kSaved)
		    .Field<&Operation::security>("security", kSaved)
		    .Field<&Operation::awarded>("awarded", kSaved)
		    .Field<&Operation::termEnd>("termEnd", kSaved)
		    .Field<&Operation::due>("due", kSaved);
		RegisterType<RunningClock>("Manifest.World.RunningClock")
		    .Field<&RunningClock::milliseconds>("milliseconds", kSaved);
		RegisterType<Deposits>("Manifest.World.Deposits")
		    .Field<&Deposits::frontier>("frontier", kSaved)
		    .Field<&Deposits::termMilliseconds>("termMilliseconds", kSaved)
		    .Field<&Deposits::reserves>("reserves", kSaved)
		    .Field<&Deposits::kind>("kind", kSaved);
		RegisterType<Concession>("Manifest.World.Concession")
		    .Field<&Concession::id>("id", kSaved)
		    .Field<&Concession::planetId>("planetId", kSaved)
		    .Field<&Concession::regionId>("regionId", kSaved)
		    .Field<&Concession::companyId>("companyId", kSaved)
		    .Field<&Concession::scope>("scope", kSaved)
		    .Field<&Concession::termMilliseconds>("termMilliseconds", kSaved)
		    .Field<&Concession::grantedAt>("grantedAt", kSaved)
		    .Field<&Concession::remainingMilliseconds>("remainingMilliseconds", kSaved)
		    .Field<&Concession::revision>("revision", kSaved);
		RegisterEnum<ExtractionPhase>("Manifest.World.ExtractionPhase")
		    .Value<ExtractionPhase::Gathering>("Gathering")
		    .Value<ExtractionPhase::Working>("Working")
		    .Value<ExtractionPhase::Exhausted>("Exhausted")
		    .ExpectCount(kExtractionPhaseCount);
		RegisterType<Extraction>("Manifest.World.Extraction")
		    .Field<&Extraction::companyId>("companyId", kSaved)
		    .Field<&Extraction::regionId>("regionId", kSaved)
		    .Field<&Extraction::venueId>("venueId", kSaved)
		    .Field<&Extraction::phase>("phase", kSaved)
		    .Field<&Extraction::idle>("idle", kSaved)
		    .Field<&Extraction::surface>("surface", kSaved)
		    .Field<&Extraction::transit>("transit", kSaved)
		    .Field<&Extraction::extracted>("extracted", kSaved)
		    .Field<&Extraction::received>("received", kSaved)
		    .Field<&Extraction::robots>("robots", kSaved);
		RegisterEnum<ColonyPhase>("Manifest.World.ColonyPhase")
		    .Value<ColonyPhase::Gathering>("Gathering")
		    .Value<ColonyPhase::Founded>("Founded")
		    .Value<ColonyPhase::Failed>("Failed")
		    .Value<ColonyPhase::Lapsed>("Lapsed")
		    .ExpectCount(kColonyPhaseCount);
		RegisterType<Colony>("Manifest.World.Colony")
		    .Field<&Colony::companyId>("companyId", kSaved)
		    .Field<&Colony::regionId>("regionId", kSaved)
		    .Field<&Colony::displayName>("displayName", kSaved)
		    .Field<&Colony::phase>("phase", kSaved)
		    .Field<&Colony::unmet>("unmet", kSaved)
		    .Field<&Colony::terraformedDays>("terraformedDays", kSaved)
		    .Field<&Colony::deposit>("deposit", kSaved)
		    .Field<&Colony::deadline>("deadline", kSaved)
		    .Field<&Colony::shortDays>("shortDays", kSaved)
		    .Field<&Colony::portlessDays>("portlessDays", kSaved)
		    .Field<&Colony::people>("people", kSaved);
		RegisterType<Puppet>("Manifest.World.Puppet").Field<&Puppet::companyId>("companyId", kSaved);
		RegisterType<Acquired>("Manifest.World.Acquired")
		    .Field<&Acquired::companyId>("companyId", kSaved)
		    .Field<&Acquired::step>("step", kSaved);
		RegisterType<Lobbied>("Manifest.World.Lobbied")
		    .Field<&Lobbied::companyId>("companyId", kSaved)
		    .Field<&Lobbied::quotaBps>("quotaBps", kSaved)
		    .Field<&Lobbied::endsStep>("endsStep", kSaved);
		RegisterEnum<ExpeditionPhase>("Manifest.World.ExpeditionPhase")
		    .Value<ExpeditionPhase::Preparing>("Preparing")
		    .Value<ExpeditionPhase::Building>("Building")
		    .Value<ExpeditionPhase::Cancelled>("Cancelled")
		    .Value<ExpeditionPhase::InFlight>("InFlight")
		    .Value<ExpeditionPhase::Commissioning>("Commissioning")
		    .Value<ExpeditionPhase::Blocked>("Blocked")
		    .Value<ExpeditionPhase::Open>("Open")
		    .ExpectCount(kExpeditionPhaseCount);
		RegisterType<PairReturn>("Manifest.World.PairReturn")
		    .Field<&PairReturn::shipId>("shipId", kSaved)
		    .Field<&PairReturn::gateId>("gateId", kSaved)
		    .Field<&PairReturn::fee>("fee", kSaved)
		    .Field<&PairReturn::totes>("totes", kSaved);
		RegisterType<Expedition>("Manifest.World.Expedition")
		    .Field<&Expedition::companyId>("companyId", kSaved)
		    .Field<&Expedition::regionId>("regionId", kSaved)
		    .Field<&Expedition::venueId>("venueId", kSaved)
		    .Field<&Expedition::jumpPoint>("jumpPoint", kSaved)
		    .Field<&Expedition::targetSystemId>("targetSystemId", kSaved)
		    .Field<&Expedition::targetJumpPoint>("targetJumpPoint", kSaved)
		    .Field<&Expedition::phase>("phase", kSaved)
		    .Field<&Expedition::reserved>("reserved", kSaved)
		    .Field<&Expedition::begun>("begun", kSaved)
		    .Field<&Expedition::deadline>("deadline", kSaved)
		    .Field<&Expedition::lightYears>("lightYears", kSaved)
		    .Field<&Expedition::ftlMultiple>("ftlMultiple", kSaved)
		    .Field<&Expedition::pacing>("pacing", kSaved)
		    .Field<&Expedition::convention>("convention", kSaved)
		    .Field<&Expedition::launchedAt>("launchedAt", kSaved)
		    .Field<&Expedition::flightMilliseconds>("flightMilliseconds", kSaved)
		    .Field<&Expedition::commissioningMilliseconds>("commissioningMilliseconds", kSaved)
		    .Field<&Expedition::arrivedAt>("arrivedAt", kSaved)
		    .Field<&Expedition::banned>("banned", kSaved)
		    .Field<&Expedition::outageUntil>("outageUntil", kSaved)
		    .Field<&Expedition::returns>("returns", kSaved);
		RegisterType<Debt>("Manifest.World.Debt")
		    .Field<&Debt::kind>("kind", kSaved)
		    .Field<&Debt::id>("id", kSaved)
		    .Field<&Debt::organisationId>("organisationId", kSaved)
		    .Field<&Debt::owed>("owed", kSaved)
		    .Field<&Debt::carry>("carry", kSaved);
		RegisterType<Debts>("Manifest.World.Debts").Field<&Debts::debts>("debts", kSaved);
		RegisterType<Pardon>("Manifest.World.Pardon")
		    .Field<&Pardon::companyId>("companyId", kSaved)
		    .Field<&Pardon::credits>("credits", kSaved)
		    .Field<&Pardon::step>("step", kSaved);
		RegisterType<Fines>("Manifest.World.Fines")
		    .Field<&Fines::overrideBps>("overrideBps", kSaved)
		    .Field<&Fines::pardons>("pardons", kSaved);
		RegisterEnum<DevelopmentWait>("Manifest.World.DevelopmentWait")
		    .Value<DevelopmentWait::None>("None")
		    .Value<DevelopmentWait::SpendingLimit>("SpendingLimit")
		    .Value<DevelopmentWait::InsufficientFunds>("InsufficientFunds")
		    .ExpectCount(kDevelopmentWaitCount);
		RegisterType<Development>("Manifest.World.Development")
		    .Field<&Development::tender>("tender", kSaved)
		    .Field<&Development::limit>("limit", kSaved)
		    .Field<&Development::wait>("wait", kSaved);
		RegisterType<Policy>("Manifest.World.Policy")
		    .Field<&Policy::enabled>("enabled", kSaved)
		    .Field<&Policy::targetProfit>("targetProfit", kSaved)
		    .Field<&Policy::lossAllowance>("lossAllowance", kSaved)
		    .Field<&Policy::thrustBps>("thrustBps", kSaved)
		    .Field<&Policy::contracts>("contracts", kSaved)
		    .Field<&Policy::leastMarginBps>("leastMarginBps", kSaved)
		    .Field<&Policy::influence>("influence", kSaved)
		    .Field<&Policy::worldTrader>("worldTrader", kSaved)
		    .Field<&Policy::scouting>("scouting", kSaved)
		    .Field<&Policy::script>("script", kSaved);
		RegisterType<RouteStop>("Manifest.World.RouteStop")
		    .Field<&RouteStop::venueId>("venueId", kSaved)
		    .Field<&RouteStop::itemId>("itemId", kSaved)
		    .Field<&RouteStop::side>("side", kSaved)
		    .Field<&RouteStop::totes>("totes", kSaved)
		    .Field<&RouteStop::price>("price", kSaved);
		RegisterType<StandingRoute>("Manifest.World.StandingRoute")
		    .Field<&StandingRoute::stops>("stops", kSaved)
		    .Field<&StandingRoute::next>("next", kSaved)
		    .Field<&StandingRoute::idle>("idle", kSaved);
		RegisterType<ScoutedVenue>("Manifest.World.ScoutedVenue")
		    .Field<&ScoutedVenue::venueId>("venueId", kSaved)
		    .Field<&ScoutedVenue::step>("step", kSaved);
		RegisterType<Scouted>("Manifest.World.Scouted").Field<&Scouted::venues>("venues", kSaved);
		RegisterEnum<Phase>("Manifest.World.Phase")
		    .Value<Phase::Choosing>("Choosing")
		    .Value<Phase::ToSource>("ToSource")
		    .Value<Phase::Buying>("Buying")
		    .Value<Phase::ToDestination>("ToDestination")
		    .Value<Phase::Selling>("Selling")
		    .Value<Phase::Blocked>("Blocked")
		    .Value<Phase::ToStop>("ToStop")
		    .Value<Phase::Scouting>("Scouting")
		    .ExpectCount(kPhaseCount);
		RegisterEnum<Blockage>("Manifest.World.Blockage")
		    .Value<Blockage::None>("None")
		    .Value<Blockage::NoTrade>("NoTrade")
		    .Value<Blockage::JourneyFailed>("JourneyFailed")
		    .Value<Blockage::Refused>("Refused")
		    .Value<Blockage::NoWay>("NoWay")
		    .Value<Blockage::Contraband>("Contraband")
		    .Value<Blockage::NoFuel>("NoFuel")
		    .Value<Blockage::NoAir>("NoAir")
		    .Value<Blockage::NoFunds>("NoFunds")
		    .Value<Blockage::ScriptFailed>("ScriptFailed")
		    .ExpectCount(kBlockageCount);
		RegisterType<Job>("Manifest.World.Job")
		    .Field<&Job::phase>("phase", kSaved)
		    .Field<&Job::itemId>("itemId", kSaved)
		    .Field<&Job::sourceId>("sourceId", kSaved)
		    .Field<&Job::destinationId>("destinationId", kSaved)
		    .Field<&Job::totes>("totes", kSaved)
		    .Field<&Job::cost>("cost", kSaved)
		    .Field<&Job::charges>("charges", kSaved)
		    .Field<&Job::allowanceSpent>("allowanceSpent", kSaved)
		    .Field<&Job::cutLosses>("cutLosses", kSaved)
		    .Field<&Job::estimate>("estimate", kSaved)
		    .Field<&Job::blockage>("blockage", kSaved)
		    .Field<&Job::blockedSince>("blockedSince", kSaved)
		    .Field<&Job::retry>("retry", kSaved)
		    .Field<&Job::oxygenKilograms>("oxygenKilograms", kSaved)
		    .Field<&Job::cartridgeDays>("cartridgeDays", kSaved)
		    .Field<&Job::thrustBps>("thrustBps", kSaved)
		    .Field<&Job::reactionMassKilograms>("reactionMassKilograms", kSaved)
		    .Field<&Job::pelletKilograms>("pelletKilograms", kSaved)
		    .Field<&Job::tenderId>("tenderId", kSaved)
		    .Field<&Job::waitUntil>("waitUntil", kSaved);
		RegisterType<PaidPrice>("Manifest.World.PaidPrice")
		    .Field<&PaidPrice::itemId>("itemId", kSaved)
		    .Field<&PaidPrice::price>("price", kSaved);
		RegisterType<Paid>("Manifest.World.Paid").Field<&Paid::prices>("prices", kSaved);
		RegisterType<SkillRank>("Manifest.World.SkillRank")
		    .Field<&SkillRank::skillId>("skillId", kSaved)
		    .Field<&SkillRank::rank>("rank", kSaved)
		    .Field<&SkillRank::kept>("kept", kSaved);
		RegisterType<Knowledge>("Manifest.World.Knowledge")
		    .Field<&Knowledge::skills>("skills", kSaved)
		    .Field<&Knowledge::recipes>("recipes", kSaved);
		RegisterType<Facility>("Manifest.World.Facility")
		    .Field<&Facility::facilityId>("facilityId", kSaved)
		    .Field<&Facility::kind>("kind", kSaved)
		    .Field<&Facility::operational>("operational", kSaved);
		RegisterType<Facilities>("Manifest.World.Facilities")
		    .Field<&Facilities::facilities>("facilities", kSaved);
		RegisterType<Grid>("Manifest.World.Grid")
		    .Field<&Grid::capacity>("capacity", kSaved)
		    .Field<&Grid::made>("made", kSaved)
		    .Field<&Grid::drawn>("drawn", kSaved)
		    .Field<&Grid::households>("households", kSaved)
		    .Field<&Grid::industry>("industry", kSaved)
		    .Field<&Grid::dataCentres>("dataCentres", kSaved);
		RegisterType<Compute>("Manifest.World.Compute")
		    .Field<&Compute::capacity>("capacity", kSaved)
		    .Field<&Compute::made>("made", kSaved)
		    .Field<&Compute::wanted>("wanted", kSaved)
		    .Field<&Compute::capability>("capability", kSaved);
		RegisterEnum<ProjectPhase>("Manifest.World.ProjectPhase")
		    .Value<ProjectPhase::Tendering>("Tendering")
		    .Value<ProjectPhase::Working>("Working")
		    .Value<ProjectPhase::Paused>("Paused")
		    .Value<ProjectPhase::Done>("Done")
		    .Value<ProjectPhase::Queued>("Queued")
		    .Value<ProjectPhase::Cancelled>("Cancelled")
		    .ExpectCount(kProjectPhaseCount);
		RegisterType<Project>("Manifest.World.Project")
		    .Field<&Project::regionId>("regionId", kSaved)
		    .Field<&Project::projectId>("projectId", kSaved)
		    .Field<&Project::phase>("phase", kSaved)
		    .Field<&Project::worked>("worked", kSaved)
		    .Field<&Project::queued>("queued", kSaved)
		    .Field<&Project::store>("store", kSaved);
		RegisterEnum<Award>("Manifest.World.Award")
		    .Value<Award::None>("None")
		    .Value<Award::Lowest>("Lowest")
		    .Value<Award::PastUnbonded>("PastUnbonded")
		    .Value<Award::NoBids>("NoBids")
		    .Value<Award::Unbonded>("Unbonded")
		    .ExpectCount(kAwardCount);
		RegisterEnum<TenderState>("Manifest.World.TenderState")
		    .Value<TenderState::Open>("Open")
		    .Value<TenderState::Awarded>("Awarded")
		    .Value<TenderState::Cancelled>("Cancelled")
		    .Value<TenderState::Unawarded>("Unawarded")
		    .Value<TenderState::Fulfilled>("Fulfilled")
		    .Value<TenderState::Defaulted>("Defaulted")
		    .ExpectCount(kTenderStateCount);
		RegisterType<Tender>("Manifest.World.Tender")
		    .Field<&Tender::regionId>("regionId", kSaved)
		    .Field<&Tender::projectId>("projectId", kSaved)
		    .Field<&Tender::needId>("needId", kSaved)
		    .Field<&Tender::itemId>("itemId", kSaved)
		    .Field<&Tender::venueId>("venueId", kSaved)
		    .Field<&Tender::totes>("totes", kSaved)
		    .Field<&Tender::budget>("budget", kSaved)
		    .Field<&Tender::published>("published", kSaved)
		    .Field<&Tender::bidClose>("bidClose", kSaved)
		    .Field<&Tender::deliveryDays>("deliveryDays", kSaved)
		    .Field<&Tender::state>("state", kSaved)
		    .Field<&Tender::closed>("closed", kSaved)
		    .Field<&Tender::award>("award", kSaved)
		    .Field<&Tender::companyId>("companyId", kSaved)
		    .Field<&Tender::price>("price", kSaved)
		    .Field<&Tender::bond>("bond", kSaved)
		    .Field<&Tender::deliveryClose>("deliveryClose", kSaved)
		    .Field<&Tender::delivered>("delivered", kSaved);
		RegisterType<Freight>("Manifest.World.Freight")
		    .Field<&Freight::companyId>("companyId", kSaved)
		    .Field<&Freight::itemId>("itemId", kSaved)
		    .Field<&Freight::originId>("originId", kSaved)
		    .Field<&Freight::destinationId>("destinationId", kSaved)
		    .Field<&Freight::totes>("totes", kSaved)
		    .Field<&Freight::budget>("budget", kSaved)
		    .Field<&Freight::published>("published", kSaved)
		    .Field<&Freight::bidClose>("bidClose", kSaved)
		    .Field<&Freight::deliveryDays>("deliveryDays", kSaved)
		    .Field<&Freight::state>("state", kSaved)
		    .Field<&Freight::closed>("closed", kSaved)
		    .Field<&Freight::award>("award", kSaved)
		    .Field<&Freight::carrierId>("carrierId", kSaved)
		    .Field<&Freight::price>("price", kSaved)
		    .Field<&Freight::bond>("bond", kSaved)
		    .Field<&Freight::deliveryClose>("deliveryClose", kSaved)
		    .Field<&Freight::shipId>("shipId", kSaved)
		    .Field<&Freight::collected>("collected", kSaved)
		    .Field<&Freight::delivered>("delivered", kSaved)
		    .Field<&Freight::raided>("raided", kSaved);
		RegisterType<Warrant>("Manifest.World.Warrant")
		    .Field<&Warrant::holderId>("holderId", kSaved)
		    .Field<&Warrant::venueId>("venueId", kSaved)
		    .Field<&Warrant::itemId>("itemId", kSaved)
		    .Field<&Warrant::totes>("totes", kSaved)
		    .Field<&Warrant::price>("price", kSaved)
		    .Field<&Warrant::loanId>("loanId", kSaved);
		RegisterType<Forward>("Manifest.World.Forward")
		    .Field<&Forward::sellerId>("sellerId", kSaved)
		    .Field<&Forward::buyerId>("buyerId", kSaved)
		    .Field<&Forward::venueId>("venueId", kSaved)
		    .Field<&Forward::itemId>("itemId", kSaved)
		    .Field<&Forward::totes>("totes", kSaved)
		    .Field<&Forward::price>("price", kSaved)
		    .Field<&Forward::margin>("margin", kSaved)
		    .Field<&Forward::dueStep>("dueStep", kSaved);
		RegisterType<Auction>("Manifest.World.Auction")
		    .Field<&Auction::debtorId>("debtorId", kSaved)
		    .Field<&Auction::shipId>("shipId", kSaved)
		    .Field<&Auction::venueId>("venueId", kSaved)
		    .Field<&Auction::itemId>("itemId", kSaved)
		    .Field<&Auction::totes>("totes", kSaved)
		    .Field<&Auction::owed>("owed", kSaved)
		    .Field<&Auction::bidderId>("bidderId", kSaved)
		    .Field<&Auction::bid>("bid", kSaved)
		    .Field<&Auction::least>("least", kSaved)
		    .Field<&Auction::endStep>("endStep", kSaved);
		RegisterType<Loan>("Manifest.World.Loan")
		    .Field<&Loan::borrowerId>("borrowerId", kSaved)
		    .Field<&Loan::lenderId>("lenderId", kSaved)
		    .Field<&Loan::warrantId>("warrantId", kSaved)
		    .Field<&Loan::principal>("principal", kSaved)
		    .Field<&Loan::interest>("interest", kSaved)
		    .Field<&Loan::days>("days", kSaved)
		    .Field<&Loan::dueStep>("dueStep", kSaved);
		RegisterType<CreditLine>("Manifest.World.CreditLine")
		    .Field<&CreditLine::companyId>("companyId", kSaved)
		    .Field<&CreditLine::limit>("limit", kSaved)
		    .Field<&CreditLine::rateBps>("rateBps", kSaved)
		    .Field<&CreditLine::owed>("owed", kSaved)
		    .Field<&CreditLine::carry>("carry", kSaved)
		    .Field<&CreditLine::since>("since", kSaved)
		    .Field<&CreditLine::most>("most", kSaved)
		    .Field<&CreditLine::defaulted>("defaulted", kSaved);
		RegisterType<Borrowing>("Manifest.World.Borrowing")
		    .Field<&Borrowing::lines>("lines", kSaved)
		    .Field<&Borrowing::taxCarry>("taxCarry", kSaved);
		RegisterType<Bid>("Manifest.World.Bid")
		    .Field<&Bid::tenderId>("tenderId", kSaved)
		    .Field<&Bid::companyId>("companyId", kSaved)
		    .Field<&Bid::total>("total", kSaved)
		    .Field<&Bid::revision>("revision", kSaved)
		    .Field<&Bid::step>("step", kSaved)
		    .Field<&Bid::order>("order", kSaved)
		    .Field<&Bid::influence>("influence", kSaved);
		RegisterType<IdentityCounters>("Manifest.World.IdentityCounters")
		    .Field<&IdentityCounters::issued>("issued", kSaved);
		RegisterSocialTypes();
		RegisterCustomsTypes();
		RegisterPassengerTypes();
		return true;
	}();
	(void)registered;
}
} // namespace Manifest::World
