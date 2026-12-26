#include "ManifestConsole.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <format>
#include <limits>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <tuple>
#include <utility>

#include <jettison/core/Text.h>
#include <jettison/net/Protocol.h>
#include <jettison/reflect/Reflect.h>
#include <jettison/serialise/Archive.h>
#include <jettison/time/FixedStep.h>

#include <manifest/company/Company.h>
#include <manifest/host/Locations.h>
#include <manifest/host/Start.h>
#include <manifest/policy/Policy.h>
#include <manifest/procurement/Freight.h>
#include <manifest/procurement/Procurement.h>
#include <manifest/query/Query.h>
#include <manifest/remote/Keys.h>
#include <manifest/remote/Tokens.h>
#include <manifest/trade/Credit.h>
#include <manifest/trade/Trade.h>
#include <manifest/travel/Customs.h>
#include <manifest/travel/Passengers.h>
#include <manifest/travel/Travel.h>
#include <manifest/types/Pricing.h>
#include <manifest/world/State.h>

namespace Manifest::Tools
{
namespace sim = Manifest::Core;
using Jettison::Console::Console;

namespace
{
// The mode the development commands play.
constexpr std::string_view kGameMode = "manifest";

// What a view from the snapshot says while connected before the server has sent one.
constexpr std::string_view kNoSnapshot = "No snapshot yet: the server sends one after its next step.";


unsigned ParseCount(
    std::span<const std::string> arguments, std::size_t index, unsigned fallback, unsigned minimum,
    unsigned maximum)
{
	if (index >= arguments.size())
		return fallback;
	const std::string &text = arguments[index];
	const std::optional<unsigned> value = Jettison::Core::ParseNumber<unsigned>(text);
	if (!value || *value < minimum || *value > maximum)
		throw std::runtime_error{
		    std::format("expected a whole number from {} to {}, got '{}'", minimum, maximum, text)};
	return *value;
}


std::string PadRight(const std::string &text, std::size_t width)
{
	return text.size() >= width ? text : text + std::string(width - text.size(), ' ');
}


// Two decimals, as the sandbox's tables show every quantity.
std::string FormatNumber(double value)
{
	return std::format("{:.2f}", value);
}


std::string FormatNumber(sim::Decimal value)
{
	return FormatNumber(value.ToDouble());
}


// The sandbox in one line: its tick, worlds, population, price index, shortages and treasury.
std::string SandboxLine(const sim::Simulation &simulation)
{
	if (!simulation.IsGenerated())
		return "no universe: load the configuration and run generate.";

	double population = 0.0;
	double unmet = 0.0;
	unsigned shortageTicks = 0;
	long long treasury = 0;
	for (const sim::Civilisation &civ : simulation.GetCivilisations())
	{
		population += civ.population;
		unmet += civ.unmetDemand;
		shortageTicks += civ.shortageTicks;
		treasury += civ.treasury;
	}
	return std::format(
	    "tick {}, {} worlds, population {} units, price index {}, shortages {} units over {} world "
	    "ticks, treasury {}",
	    simulation.GetTick(), simulation.GetCivilisations().size(), FormatNumber(population),
	    FormatNumber(simulation.GetPriceIndex()), FormatNumber(unmet), shortageTicks, treasury);
}


// The most goods a world needs and does not make that show lists.
constexpr std::size_t kShownNeeds = 5;


// A world of a sandbox of so many goods, over several lines.
std::string Described(const sim::Civilisation &civ, std::size_t goods)
{
	std::ostringstream line;
	line << civ.id << " " << civ.name << " [" << civ.pool << "] age " << civ.ageId << "\n"
	     << "  population " << FormatNumber(civ.population) << " units, treasury " << civ.treasury
	     << ", goods produced " << civ.production.size() << "/" << goods << "\n"
	     << "  specialties:";
	for (const std::string &specialty : civ.specialties)
		line << " " << specialty;

	line << "\n  needs not produced:";
	std::vector<std::pair<double, std::string>> gaps;
	for (const auto &[itemId, need] : civ.demand)
		if (!civ.production.contains(itemId))
			gaps.emplace_back(need, itemId);
	std::ranges::sort(
	    gaps, [](const auto &left, const auto &right)
	    { return left.first != right.first ? left.first > right.first : left.second < right.second; });
	for (std::size_t at = 0; at < std::min(kShownNeeds, gaps.size()); ++at)
	{
		const auto &[need, itemId] = gaps[at];
		const auto held = civ.stockpile.find(itemId);
		line << " " << itemId << " " << FormatNumber(need) << "/"
		     << FormatNumber(held == civ.stockpile.end() ? 0.0 : held->second);
	}

	line << "\n  shortages " << FormatNumber(civ.unmetDemand) << " units over " << civ.shortageTicks
	     << " ticks";
	return line.str();
}


using Jettison::Time::kSecondsPerDay;

// The longest step asks for, in simulation seconds: a cruise between worlds takes days (D-090).
constexpr double kMostSeconds = 60 * kSecondsPerDay;

// How long a run of steps holds the frontend at a time: its input is read between slices.
constexpr std::chrono::milliseconds kSlice{50};


double Days(std::uint64_t steps)
{
	return static_cast<double>(steps) * Host::kFixedStep / kSecondsPerDay;
}


std::string Price(std::int64_t raw)
{
	return sim::Decimal::FromRaw(raw).ToString();
}


std::int64_t ParsePrice(const std::string &text)
{
	const std::optional<sim::Decimal> price = sim::Decimal::TryParse(text);
	if (!price)
		throw std::runtime_error{std::format("expected a price such as 12.5, got '{}'", text)};
	return price->Raw();
}


// The most a count argument takes; the world's own rules bound it further.
constexpr unsigned kMostCount = std::numeric_limits<unsigned>::max();

// A standing route's words at most: the principal, the ship, and five for each stop that buys.
constexpr std::size_t kMostRouteWords = 2 + (5 * World::kMostRouteStops);

// The most a share of a public port's takings may be, in basis points (World::Operation).
constexpr unsigned kMostShareBps = 10'000;

// A thrust's percent of its cruise, in basis points.
constexpr std::uint32_t kBpsPerPercent = World::kFullThrustBps / 100;
constexpr unsigned kPercent = 100;


// A whole number of credits, 0 or more, as the world's fees, budgets and totals are.
std::int64_t ParseCredits(const std::string &text)
{
	const std::optional<std::int64_t> value = Jettison::Core::ParseNumber<std::int64_t>(text);
	if (!value || *value < 0)
		throw std::runtime_error{
		    std::format("expected a whole number of credits, 0 or more, got '{}'", text)};
	return *value;
}


bool ParseSwitch(const std::string &text)
{
	const std::optional<bool> setting = Jettison::Core::ParseSwitch(text);
	if (!setting)
		throw std::runtime_error{std::format("expected on or off, got '{}'", text)};
	return *setting;
}


template <typename Payload> std::vector<std::byte> Encode(const Payload &payload, std::uint32_t version)
{
	return Jettison::Serialise::BinaryArchive::Write(
	    payload, Jettison::Serialise::FormatVersion{version});
}


// A count of steps, or a span of simulation time such as 90s, 30m, 6h or 4d, as whole steps.
std::uint64_t ParseSteps(std::span<const std::string> arguments)
{
	if (arguments.empty())
		return 1;
	const std::string &text = arguments[0];
	constexpr std::string_view kUnits = "smhd";
	constexpr std::array<double, 4> kSeconds{
	    1.0, Jettison::Time::kSecondsPerMinute, Jettison::Time::kSecondsPerHour, kSecondsPerDay};
	const std::size_t unit = text.empty() ? std::string_view::npos : kUnits.find(text.back());
	const std::size_t digits = unit == std::string_view::npos ? text.size() : text.size() - 1;
	const std::uint64_t value =
	    Jettison::Core::ParseNumber<std::uint64_t>(std::string_view{text}.substr(0, digits))
	        .value_or(0);
	const double seconds = static_cast<double>(value) *
	                       (unit == std::string_view::npos ? Host::kFixedStep : kSeconds[unit]);
	if (value == 0 || seconds > kMostSeconds)
		throw std::runtime_error{std::format(
		    "expected a count of steps or a time such as 90s, 30m, 6h or 4d, at most 60d, got '{}'",
		    text)};
	return unit == std::string_view::npos
	           ? value
	           : Jettison::Time::StepsFor(
	                 seconds, Host::kFixedStep, Jettison::Time::StepRounding::Nearest)
	                 .value();
}


std::string DescribeRaid(const World::Journey &journey)
{
	std::string text;
	for (const World::Lot &lot : journey.raided)
		text += std::format(", {} totes of {} taken by raiders", lot.totes, lot.itemId);
	return text;
}


std::string DescribeCustoms(const World::Journey &journey)
{
	if (!journey.customs)
		return {};
	if (!journey.customs->searched)
		return ", waved through customs with contraband aboard";
	std::string text = std::format(", searched by customs and fined {} credits", journey.customs->fine);
	for (const World::Lot &lot : journey.customs->taken)
		text += std::format(", {} totes of {} taken", lot.totes, lot.itemId);
	return text;
}


std::string Describe(const World::Party &party)
{
	return std::format(
	    "{} of {} from {} to {}, fare {} credits, due by step {}", party.partyId, party.people,
	    party.originId, party.destinationId, party.fare, party.due);
}


std::string Describe(const World::Insurance &insurance)
{
	return std::format(
	    ", insured {} (premium {}, owed {} credits)", Jettison::Reflect::EnumName(insurance.when),
	    insurance.premium, insurance.claim);
}


std::string Describe(const World::Journey &journey, std::uint64_t step)
{
	const std::string rescue =
	    journey.rescueFee > 0 ? std::format(", rescued out of air for {} credits", journey.rescueFee)
	                          : std::string{};
	if (journey.leg == World::Leg::Failed)
		return std::format(
		    ", journey to {} failed: {}", journey.venueId,
		    Jettison::Reflect::EnumName(journey.failure));
	if (journey.Ended())
		return rescue;
	return std::format(
	    ", {} to {}, {:.2f} days out{}", Jettison::Reflect::EnumName(journey.leg), journey.venueId,
	    Days(step - journey.started), rescue);
}


// A span of steps in simulation minutes, the unit a report's age is shown in.
std::string Minutes(std::uint64_t steps)
{
	return std::format(
	    "{:.1f} simulation minutes",
	    static_cast<double>(steps) * Host::kFixedStep / Jettison::Time::kSecondsPerMinute);
}


// A side of a report's book: its best price, the totes resting at it, and how many prices it keeps.
std::string BookSide(std::string_view side, const std::vector<World::Level> &levels)
{
	if (levels.empty())
		return std::format("no {}", side);
	return std::format(
	    "{} {} ({} totes{})", side, Price(levels.front().price), levels.front().totes,
	    levels.size() > 1 ? std::format(", {} prices", levels.size()) : std::string{});
}


// A venue's posted fees: each pad class's docking and hourly berth fee, the hourly fee for each
// occupant connected to its life support, and the yearly rate its arrears accrue at.
std::string Describe(const World::Fees &fees)
{
	std::string text = "\n    fees:";
	for (const World::ClassFees &fee : fees.classes)
		text +=
		    std::format(" {} {} to dock and {} an hour,", fee.padClass, fee.docking, fee.berthPerHour);
	return text + std::format(
	                  " {} an hour for each connected occupant, arrears at {} bps a year, {} bps of a "
	                  "ship's upgrade, {} bps of a ship, {} bps of cargo's worth to handle it and {} "
	                  "to haul it to or from the ground",
	                  fees.berthPerOccupantHour, fees.arrearsRateBps, fees.upgradeShareBps,
	                  fees.shipShareBps, fees.handlingBps, fees.haulBps);
}


std::string Describe(const Query::MarketView &market, std::uint64_t step)
{
	const World::Report &report = market.report;
	std::string text = std::format(
	    "\n  {}: {}, ships' trades over the {} before and the day", report.venueId,
	    market.live ? std::string{"live"}
	                : std::format(
	                      "stale{}, observed {} ago",
	                      report.source == World::Source::Published ? " published report"
	                      : report.source == World::Source::Bought  ? " bought report"
	                                                                : "",
	                      Minutes(step - report.observed)),
	    Minutes(report.observed - report.since));
	text += Describe(market.fees);
	text += std::format(
	    "\n    haul, the last hour: {} totes up and {} down, of {} it can carry, {} left waiting",
	    market.haulage.up, market.haulage.down, market.haulage.capacity, market.haulage.waiting);
	if (market.terms)
	{
		text += std::format(
		    "\n    booking terms: revision {}, priority premium {} bps", market.terms->revision,
		    market.terms->priorityBps);
		for (const std::string &companyId : market.terms->denied)
			text += std::format(", denies {}", companyId);
	}
	for (const World::Line &line : report.lines)
		text += std::format(
		    "\n    {}: {}, {}, ships bought {} totes ({} in the day) and sold {} ({}), {}", line.itemId,
		    BookSide("bid", line.bids), BookSide("ask", line.asks), line.bought, line.boughtDay,
		    line.sold, line.soldDay,
		    line.lastPrice == 0 ? std::string{"never sold"}
		                        : std::format(
		                              "last sold at {} {} before", Price(line.lastPrice),
		                              Minutes(report.observed - line.lastStep)));
	return text;
}


// The administrator, as the trusted harness makes it; a principal's ID never names it.
const Command::Actor kHost{Command::ActorKind::Administrator, "Host"};


std::string_view OnOff(bool on)
{
	return on ? "on" : "off";
}


std::string Describe(const World::Fuel &fuel, const World::Fuel &tanks)
{
	return std::format(
	    "\n    fuel: {:.3f} of {:.3f} kg of reaction mass, {:.3f} of {:.3f} kg of pellets",
	    fuel.reactionMass, tanks.reactionMass, fuel.pellets, tanks.pellets);
}


std::string Describe(const World::Policy &policy)
{
	return std::format(
	    "\n    policy: {}, target {} credits, loss allowance {} credits, {}, contracts {}, least "
	    "margin "
	    "{:g}%{}{}{}",
	    OnOff(policy.enabled), policy.targetProfit, policy.lossAllowance,
	    policy.thrustBps == 0
	        ? std::string{"thrust chosen with each trade"}
	        : std::format("thrust {:g}%", static_cast<double>(policy.thrustBps) / kBpsPerPercent),
	    OnOff(policy.contracts), static_cast<double>(policy.leastMarginBps) / kBpsPerPercent,
	    policy.influence > 0 ? std::format(", influence {} credits a bid", policy.influence) : "",
	    policy.scouting ? ", scouting" : "",
	    policy.script.empty() ? "" : std::format(", script {}", policy.script));
}


std::string Describe(const World::StandingRoute &route)
{
	std::string text = "\n    route:";
	for (std::size_t at = 0; at < route.stops.size(); ++at)
	{
		const World::RouteStop &stop = route.stops[at];
		text += std::format("\n     {} at {}, ", at == route.next ? "->" : "  ", stop.venueId);
		text +=
		    stop.side == World::Side::Buy
		        ? std::format(
		              "buy {} up to {} totes at {} or less", stop.itemId, stop.totes, Price(stop.price))
		        : std::format("sell all {} at {} or more", stop.itemId, Price(stop.price));
	}
	return text;
}


std::string Describe(const World::Job &job)
{
	std::string text = std::format("\n    job: {}", Jettison::Reflect::EnumName(job.phase));
	if (!job.tenderId.empty())
		text += std::format(" on tender {}", job.tenderId);
	if (!job.itemId.empty())
		text += std::format(", {} from {} to {}", job.itemId, job.sourceId, job.destinationId);
	else if (!job.destinationId.empty())
		text += std::format(", to {}", job.destinationId);
	if (job.totes > 0)
		text += std::format(
		    ", {} totes aboard costing {} with {} in charges, {} of its allowance spent", job.totes,
		    job.cost, job.charges, job.allowanceSpent);
	if (job.cutLosses)
		text += ", cutting its losses";
	text += std::format(
	    ", estimated at {} credits, thrust {:g}%", job.estimate,
	    static_cast<double>(job.thrustBps) / kBpsPerPercent);
	if (job.blockage != World::Blockage::None)
		text += std::format(
		    ", blocked by {} since step {}, retrying at step {}",
		    Jettison::Reflect::EnumName(job.blockage), job.blockedSince, job.retry);
	return text + std::format(
	                  "\n      drawn with the lot: {:.3f} kg of oxygen, {:.3f} occupant-days of "
	                  "cartridges, {:.3f} kg of reaction mass, {:.3f} kg of pellets",
	                  job.oxygenKilograms, job.cartridgeDays, job.reactionMassKilograms,
	                  job.pelletKilograms);
}


// A ship's booking at a private venue (L04): its state, class and price, its windows, and how it
// closed.
std::string Describe(const World::Booking &booking)
{
	std::string text = std::format(
	    "\n    booking: {} at {}, {}, cap {} credits ({} to dock, {} an hour for {} hours{}), {} "
	    "taken, "
	    "{} hours served, arrive by step {}",
	    Jettison::Reflect::EnumName(booking.state), booking.venueId,
	    Jettison::Reflect::EnumName(booking.priority), booking.cap, booking.docking, booking.perHour,
	    booking.hours, booking.lifeSupport ? ", life support included" : "", booking.taken,
	    booking.served, booking.arriveBy);
	if (booking.state == World::BookingState::Visit && !booking.docked)
		text += std::format(", queued until step {}", booking.queueBy);
	if (booking.outcome != World::BookingOutcome::None)
		text += std::format(", closed {}", Jettison::Reflect::EnumName(booking.outcome));
	return text;
}


// A public port's operation (L85, D-164): the region's own, tendered, or a company's at its share.
std::string Describe(const World::Operation &operation)
{
	std::string text = std::format("public port, ");
	text += operation.companyId.empty()
	            ? std::string{"run by its region"}
	            : std::format(
	                  "run by {} at {} bps until step {}, {} credits held, {} due", operation.companyId,
	                  operation.shareBps, operation.termEnd, operation.security, operation.due);
	if (operation.bidClose != 0)
		text += std::format(", its operation tendered until step {}", operation.bidClose);
	for (const World::OperatingBid &bid : operation.bids)
		text += std::format(
		    ", a sealed bid of {} bps by {} at step {}", bid.shareBps, bid.companyId, bid.step);
	return text;
}


std::string Describe(const Query::BidView &view)
{
	const World::Bid &bid = view.bid;
	std::string text = std::format(
	    "\n  {}: a sealed bid of {} credits on {}, revision {}, accepted at step {} in order {}",
	    view.bidId, bid.total, bid.tenderId, bid.revision, bid.step, bid.order);
	if (bid.influence > 0)
		text += std::format(", {} credits of influence paid", bid.influence);
	return text;
}


std::string Describe(const Query::TenderView &view)
{
	const World::Tender &tender = view.tender;
	std::string text = std::format(
	    "\n  {}: {} for {}, {} totes of {} at {}, budget {} credits, {}, published at step {}, "
	    "bids close at step {}, delivery in {} days",
	    view.tenderId, tender.regionId,
	    tender.projectId.empty() ? "relief of " + tender.needId : tender.projectId, tender.totes,
	    tender.itemId, tender.venueId, tender.budget, Jettison::Reflect::EnumName(tender.state),
	    tender.published, tender.bidClose, tender.deliveryDays);
	if (tender.award != World::Award::None)
		text += std::format(", award {}", Jettison::Reflect::EnumName(tender.award));
	if (!tender.companyId.empty())
		text += std::format(
		    " to {} for {} credits, bond {}, {} of {} totes delivered, delivery closes at step {}",
		    tender.companyId, tender.price, tender.bond, tender.delivered, tender.totes,
		    tender.deliveryClose);
	if (tender.closed != 0)
		text += std::format(", closed at step {}", tender.closed);
	return text;
}


// A warehouse receipt (L19): its goods, holder and the price it is offered at.
std::string Describe(const Query::WarrantView &view)
{
	const World::Warrant &warrant = view.warrant;
	return std::format(
	    "\n  {}: {} totes of {} at {}, held by {}, {}", view.warrantId, warrant.totes, warrant.itemId,
	    warrant.venueId, warrant.holderId,
	    warrant.price > 0 ? std::format("offered for {} credits", warrant.price)
	                      : std::string{"not offered"});
}


// A forward contract (L21): its goods, price, margin, sides and due step.
std::string Describe(const Query::ForwardView &view)
{
	const World::Forward &forward = view.forward;
	const auto side = [](const std::string &companyId)
	{ return companyId.empty() ? std::string{"any company"} : companyId; };
	return std::format(
	    "\n  {}: {} sells {} totes of {} at {} to {} for {} credits by step {}, margin {}, {}",
	    view.forwardId, side(forward.sellerId), forward.totes, forward.itemId, forward.venueId,
	    side(forward.buyerId), forward.price, forward.dueStep, forward.margin,
	    forward.sellerId.empty() || forward.buyerId.empty() ? "offered" : "accepted");
}


// An auction of seized goods (L24): its goods, debtor, leading bid, least next and last step.
std::string Describe(const Query::AuctionView &view)
{
	const World::Auction &auction = view.auction;
	return std::format(
	    "\n  {}: {} totes of {} at {}, seized from {}, {}, next bid at least {}, until step {}",
	    view.auctionId, auction.totes, auction.itemId, auction.venueId, auction.debtorId,
	    auction.bidderId.empty() ? std::string{"no bid"}
	                             : std::format("{} bid by {}", auction.bid, auction.bidderId),
	    auction.least, auction.endStep);
}


// A loan (L22): its goods, sides, principal, interest and days or due step.
std::string Describe(const Query::LoanView &view)
{
	const World::Loan &loan = view.loan;
	return std::format(
	    "\n  {}: {} borrows {} credits from {} against {}, {} totes of {} at {}, interest {}, {}",
	    view.loanId, loan.borrowerId, loan.principal,
	    loan.lenderId.empty() ? std::string{"any company"} : loan.lenderId, loan.warrantId,
	    view.warrant.totes, view.warrant.itemId, view.warrant.venueId, loan.interest,
	    loan.lenderId.empty() ? std::format("for {} days, asked", loan.days)
	                          : std::format("due by step {}", loan.dueStep));
}


std::string Describe(const Query::FreightView &view)
{
	const World::Freight &freight = view.freight;
	std::string text = std::format(
	    "\n  {}: {} ships {} totes of {} from {} to {}, most fee {} credits, {}, published at step {}, "
	    "bids close at step {}, delivery in {} days",
	    view.freightId, freight.companyId, freight.totes, freight.itemId, freight.originId,
	    freight.destinationId, freight.budget, Jettison::Reflect::EnumName(freight.state),
	    freight.published, freight.bidClose, freight.deliveryDays);
	if (freight.award != World::Award::None)
		text += std::format(", award {}", Jettison::Reflect::EnumName(freight.award));
	if (!freight.carrierId.empty())
		text += std::format(
		    " to {} for {} credits, bond {}, {} of {} totes collected by {}, {} delivered, delivery "
		    "closes at step {}",
		    freight.carrierId, freight.price, freight.bond, freight.collected, freight.totes,
		    freight.shipId.empty() ? "no ship" : freight.shipId, freight.delivered,
		    freight.deliveryClose);
	if (freight.closed != 0)
		text += std::format(", closed at step {}", freight.closed);
	return text;
}


std::string Describe(const Query::RegionView &region)
{
	std::string text = std::format(
	    "\n  {} on {}: {}, population {:.0f}, health {:.1f}, happiness {:.1f}, corruption {}, "
	    "quota {} bps, "
	    "fatigue {:.2f}, basic income {} ({} credits a thousand a day), wages {} bps of the normal{}, "
	    "at "
	    "least {} bps by law, wage tax {} bps, override "
	    "fine {} bps",
	    region.regionId, region.planetId,
	    region.governorId.empty() ? std::string{"open to founding"}
	                              : std::format(
	                                    "governed by {} ({}){}", region.governorName, region.governorId,
	                                    region.playerGoverned ? ", a player's" : ""),
	    region.population, region.health, region.happiness,
	    Jettison::Reflect::EnumName(region.corruption), region.quotaBps, region.fatigue,
	    OnOff(region.basicIncomeOn), region.basicIncome, region.wageBps,
	    region.strikeEndsStep != 0 ? std::format(" (on strike until step {})", region.strikeEndsStep)
	                               : std::string{},
	    region.minimumWageBps, region.wageTaxBps, region.overrideFineBps);
	if (region.grid)
		text += std::format(
		    ", power {:.1f} of {:.1f} MW drawn, its plants' most {:.1f} MW, {:.0f}% of its people's "
		    "and "
		    "{:.0f}% of its industry's",
		    region.grid->made, region.grid->drawn, region.grid->capacity,
		    region.grid->households * 100.0, region.grid->industry * 100.0);
	if (region.compute)
		text += std::format(
		    ", AI capability {:.0f}%, {:.1f} of the {:.1f} exaflops its lab wants, its farms' most "
		    "{:.1f}",
		    region.compute->capability * 100.0, region.compute->made, region.compute->wanted,
		    region.compute->capacity);
	for (const std::string &itemId : region.bans)
		text += std::format(", bans {}", itemId);
	for (const World::Pardon &pardon : region.pardons)
		text += std::format(
		    ", forgave {} {} credits at step {}", pardon.companyId, pardon.credits, pardon.step);
	for (const Query::FineOwed &owed : region.owed)
		text += std::format(", {} owes {} credits of fines", owed.companyId, owed.credits);
	for (const World::CreditLine &line : region.credit)
		text += std::format(
		    "\n    owes {} {} credits of the {} it lends, at {} bps a year{}", line.companyId,
		    line.owed, line.limit, line.rateBps, line.defaulted ? ", in default" : "");
	if (region.price)
		text += std::format(", for sale at {} credits", *region.price);
	if (region.treasury)
		text += std::format(", treasury {} credits", *region.treasury);
	if (region.knowledge)
	{
		text += "\n    knows:";
		for (const World::SkillRank &skill : region.knowledge->skills)
			text += std::format(" {} {} ({:.0f}% kept)", skill.skillId, skill.rank, skill.kept * 100.0);
		for (const std::string &recipeId : region.knowledge->recipes)
			text += " " + recipeId;
	}
	if (region.facilities)
	{
		text += "\n    facilities:";
		for (const World::Facility &facility : region.facilities->facilities)
			text += std::format(
			    " {}{}", Jettison::Reflect::EnumName(facility.kind),
			    facility.operational ? "" : " (not working)");
	}
	if (region.development)
		text += std::format(
		    "\n    development policy: tender {}, limit {} credits{}",
		    OnOff(region.development->tender), region.development->limit,
		    region.development->wait == World::DevelopmentWait::None
		        ? std::string{}
		        : std::format(", waiting: {}", Jettison::Reflect::EnumName(region.development->wait)));
	for (const Query::ProjectView &view : region.queue)
	{
		const World::Project &project = view.project;
		text += std::format(
		    "\n    {}: {}, queued {}, worked {} steps", project.projectId,
		    Jettison::Reflect::EnumName(project.phase), project.queued, project.worked);
		for (const World::Holding &holding : view.stock)
			text += std::format(
			    "\n      at {}: {} {} totes available, {} reserved", holding.venueId, holding.itemId,
			    holding.available, holding.reserved);
		for (const World::Hauled &each : project.store)
			text += std::format(
			    "\n      on the ground from {}: {} {} totes, {} on their way down", each.venueId,
			    each.itemId, each.ground, each.moving);
	}
	return text;
}


// The social scores the actor sees, a company's or a player's government's to a line, and the marks of
// the companies it sees whole (L122).
std::string DescribeScores(const Query::Snapshot &snapshot)
{
	std::string text;
	for (const Query::NameView &named : snapshot.names)
	{
		if (!named.score)
			continue;
		text += std::format("\n  {} '{}' {}", named.id, named.displayName, *named.score);
		const auto own =
		    std::ranges::find(snapshot.companies, named.id, &Query::CompanyView::companyId);
		if (own != snapshot.companies.end())
			for (const World::Mark &mark : own->marks)
				text += std::format(
				    "\n    {:+} {}, {}, at step {}", mark.points,
				    Jettison::Reflect::EnumName(mark.conduct), mark.otherId, mark.step);
	}
	return text.empty() ? text : "\nsocial scores:" + text;
}


std::string Describe(const Query::Snapshot &snapshot, std::string_view as)
{
	std::ostringstream view;
	view << "step " << snapshot.step << ", as " << as;
	if (snapshot.companies.empty())
		view << ": no company";
	for (const Query::CompanyView &company : snapshot.companies)
	{
		view << "\n"
		     << company.companyId << " '" << company.displayName << "': " << company.credits
		     << " credits";
		for (const World::Holding &holding : company.holdings)
			view << "\n  at " << holding.venueId << ": " << holding.itemId << " " << holding.available
			     << " totes available, " << holding.reserved << " reserved";
		for (const World::Loose &loose : company.loose)
			view << std::format(
			    "\n  at {}: {} {:.3f} loose, of tanks exchanged", loose.venueId, loose.itemId,
			    loose.quantity);
		for (const Query::ShipView &ship : company.ships)
		{
			view << "\n  " << ship.shipId << " '" << ship.displayName
			     << (ship.nameLocked ? "' (name locked) " : "' ") << ship.hullId << ", "
			     << (ship.dockedAt.empty() ? std::string{"undocked"} : "docked at " + ship.dockedAt)
			     << (ship.journey ? Describe(*ship.journey, snapshot.step) : "")
			     << (ship.journey ? DescribeRaid(*ship.journey) + DescribeCustoms(*ship.journey) : "")
			     << (ship.insurance ? Describe(*ship.insurance) : "");
			view << "\n    hold of " << ship.hold << " totes";
			for (const World::Fitting &fitting : ship.systems)
				view << ", " << fitting.skillId << " tier " << fitting.tier;
			view << Describe(ship.fuel, ship.fuelTanks);
			if (ship.policy)
				view << Describe(*ship.policy);
			if (ship.job)
				view << Describe(*ship.job);
			if (ship.route)
				view << Describe(*ship.route);
			if (ship.booking)
				view << Describe(*ship.booking);
			for (const World::Lot &lot : ship.cargo)
				view << "\n    " << lot.itemId << " " << lot.totes << " totes";
			for (const World::Party &party : ship.passengers)
				view << "\n    passengers: " << Describe(party);
			for (const World::Opened &opened : ship.opened)
				view << "\n    " << opened.itemId << " " << std::format("{:.3f}", opened.quantity)
				     << " left in an opened tote";
			const World::LifeSupport &lifeSupport = ship.lifeSupport;
			double oxygen = 0.0;
			for (const double tank : lifeSupport.tanks)
				oxygen += tank;
			view << std::format(
			    "\n    life support: {:.3f} kg of oxygen in {} tanks, cartridges of", oxygen,
			    lifeSupport.tanks.size());
			for (const double cartridge : lifeSupport.cartridges)
				view << std::format(" {:.3f}", cartridge);
			view << " occupant-days, "
			     << (lifeSupport.connectedTo.empty() ? std::string{"on its own"}
			                                         : "connected at " + lifeSupport.connectedTo);
		}
		for (const auto &[orderId, order] : company.orders)
			view << "\n  " << orderId << ": " << (order.side == World::Side::Buy ? "buy " : "sell ")
			     << order.itemId << " at " << order.venueId << ", " << order.remaining << " of "
			     << order.totes << " totes left at " << Price(order.limit)
			     << (order.consigned ? ", consigned" : "");
		for (const Query::BidView &bid : company.bids)
			view << Describe(bid);
	}
	view << DescribeScores(snapshot);
	if (!snapshot.markets.empty())
		view << "\nmarkets (any other is unknown):";
	for (const Query::MarketView &market : snapshot.markets)
		view << Describe(market, snapshot.step);
	if (!snapshot.bookings.empty())
		view << "\nbookings at the venues you operate:";
	for (const Query::BookingView &booking : snapshot.bookings)
		view << std::format(
		    "\n  {}: {} of {} at {}, {}, cap {} credits, {} taken, arrive by step {}", booking.shipId,
		    Jettison::Reflect::EnumName(booking.booking.state), booking.booking.companyId,
		    booking.booking.venueId, Jettison::Reflect::EnumName(booking.booking.priority),
		    booking.booking.cap, booking.booking.taken, booking.booking.arriveBy);
	if (!snapshot.tenders.empty())
		view << "\ntenders:";
	for (const Query::TenderView &tender : snapshot.tenders)
		view << Describe(tender);
	if (!snapshot.freight.empty())
		view << "\nfreight:";
	for (const Query::FreightView &freight : snapshot.freight)
		view << Describe(freight);
	if (!snapshot.warrants.empty())
		view << "\nreceipts:";
	for (const Query::WarrantView &warrant : snapshot.warrants)
		view << Describe(warrant);
	if (!snapshot.forwards.empty())
		view << "\nforward contracts:";
	for (const Query::ForwardView &forward : snapshot.forwards)
		view << Describe(forward);
	if (!snapshot.auctions.empty())
		view << "\nauctions:";
	for (const Query::AuctionView &auction : snapshot.auctions)
		view << Describe(auction);
	if (!snapshot.loans.empty())
		view << "\nloans:";
	for (const Query::LoanView &loan : snapshot.loans)
		view << Describe(loan);
	if (!snapshot.regions.empty())
		view << "\nregions:";
	for (const Query::RegionView &region : snapshot.regions)
		view << Describe(region);
	if (!snapshot.gates.empty())
		view << "\ngates:";
	for (const World::GateFare &fare : snapshot.gates)
		view << std::format(
		    "\n  {}: a {} run by {}, fare scale {} bps", fare.gateId,
		    fare.moongate ? "moongate" : "stargate",
		    fare.operatorId.empty() ? "no one" : fare.operatorId, fare.scaleBps);
	return view.str();
}


// The tenders at the venue the snapshot's actor watches.
std::string DescribeWatched(const Query::Snapshot &snapshot)
{
	std::string tenders;
	for (const Query::TenderView &view : snapshot.tenders)
		if (view.tender.venueId == snapshot.tendersAt)
			tenders += Describe(view);
	return tenders.empty() ? std::format("No tenders at {}.", snapshot.tendersAt)
	                       : std::format("tenders at {}:{}", snapshot.tendersAt, tenders);
}


// The warehouse receipts offered at the venue the snapshot's actor watches.
std::string DescribeReceiptsAt(const Query::Snapshot &snapshot)
{
	std::string offered;
	for (const Query::WarrantView &view : snapshot.warrants)
		if (view.warrant.venueId == snapshot.tendersAt && view.warrant.price > 0)
			offered += Describe(view);
	return offered.empty() ? std::format("No receipts offered at {}.", snapshot.tendersAt)
	                       : std::format("receipts offered at {}:{}", snapshot.tendersAt, offered);
}


// The forward contracts offered at the venue the snapshot's actor watches.
std::string DescribeForwardsAt(const Query::Snapshot &snapshot)
{
	std::string offered;
	for (const Query::ForwardView &view : snapshot.forwards)
		if (view.forward.venueId == snapshot.tendersAt &&
		    (view.forward.sellerId.empty() || view.forward.buyerId.empty()))
			offered += Describe(view);
	return offered.empty()
	           ? std::format("No forward contracts offered at {}.", snapshot.tendersAt)
	           : std::format("forward contracts offered at {}:{}", snapshot.tendersAt, offered);
}


// The auctions at the venue the snapshot's actor watches.
std::string DescribeAuctionsAt(const Query::Snapshot &snapshot)
{
	std::string open;
	for (const Query::AuctionView &view : snapshot.auctions)
		if (view.auction.venueId == snapshot.tendersAt)
			open += Describe(view);
	return open.empty() ? std::format("No auctions at {}.", snapshot.tendersAt)
	                    : std::format("auctions at {}:{}", snapshot.tendersAt, open);
}


// The loans asked for against goods at the venue the snapshot's actor watches.
std::string DescribeLoansAt(const Query::Snapshot &snapshot)
{
	std::string asked;
	for (const Query::LoanView &view : snapshot.loans)
		if (view.warrant.venueId == snapshot.tendersAt && view.loan.lenderId.empty())
			asked += Describe(view);
	return asked.empty() ? std::format("No loans asked for at {}.", snapshot.tendersAt)
	                     : std::format("loans asked for at {}:{}", snapshot.tendersAt, asked);
}


// The parties waiting for a ride at the venue the snapshot's actor watches (L121).
std::string DescribePassengersAt(const Query::Snapshot &snapshot)
{
	std::string parties;
	for (const World::Party &party : snapshot.passengers)
		parties += std::format("\n  {}, waits until step {}", Describe(party), party.until);
	return parties.empty() ? std::format("No passengers at {}.", snapshot.tendersAt)
	                       : std::format("passengers at {}:{}", snapshot.tendersAt, parties);
}


// The freight contracts open for bids at the venue the snapshot's actor watches: of the rest it holds,
// the actor's own, observe shows every one.
std::string DescribeFreightAt(const Query::Snapshot &snapshot)
{
	std::string contracts;
	for (const Query::FreightView &view : snapshot.freight)
		if (view.freight.originId == snapshot.tendersAt &&
		    view.freight.state == World::TenderState::Open)
			contracts += Describe(view);
	return contracts.empty() ? std::format("No freight at {}.", snapshot.tendersAt)
	                         : std::format("freight at {}:{}", snapshot.tendersAt, contracts);
}
} // namespace


ManifestConsole::ManifestConsole(std::string contentSource, std::filesystem::path servers)
    : m_contentSource{std::move(contentSource)}, m_servers{std::move(servers)}
{
	// A connected console writes these payloads with no hosted world to have registered them.
	Trade::RegisterTypes();
	Travel::RegisterTypes();
	Policy::RegisterTypes();
	Procurement::RegisterTypes();
	RegisterCommands();
	m_console.CaptureLog();
}


void ManifestConsole::RegisterCommand(
    std::string name, std::string help, std::size_t minimum, std::size_t maximum, Handler run)
{
	m_console.RegisterCommand(
	    std::move(name), help,
	    [minimum, maximum, help, run = std::move(run)](Console &console, Arguments arguments)
	    {
		    if (arguments.size() < minimum || arguments.size() > maximum)
			    throw std::runtime_error{std::format("usage: {}", help)};
		    console.Print(run(arguments));
	    });
}


void ManifestConsole::RegisterCommands()
{
	RegisterCommand(
	    "version", "version: frontend version", 0, 0, [this](Arguments) { return CommandVersion(); });
	RegisterCommand(
	    "status", "status: configuration, universe and skill tree state", 0, 0,
	    [this](Arguments) { return CommandStatus(); });
	RegisterCommand(
	    "load", "load [source]: loads the content of a package directory or pack", 0, 1,
	    [this](Arguments arguments) { return CommandLoad(arguments.empty() ? "" : arguments[0]); });
	RegisterCommand(
	    "generate", "generate [count] [seed]: generates worlds (default 8, seed 1)", 0, 2,
	    [this](Arguments arguments) { return CommandGenerate(arguments); });
	RegisterCommand(
	    "list", "list: lists every civilisation", 0, 0, [this](Arguments) { return CommandList(); });
	RegisterCommand(
	    "show", "show <id or name>: describes a civilisation; quote names with spaces", 1, 1,
	    [this](Arguments arguments) { return CommandShow(arguments[0]); });
	RegisterCommand(
	    "prices", "prices [count]: most overpriced goods (default 10, maximum 1000)", 0, 1,
	    [this](Arguments arguments) { return CommandPrices(arguments); });
	RegisterCommand(
	    "plan", "plan [count]: best trade routes (default 10, maximum 100)", 0, 1,
	    [this](Arguments arguments) { return CommandPlan(arguments); });
	RegisterCommand(
	    "tick", "tick [count]: advances the simulation (default 1, maximum 1000)", 0, 1,
	    [this](Arguments arguments) { return CommandTick(arguments); });
	RegisterCommand(
	    "skills", "skills: skill tiers and costs", 0, 0, [this](Arguments) { return CommandSkills(); });
	RegisterCommand(
	    "upgrade", "upgrade <skillId>: buys one tier", 1, 1,
	    [this](Arguments arguments) { return CommandUpgrade(arguments[0]); });
	RegisterCommand(
	    "host", "host <scenario>: starts the hosted world from the content, replacing the last", 1, 1,
	    [this](Arguments arguments) { return CommandHost(arguments[0]); });
	RegisterCommand(
	    "observe", "observe [principal]: what a player sees of the hosted world (default: the host)", 0,
	    1, [this](Arguments arguments) { return CommandObserve(arguments); });
	RegisterCommand(
	    "tenders", "tenders <venue>: the tenders for goods delivered to a venue, open and kept closed",
	    1, 1, [this](Arguments arguments) { return CommandTenders(arguments[0]); });
	RegisterCommand(
	    "freight",
	    "freight post|cancel|bid|withdraw|collect|deliver|abandon|list [principal] <operands>: queues "
	    "a "
	    "company's post of goods to carry (post <company> <item> <origin> <destination> <totes> <most "
	    "fee> <bid days> <delivery days>; cancel <freight>) or a carrier's bid, withdrawal, "
	    "collection, "
	    "delivery or abandoned contract (bid <freight> <company> <fee> [revision]; withdraw <freight> "
	    "<company>; collect <freight> <ship>; deliver <freight> <ship>; abandon <freight>), or, with "
	    "no principal, lists the contracts open at a venue (list <venue>); the principal only when not "
	    "connected",
	    2, 10, [this](Arguments arguments) { return CommandFreight(arguments); });
	RegisterCommand(
	    "passengers",
	    "passengers board|putoff|list [principal] <operands>: queues a docked ship's taking of a party "
	    "waiting there (board <party> <ship>) or the putting off of one aboard, which pays nothing "
	    "(putoff <party> <ship>), or, with no principal, lists those waiting at a venue (list "
	    "<venue>); "
	    "the principal only when not connected",
	    2, 4, [this](Arguments arguments) { return CommandPassengers(arguments); });
	RegisterCommand(
	    "receipt",
	    "receipt issue|offer|buy|collect|list [principal] <operands>: queues a company's warehouse "
	    "receipt for goods it holds at a venue (issue <venue> <item> <totes>), its offer of one it "
	    "holds "
	    "for a price in credits, 0 to withdraw it (offer <receipt> <price>), its purchase of one "
	    "offered "
	    "(buy <receipt> <totes> <price>) or the goods collected into its warehouse there (collect "
	    "<receipt> <totes>), or, with no principal, lists the receipts offered at a venue (list "
	    "<venue>); "
	    "the principal only when not connected",
	    2, 5, [this](Arguments arguments) { return CommandReceipt(arguments); });
	RegisterCommand(
	    "forward",
	    "forward sell|buy|accept|withdraw|deliver|list [principal] <operands>: queues a company's "
	    "offer of a "
	    "forward contract to deliver goods at a venue, or to take and pay for them, within some days, "
	    "for a "
	    "price in credits for the whole (sell|buy <venue> <item> <totes> <price> <days>), its "
	    "acceptance of "
	    "one as offered (accept <contract> <totes> <price> <due step>), its own withdrawn before it is "
	    "accepted (withdraw <contract>) or a warehouse receipt for its goods delivered on one (deliver "
	    "<contract> <receipt>), or, with no principal, lists the contracts offered at a venue (list "
	    "<venue>); the principal only when not connected",
	    2, 7, [this](Arguments arguments) { return CommandForward(arguments); });
	RegisterCommand(
	    "auction",
	    "auction bid|list [principal] <operands>: queues a company's bid, in whole credits held until "
	    "it "
	    "is passed, for the goods of an auction (bid <auction> <credits>), or, with no principal, "
	    "lists "
	    "the auctions of seized goods at a venue (list <venue>); the principal only when not connected",
	    2, 4, [this](Arguments arguments) { return CommandAuction(arguments); });
	RegisterCommand(
	    "loan",
	    "loan ask|grant|end|list [principal] <operands>: queues a company's request for a loan in "
	    "whole "
	    "credits against a warehouse receipt it holds, at a yearly rate in basis points for some days "
	    "(ask <receipt> <credits> <rate> <days>), its loan of one as asked (grant <loan> <credits> "
	    "<interest> <days>), or its own repaid, or withdrawn if nobody has lent it (end <loan>), or, "
	    "with "
	    "no principal, lists the loans asked for at a venue (list <venue>); the principal only when "
	    "not "
	    "connected",
	    2, 6, [this](Arguments arguments) { return CommandLoan(arguments); });
	RegisterCommand(
	    "provision",
	    "provision <principal> <company name> [ship name]: queues a player's start, as the host, the "
	    "ship "
	    "named the company's name and 1 when no name is given",
	    2, 3,
	    [this](Arguments arguments)
	    {
		    return CommandProvision(
		        arguments[0], arguments[1],
		        arguments.size() > 2 ? arguments[2] : Company::DefaultShipName(arguments[1], 1));
	    });
	RegisterCommand(
	    "cargo",
	    "cargo load|unload [principal] <ship> <venue> <item> <totes>: queues a player's move; the "
	    "principal only when not connected",
	    5, 6, [this](Arguments arguments) { return CommandCargo(arguments); });
	RegisterCommand(
	    "trade",
	    "trade buy|sell|consign [principal] <venue> <item> <totes> <price>: queues a player's limit "
	    "order, "
	    "or goods held there listed until they sell, the price per the item's unit; the principal only "
	    "when not connected",
	    5, 6, [this](Arguments arguments) { return CommandTrade(arguments); });
	RegisterCommand(
	    "cancel",
	    "cancel [principal] <order>: queues a player's cancel; the principal only when not connected",
	    1, 2, [this](Arguments arguments) { return CommandCancel(arguments); });
	RegisterCommand(
	    "leave",
	    "leave [principal] <ship>: queues a player's giving up of the ship's clearance or place at a "
	    "stargate, which ends a journey waiting there; the principal only when not connected",
	    1, 2, [this](Arguments arguments) { return CommandLeaveGate(arguments); });
	RegisterCommand(
	    "report",
	    "report [principal] <venue>: queues a player's purchase of the venue's market report, as a "
	    "ship docked there reads it, for the venue's price, which the player reads in place of the "
	    "published one while it is fresher; the principal only when not connected",
	    1, 2, [this](Arguments arguments) { return CommandReport(arguments); });
	RegisterCommand(
	    "travel",
	    "travel [principal] <ship> <venue> [thrust%] [g]: queues a player's journey, the engines "
	    "thrusting for that share of its cruise, half at each end (100 by default), at that many g in "
	    "tenths (1 by default); the principal only when not connected",
	    2, 5, [this](Arguments arguments) { return CommandTravel(arguments); });
	RegisterCommand(
	    "service",
	    "service refill|replace|exchange [principal] <ship>: queues a player's oxygen refill or "
	    "cartridge replacement from the ship's hold, or the exchange of its emptiest oxygen tank at "
	    "the station it is docked at; the principal only when not connected",
	    2, 3, [this](Arguments arguments) { return CommandService(arguments); });
	RegisterCommand(
	    "fit",
	    "fit [principal] <ship> <offer> <tier>: queues a player's purchase of an offer's tier for "
	    "their docked ship with their company's credits, at the station's price as it stands; the "
	    "principal only when not connected",
	    3, 4, [this](Arguments arguments) { return CommandFit(arguments); });
	RegisterCommand(
	    "ship",
	    "ship buy|sell|rename [principal] <operands>: queues a player's purchase of a ship for their "
	    "company at a station with a dry dock, at its price as it stands, named as given or after the "
	    "company (buy <venue> <hull> [name]), the sale of one docked there (sell <ship>), or a new "
	    "name "
	    "for one (rename <ship> <name>); the principal only when not connected. ship moderate <ship> "
	    "<name>: as an administrator, names any ship, whose company can then name it no more",
	    2, 5, [this](Arguments arguments) { return CommandShip(arguments); });
	RegisterCommand(
	    "policy",
	    "policy [principal] <ship> on|off <target> <allowance> [thrust%] [on|off] [margin%] "
	    "[influence] [on|off] [script]: queues a player's standing trade policy for their ship: the "
	    "credits a "
	    "trade must make above its cost, the credits a sale may lose, the thrust of every leg (0, the "
	    "default, for the job to choose) and whether it bids on tenders (off by default), the least a "
	    "trade must make of what its lot costs (0 by default), and the credits of influence it may "
	    "pay on each bid (0, the default, for none), and whether it scouts markets it knows little of "
	    "when it finds no trade (off by default), and the policy script that ranks its trades, by its "
	    "name (none by default); the principal only when not connected",
	    4, 11, [this](Arguments arguments) { return CommandPolicy(arguments); });
	RegisterCommand(
	    "route",
	    "route [principal] <ship> off|<stops>: queues a player's standing route for their ship, flown "
	    "round and round while its policy is on, in place of trades of its own, or takes it away; each "
	    "stop is <venue> buy <item> <totes> <price>, up to so many aboard at that price or less, or "
	    "<venue> sell <item> <price>, all aboard at that price or more; the principal only when not "
	    "connected",
	    2, kMostRouteWords, [this](Arguments arguments) { return CommandRoute(arguments); });
	RegisterCommand(
	    "refuel",
	    "refuel [principal] <ship> on|off|call: queues whether a journey from a venue first refuels "
	    "the "
	    "player's ship, or has fuel brought to it; the principal only when not connected",
	    2, 3, [this](Arguments arguments) { return CommandRefuel(arguments); });
	RegisterCommand(
	    "insure",
	    "insure [principal] <ship> never|once|always|claim: queues when the player's ship has its "
	    "cargo "
	    "insured against raiders as it leaves a venue, or claims what the insurer owes for it; the "
	    "principal only when not connected",
	    2, 3, [this](Arguments arguments) { return CommandInsure(arguments); });
	RegisterCommand(
	    "fees",
	    "fees [principal] <venue> <occupant fee> <arrears rate bps> <upgrade share bps> <ship share "
	    "bps> <handling bps> <haul bps> "
	    "<class> <docking> <berth> [<class> <docking> <berth>]...: queues a venue operator's whole "
	    "fees, "
	    "every pad class of the venue in name order, in whole credits, and their shares of a ship's "
	    "upgrade and of a whole ship bought there, what it takes of cargo's worth to load or unload it "
	    "and to haul it to or from the ground; the principal only when not connected",
	    10, std::numeric_limits<std::size_t>::max(),
	    [this](Arguments arguments) { return CommandFees(arguments); });
	RegisterCommand(
	    "found",
	    "found [principal] <region> <company> <name>: queues a player's company founding a region "
	    "no one governs; the principal only when not connected",
	    3, 4, [this](Arguments arguments) { return CommandFound(arguments); });
	RegisterCommand(
	    "account",
	    "account [--tokens <file>] issue|revoke|lock|unlock|role|delete|list <operands>: runs an "
	    "account command on the server's token file, the default one unless named, as manifest-token "
	    "does (docs/server.md, \"Accounts and roles\")",
	    1, std::numeric_limits<std::size_t>::max(),
	    [this](Arguments arguments) { return CommandAccount(arguments); });
	RegisterCommand(
	    "buy",
	    "buy [principal] <region> <company> <most>: queues a player's company buying a region the AI "
	    "runs, for its price if that is no more than most credits; the principal only when not "
	    "connected",
	    3, 4, [this](Arguments arguments) { return CommandBuy(arguments); });
	RegisterCommand(
	    "lobby",
	    "lobby [principal] <region> <company> <quota bps>: queues a player's company lobbying a "
	    "government the AI runs to drive its region's people at a quota above the normal rate for a "
	    "term, paid into its treasury; the principal only when not connected",
	    3, 4, [this](Arguments arguments) { return CommandLobby(arguments); });
	RegisterCommand(
	    "tender",
	    "tender publish|cancel|bid|withdraw|deliver|abandon [principal] <operands>: queues a "
	    "region's tender (publish <region> <project> <item> <venue> <totes> <budget> <bid days> "
	    "<delivery days>; cancel <tender>) or a company's bid, withdrawal, delivery or abandoned "
	    "contract (bid <tender> <company> <total> [revision] [influence]; withdraw <tender> <company>; "
	    "deliver "
	    "<tender> <ship>; abandon <tender>); the principal only when not connected",
	    2, 10, [this](Arguments arguments) { return CommandTender(arguments); });
	RegisterCommand(
	    "project",
	    "project queue|cancel [principal] <region> <project>: queues a governor's project onto a "
	    "region's queue or out of it; the principal only when not connected",
	    3, 4, [this](Arguments arguments) { return CommandProject(arguments); });
	RegisterCommand(
	    "development",
	    "development [principal] <region> on|off <limit>: queues a region's standing development "
	    "policy, whether the AI issuer tenders its head project's inputs within a limit of credits "
	    "of live budgets; the principal only when not connected",
	    3, 4, [this](Arguments arguments) { return CommandDevelopment(arguments); });
	RegisterCommand(
	    "tax",
	    "tax [principal] <region> <rate bps>: queues a governor's wage-tax rate for its region, in "
	    "basis points of the wages paid, withheld from the next payroll; the principal only when not "
	    "connected",
	    2, 3, [this](Arguments arguments) { return CommandTax(arguments); });
	RegisterCommand(
	    "quota",
	    "quota [principal] <region> <quota bps>: queues a governor's quota for its region, in basis "
	    "points of the normal rate of work, at a cost to its people's happiness and health; the "
	    "principal only when not connected",
	    2, 3, [this](Arguments arguments) { return CommandQuota(arguments); });
	RegisterCommand(
	    "wage",
	    "wage [principal] <region> <wage bps>: queues a governor's minimum wage for its region, in "
	    "basis "
	    "points of the normal wage, paid for work begun from then on; the principal only when not "
	    "connected",
	    2, 3, [this](Arguments arguments) { return CommandWage(arguments); });
	RegisterCommand(
	    "income",
	    "income [principal] <region> <on|off> <credits>: queues a governor's basic income for its "
	    "region, credits for each thousand of its people a day from its treasury; the principal only "
	    "when not connected",
	    3, 4, [this](Arguments arguments) { return CommandIncome(arguments); });
	RegisterCommand(
	    "fines",
	    "fines [principal] <region> <override bps>: queues a governor's fine for an override lit "
	    "within "
	    "its region, in basis points of the tuning's, 10000 being the tuning's own, for the overrides "
	    "that start after it; the principal only when not connected",
	    2, 3, [this](Arguments arguments) { return CommandFines(arguments); });
	RegisterCommand(
	    "ban",
	    "ban [principal] <polity> <item> <on|off>: queues the ban on a good, or its lifting, by a "
	    "polity "
	    "the principal directs, for ships that set out after it; the principal only when not connected",
	    3, 4, [this](Arguments arguments) { return CommandBan(arguments); });
	RegisterCommand(
	    "forgive",
	    "forgive [principal] <region> <company>: queues a governor's forgiving of all a company owes "
	    "its region of its fines; the principal only when not connected",
	    2, 3, [this](Arguments arguments) { return CommandForgive(arguments); });
	RegisterCommand(
	    "credit",
	    "credit [principal] <region> <limit> <rate bps>: queues a company's offer of credit to a "
	    "region "
	    "for its essentials, at most the limit owed, in credits, at a yearly rate in basis points, a "
	    "limit of 0 withdrawing it; the principal only when not connected",
	    3, 4, [this](Arguments arguments) { return CommandCredit(arguments); });
	RegisterCommand(
	    "fare",
	    "fare [principal] <gate> <scale bps>: queues an operator's fare scale for its gate, in basis "
	    "points of the lane's toll, for the journeys that start after it; the principal only when not "
	    "connected",
	    2, 3, [this](Arguments arguments) { return CommandFare(arguments); });
	RegisterCommand(
	    "haul",
	    "haul [principal] <ship> <planet> <partner planet>: queues a company's hauling of a moongate "
	    "pair "
	    "out to a planet with none, joining it to a partner planet that has one, by its ship docked in "
	    "their system with the kit aboard; the principal only when not connected",
	    3, 4, [this](Arguments arguments) { return CommandHaul(arguments); });
	RegisterCommand(
	    "terms",
	    "terms [principal] <venue> <priority bps> [company]...: queues a private venue owner's booking "
	    "terms, the premium of a priority booking in basis points of its standard price and the "
	    "companies it denies, for the requests after it; the principal only when not connected",
	    2, std::numeric_limits<std::size_t>::max(),
	    [this](Arguments arguments) { return CommandTerms(arguments); });
	RegisterCommand(
	    "booking",
	    "booking quote|book|cancel [principal] <ship> [operands]: a private venue's price for the ship "
	    "(quote <ship> <venue>), from the snapshot; or queues a player's booking at its quote (book "
	    "<ship> <venue> standard|priority <revision> <most>) or its cancelling (cancel <ship>); the "
	    "principal only when not connected",
	    2, 7, [this](Arguments arguments) { return CommandBooking(arguments); });
	RegisterCommand(
	    "port",
	    "port sites|start|deliver|abandon|bid|upgrade [principal] [operands]: the scenario's port "
	    "sites, the port's cost and goods and each site's construction or, at a public port, its "
	    "operation and your bids on it, and its station's upgrades, from the snapshot (sites); or "
	    "queues a company's start of a port on a site "
	    "(start <site> <company>), the delivery of its goods from a ship docked at a venue serving "
	    "the site's region (deliver <site> <ship>), its abandoning (abandon <site>) or a company's "
	    "sealed bid for a public port's operation, the share of its takings in basis points it would "
	    "pay the region (bid <site> <company> <share>), or its operator's purchase of a tier of a "
	    "station's offer with goods their company holds there (upgrade <venue> <offer> <tier>); the "
	    "principal only when not connected",
	    1, 5, [this](Arguments arguments) { return CommandPort(arguments); });
	RegisterCommand(
	    "concession",
	    "concession state|start|deliver|colony|supply|abandon [principal] [operands]: the running "
	    "clock, the frontier's deposits and concessions, each extraction project and each colony, "
	    "from the snapshot (state); or queues a company's extraction project in a region, its haul "
	    "received at "
	    "a venue serving it (start <region> <company> <venue>), the delivery of its equipment, or once "
	    "it works its robots, from a ship docked at a venue serving its region (deliver <extraction> "
	    "<ship>), a company's colony on a frontier region, its government named (colony <region> "
	    "<company> <name>), the delivery of a colony's goods (supply <colony> <ship>), or the "
	    "abandoning of a colony's claim before it is founded (abandon <colony>); the principal only "
	    "when not connected",
	    1, 5, [this](Arguments arguments) { return CommandConcession(arguments); });
	RegisterCommand(
	    "expedition",
	    "expedition state|fund|fund-public|deliver|launch|cancel|extend|raise [principal] [operands]: "
	    "what an expedition costs and needs, and each expedition, from the snapshot (state); or queues "
	    "a company's stargate expedition from a jump point of a venue's system to one of a target "
	    "system's, or to a gate site of its own there without one (fund <company> <venue> <jump point> "
	    "<system> [jump point]), or a region's government's (fund-public <region> ...), "
	    "the delivery of its equipment from a ship docked "
	    "at its venue (deliver <expedition> <ship>), its launch (launch <expedition>), its "
	    "cancellation before launch (cancel <expedition>), its paused preparation extended (extend "
	    "<expedition>), its cap raised by whole credits (raise <expedition> <credits>), the companies "
	    "barred from its pair (ban <expedition> [company]...) or its pair out of service for whole "
	    "running hours, 0 to end it (outage <expedition> <hours>); the principal only when not "
	    "connected",
	    1, 10, [this](Arguments arguments) { return CommandExpedition(arguments); });
	RegisterCommand(
	    "book", "book <venue> [item]: the resting orders at a venue, as the host sees them", 1, 2,
	    [this](Arguments arguments) { return CommandBook(arguments); });
	RegisterCommand(
	    "step",
	    "step [count|time]: advances the hosted world, by steps or a time such as 6h or 4d, stopping "
	    "when a journey ends, and reports what ran (default 1); a long run goes on beside the "
	    "console until it ends or stop",
	    0, 1, [this](Arguments arguments) { return CommandStep(arguments); });
	RegisterCommand(
	    "stop", "stop: ends the run of steps under way at the step it has reached, and reports it", 0,
	    0, [this](Arguments) { return CommandStop(); });
	RegisterCommand(
	    "connect",
	    "connect <host:port> <token>: plays on a server as the token's actor, the server's key "
	    "pinned from the server list",
	    2, 2, [this](Arguments arguments) { return CommandConnect(arguments[0], arguments[1]); });
	RegisterCommand(
	    "disconnect", "disconnect: leaves the server; the world goes on without you", 0, 0,
	    [this](Arguments) { return CommandDisconnect(); });
	const auto quit = [this](Arguments)
	{
		m_quitRequested = true;
		return std::string{"Exiting."};
	};
	RegisterCommand("quit", "quit: ends the session (Ctrl-D works too)", 0, 0, quit);
	RegisterCommand("exit", "exit: alias for quit", 0, 0, quit);
}


std::string ManifestConsole::CommandVersion()
{
	std::ostringstream line;
	line << "Manifest core development front-end, C++" << __cplusplus / 100;

	return line.str();
}


std::string ManifestConsole::CommandStatus()
{
	std::ostringstream status;
	status << "content " << m_contentSource << (m_configLoaded ? " (loaded)" : " (not loaded)") << "\n"
	       << "ages " << m_content.ages.size() << ", categories " << m_content.categories.size()
	       << ", items " << m_content.gameMode.items.size() << ", skills "
	       << m_content.gameMode.skills.size() << ", names " << sim::NameCount(m_content.names)
	       << " in " << m_content.names.size() << " pools\n"
	       << "sandbox: "
	       << (m_configLoaded ? SandboxLine(m_simulation) : std::string("no universe: run generate"))
	       << "\n"
	       << "sandbox skill tree: " << m_progression.Summary() << "\n"
	       << "hosted: "
	       << (m_pHosted ? std::format("step {}", *HostedStep()) : std::string("none: run host"))
	       << "\nconnected: "
	       << (!m_pRemote ? std::string{"no: run connect"}
	           : m_pRemote->Welcomed()
	               ? std::format("to {} as {}", m_link.endpoint, m_pRemote->Welcomed()->actorId)
	               : std::format(
	                     "{} to {}", m_outbox.Next() ? "reconnecting" : "connecting", m_link.endpoint));

	return status.str();
}


std::string ManifestConsole::CommandLoad(const std::string &source)
{
	const std::string target = source.empty() ? m_contentSource : source;
	const Jettison::Vfs::Mount mount{"manifest", target};
	Content::ContentSet content = Content::LoadContent({&mount, 1}, kGameMode);
	sim::ProgressionManager progression;
	std::string errorMessage;
	if (!progression.Build(content.gameMode.skills, errorMessage))
		throw std::runtime_error{errorMessage};

	// A failed reload preserves the working session. A successful one replaces all
	// configuration together and discards the universe generated from the previous data.
	progression.SetResources(20);
	m_content = std::move(content);
	m_progression = std::move(progression);
	m_simulation = {};
	m_contentSource = target;
	m_configLoaded = true;

	return std::format(
	    "Loaded {}: ages {}, categories {}, items {}, skills {}, names {} in {} pools, content "
	    "{:016x}.",
	    target, m_content.ages.size(), m_content.categories.size(), m_content.gameMode.items.size(),
	    m_content.gameMode.skills.size(), sim::NameCount(m_content.names), m_content.names.size(),
	    m_content.identity.fingerprint);
}


std::string ManifestConsole::CommandGenerate(Arguments arguments)
{
	if (!m_configLoaded)
	{
		throw std::runtime_error{"Run load first: the configuration is not loaded."};
	}

	sim::GenerateOptions options;
	options.civilisationCount = ParseCount(arguments, 0, 8, 1, 500);
	options.seed = ParseCount(arguments, 1, 1, 0, std::numeric_limits<unsigned>::max());

	std::string errorMessage;
	if (!m_simulation.Generate(
	        m_content.ages, m_content.categories, m_content.gameMode.items, m_content.names, options,
	        errorMessage))
	{
		throw std::runtime_error{errorMessage};
	}

	std::ostringstream result;
	result << "Generated " << m_simulation.GetCivilisations().size() << " civilisations with seed "
	       << options.seed << ", " << m_content.gameMode.items.size() << " goods.\n"
	       << SandboxLine(m_simulation);

	return result.str();
}


std::string ManifestConsole::CommandList()
{
	if (!m_simulation.IsGenerated())
	{
		throw std::runtime_error{"No universe: run generate first."};
	}

	std::ostringstream list;
	list << "id      name                      pool     age                   pop      "
	        "goods treasury\n";
	for (const auto &civ : m_simulation.GetCivilisations())
	{
		list << PadRight(civ.id, 8) << PadRight(civ.name, 24) << PadRight(civ.pool, 8)
		     << PadRight(civ.ageId, 22) << "pop " << PadRight(FormatNumber(civ.population), 7)
		     << " goods " << PadRight(std::to_string(civ.production.size()), 4) << " treasury "
		     << civ.treasury << "\n";
	}

	list << "population is in world units: demand and production are units of goods per day.\n";

	return list.str();
}


std::string ManifestConsole::CommandShow(const std::string &argument)
{
	if (argument.empty())
	{
		throw std::runtime_error{"Usage: show <Civ-01>"};
	}

	if (!m_simulation.IsGenerated())
	{
		throw std::runtime_error{"No universe: run generate first."};
	}

	const sim::Civilisation *civ = m_simulation.FindCivilisation(argument);
	if (civ == nullptr)
	{
		throw std::runtime_error{std::format("no civilisation '{}'", argument)};
	}

	return Described(*civ, m_simulation.GetItems().size());
}


std::string ManifestConsole::CommandPrices(Arguments arguments)
{
	if (!m_simulation.IsGenerated())
	{
		throw std::runtime_error{"No universe: run generate first."};
	}

	struct Priced
	{
		double ratio;
		std::string itemId;
		sim::Decimal basePrice;
		sim::Decimal price;
	};

	std::vector<Priced> priced;
	for (const auto &item : m_simulation.GetItems())
	{
		const sim::Decimal basePrice = sim::BasePrice(item.basePrice).value();
		if (basePrice <= 0)
		{
			continue;
		}

		const sim::Decimal price = m_simulation.GetPrice(item.itemId);

		priced.push_back({price.ToDouble() / basePrice.ToDouble(), item.itemId, basePrice, price});
	}

	std::sort(
	    priced.begin(), priced.end(),
	    [](const Priced &left, const Priced &right)
	    {
		    if (left.ratio != right.ratio)
		    {
			    return left.ratio > right.ratio;
		    }

		    return left.itemId < right.itemId;
	    });

	const std::size_t limit = ParseCount(arguments, 0, 10, 1, 1000);

	std::ostringstream table;
	table << "goods by market price over base price\n";
	for (std::size_t index = 0; index < std::min(limit, priced.size()); ++index)
	{
		const Priced &entry = priced[index];
		table << "  " << PadRight(entry.itemId, 26) << "base "
		      << PadRight(FormatNumber(entry.basePrice), 12) << "market "
		      << PadRight(FormatNumber(entry.price), 14) << "x" << FormatNumber(entry.ratio) << "\n";
	}

	// The scarce half of the table alone reads as if everything were unobtainium: the
	// cheap end is the other half of the market.
	if (priced.size() > limit + 5)
	{
		table << "  ... and the cheapest in demand\n";
		for (std::size_t index = priced.size() - 5; index < priced.size(); ++index)
		{
			const Priced &entry = priced[index];
			table << "  " << PadRight(entry.itemId, 26) << "base "
			      << PadRight(FormatNumber(entry.basePrice), 12) << "market "
			      << PadRight(FormatNumber(entry.price), 14) << "x" << FormatNumber(entry.ratio)
			      << "\n";
		}
	}

	return table.str();
}


std::string ManifestConsole::CommandPlan(Arguments arguments)
{
	if (!m_simulation.IsGenerated())
	{
		throw std::runtime_error{"No universe: run generate first."};
	}

	const std::size_t limit = ParseCount(arguments, 0, 10, 1, 100);
	const std::vector<sim::TradeRoute> routes = m_simulation.PlanTrade(static_cast<unsigned>(limit));

	if (routes.empty())
	{
		return "No route pays its freight: every market is flat. Run tick to move goods.";
	}

	std::ostringstream plan;
	plan << "best routes on tick " << m_simulation.GetTick() << "\n"
	     << "  ranked by profit, the spread less freight; the buyer pays the seller midway between\n  "
	     << PadRight("good", 24) << PadRight("seller", 9) << PadRight("buyer", 9) << PadRight("qty", 9)
	     << PadRight("buy at", 12) << PadRight("sell at", 12) << PadRight("payment", 12)
	     << PadRight("freight", 11) << "profit\n";
	for (const auto &route : routes)
	{
		plan << "  " << PadRight(route.itemId, 24) << PadRight(route.sellerId, 9)
		     << PadRight(route.buyerId, 9) << PadRight(FormatNumber(route.quantity), 9)
		     << PadRight(FormatNumber(route.unitSellPrice), 12)
		     << PadRight(FormatNumber(route.unitBuyPrice), 12)
		     << PadRight(FormatNumber(route.payment), 12) << PadRight(FormatNumber(route.freight), 11)
		     << FormatNumber(route.profit) << "\n";
	}

	return plan.str();
}


std::string ManifestConsole::CommandTick(Arguments arguments)
{
	if (!m_simulation.IsGenerated())
	{
		throw std::runtime_error{"No universe: run generate first."};
	}

	const unsigned ticks = ParseCount(arguments, 0, 1, 1, 1000);

	std::string errorMessage;
	for (unsigned index = 0; index < ticks; ++index)
	{
		if (!m_simulation.AdvanceTick(errorMessage))
		{
			throw std::runtime_error{errorMessage};
		}
	}

	std::ostringstream result;
	result << "Advanced " << ticks << " tick" << (ticks == 1 ? "" : "s") << ".\n"
	       << SandboxLine(m_simulation);

	return result.str();
}


std::string ManifestConsole::CommandSkills()
{
	if (!m_configLoaded)
	{
		throw std::runtime_error{"Run load first: the configuration is not loaded."};
	}

	std::ostringstream skills;
	skills << m_progression.Summary() << "\n";
	for (const auto &entry : m_progression.GetRegistry())
	{
		skills << "  " << m_progression.Describe(entry.first) << "\n";
	}

	return skills.str();
}


std::string ManifestConsole::CommandUpgrade(const std::string &argument)
{
	if (argument.empty())
	{
		throw std::runtime_error{"Usage: upgrade <skillId>"};
	}

	const sim::UpgradeOutcome outcome = m_progression.TryUpgrade(argument);
	if (outcome.result != sim::UpgradeResult::Success)
	{
		throw std::runtime_error{std::format("Cannot upgrade '{}': {}", argument, outcome.reason)};
	}

	return "Upgraded " + argument + " to tier " +
	       std::to_string(m_progression.GetCurrentTier(argument)) + "/" +
	       std::to_string(m_progression.GetMaxTiers(argument)) + ", " +
	       std::to_string(m_progression.GetResources()) + " resources left.";
}


std::optional<std::uint64_t> ManifestConsole::HostedStep() const
{
	if (!m_pHosted)
		return std::nullopt;
	return m_pHosted->World().Clock().Step();
}


Jettison::Host::Session &ManifestConsole::Hosted()
{
	if (!m_pHosted)
		throw std::runtime_error{"No hosted world: run host first."};
	return *m_pHosted;
}


std::string ManifestConsole::CommandHost(const std::string &scenario)
{
	if (m_run)
		throw std::runtime_error{"Stepping: stop first."};

	// A failed start keeps the hosted world there was; the replaced one shuts down with its requests.
	std::unique_ptr<Jettison::Host::Session> hosted = Host::Start({m_contentSource, {}, scenario});
	m_pHosted = std::move(hosted);
	m_unreported.clear();
	std::string hosting =
	    std::format("Hosting {} from {}, at step {}.", scenario, m_contentSource, *HostedStep());
	std::string scripts;
	for (const auto &[name, script] : Host::HostedServices(*m_pHosted).fleet.Content().policyScripts)
		scripts += std::format("{}{}", scripts.empty() ? " Policy scripts: " : ", ", name);
	return hosting + (scripts.empty() ? scripts : scripts + ".");
}


std::string ManifestConsole::CommandObserve(Arguments arguments)
{
	if (m_pRemote)
	{
		if (!arguments.empty())
			throw std::runtime_error{"Connected: observe shows only your own view; disconnect first."};
		if (!m_pRemote->Latest())
			return std::string{kNoSnapshot};
		return Describe(*m_pRemote->Latest(), m_pRemote->Welcomed()->actorId);
	}
	Jettison::Host::Session &hosted = Hosted();
	const Command::Actor actor =
	    arguments.empty() ? kHost : Command::Actor{Command::ActorKind::Principal, arguments[0]};
	return Describe(
	    Query::Observe(hosted.World(), Host::HostedServices(hosted).identities, actor), actor.id);
}


std::string ManifestConsole::CommandTenders(const std::string &venueId, Listing listing)
{
	constexpr std::array<std::string_view, 7> kListed{
	    "tenders",  "freight",         "receipts offered", "forward contracts offered",
	    "auctions", "loans asked for", "passengers"};
	if (m_pRemote)
	{
		if (venueId.size() > Remote::kMaxVenueIdBytes)
			throw std::runtime_error{"No venue's ID is so long."};
		m_watched = venueId;
		(listing == Listing::Freight      ? m_freightAwaited
		 : listing == Listing::Passengers ? m_passengersAwaited
		 : listing == Listing::Receipts   ? m_receiptsAwaited
		 : listing == Listing::Forwards   ? m_forwardsAwaited
		 : listing == Listing::Auctions   ? m_auctionsAwaited
		 : listing == Listing::Loans      ? m_loansAwaited
		                                  : m_tendersAwaited) = true;
		return std::format(
		    "Asked the server for the {} at {}.", kListed[static_cast<std::size_t>(listing)], venueId);
	}
	Jettison::Host::Session &hosted = Hosted();
	const Query::Snapshot snapshot =
	    Query::Observe(hosted.World(), Host::HostedServices(hosted).identities, kHost, venueId);
	return listing == Listing::Freight      ? DescribeFreightAt(snapshot)
	       : listing == Listing::Passengers ? DescribePassengersAt(snapshot)
	       : listing == Listing::Receipts   ? DescribeReceiptsAt(snapshot)
	       : listing == Listing::Forwards   ? DescribeForwardsAt(snapshot)
	       : listing == Listing::Auctions   ? DescribeAuctionsAt(snapshot)
	       : listing == Listing::Loans      ? DescribeLoansAt(snapshot)
	                                        : DescribeWatched(snapshot);
}


std::string ManifestConsole::Admit(
    const Command::Actor &actor, std::string_view command, std::uint32_t version,
    std::span<const std::byte> payload)
{
	Jettison::Host::Session &hosted = Hosted();
	Command::Requests &requests = Host::HostedServices(hosted).requests;
	const std::uint64_t sequence = requests.NextSequence(actor);
	const Command::Receipt receipt =
	    requests.Admit(hosted.World(), actor, sequence, std::string{command}, version, payload);
	if (receipt.status == Command::Receipt::Status::Refused)
		return std::format("Refused: {}.", Jettison::Reflect::EnumName(receipt.result));
	m_unreported.emplace_back(actor, sequence);
	return std::format(
	    "Queued {}'s request {} in order {}: it runs at the next step.", actor.id, sequence,
	    receipt.order);
}


std::string ManifestConsole::Send(
    std::string_view command, std::uint32_t version, std::span<const std::byte> payload)
{
	// Kept until heard complete or refused. One that cannot be sent now, the connection lost, is sent
	// once reconnected.
	const std::optional<Remote::Outbox::Sent> sent =
	    m_outbox.Send(*m_pRemote, command, version, payload);
	if (!sent)
		throw std::runtime_error{"Not connected yet: wait for the welcome."};
	return sent->sent ? std::format("Sent request {} to the server.", sent->sequence)
	                  : std::format("Kept request {}: it is sent once reconnected.", sent->sequence);
}


std::string ManifestConsole::CommandProvision(
    const std::string &principalId, const std::string &companyName, const std::string &shipName)
{
	using Jettison::Serialise::BinaryArchive;
	const std::vector<std::byte> payload = BinaryArchive::Write(
	    Company::Provision{principalId, principalId, companyName, shipName},
	    Jettison::Serialise::FormatVersion{Company::kVersion});
	return m_pRemote ? Send(Company::kProvision, Company::kVersion, payload)
	                 : Admit(kHost, Company::kProvision, Company::kVersion, payload);
}


ManifestConsole::Arguments ManifestConsole::Operands(
    Arguments arguments, std::size_t first, std::size_t count, std::string_view usage) const
{
	const std::size_t start = m_pRemote ? first : first + 1;
	if (arguments.size() != start + count)
		throw std::runtime_error{std::format(
		    "usage: {}", m_pRemote ? std::format("{}, as you, when connected", usage) : usage)};
	return arguments.subspan(start);
}


ManifestConsole::Arguments ManifestConsole::Operands(
    Arguments arguments, std::size_t first, std::string_view head,
    std::span<const std::string_view> names, std::size_t optional) const
{
	const std::size_t start = m_pRemote ? first : first + 1;
	const std::size_t required = names.size() - optional;
	std::string usage{head};
	if (!m_pRemote)
		usage += " <principal>";
	for (std::size_t index = 0; index < names.size(); ++index)
		usage +=
		    index < required ? std::format(" <{}>", names[index]) : std::format(" [{}]", names[index]);
	const std::size_t given = arguments.size() > start ? arguments.size() - start : 0;
	return Operands(arguments, first, std::clamp(given, required, names.size()), usage);
}


std::string ManifestConsole::Queue(
    Arguments arguments, std::size_t first, std::string_view command, std::uint32_t version,
    std::span<const std::byte> payload)
{
	return m_pRemote
	           ? Send(command, version, payload)
	           : Admit({Command::ActorKind::Principal, arguments[first]}, command, version, payload);
}


std::string ManifestConsole::CommandCargo(Arguments arguments)
{
	if (arguments[0] != "load" && arguments[0] != "unload")
		throw std::runtime_error{std::format("expected load or unload, got '{}'", arguments[0])};
	const Arguments operands = Operands(
	    arguments, 1, 4,
	    m_pRemote ? "cargo load|unload <ship> <venue> <item> <totes>"
	              : "cargo load|unload <principal> <ship> <venue> <item> <totes>");
	using Jettison::Serialise::BinaryArchive;
	const std::string_view command = arguments[0] == "load" ? Company::kLoad : Company::kUnload;
	const std::vector<std::byte> payload = BinaryArchive::Write(
	    Company::Move{
	        operands[0], operands[1], operands[2],
	        ParseCount(operands, 3, 0, 1, std::numeric_limits<unsigned>::max())},
	    Jettison::Serialise::FormatVersion{Company::kVersion});
	return Queue(arguments, 1, command, Company::kVersion, payload);
}


std::string ManifestConsole::CommandTrade(Arguments arguments)
{
	const bool consign = arguments[0] == "consign";
	if (arguments[0] != "buy" && arguments[0] != "sell" && !consign)
		throw std::runtime_error{std::format("expected buy, sell or consign, got '{}'", arguments[0])};
	const Arguments operands = Operands(
	    arguments, 1, 4,
	    m_pRemote ? "trade buy|sell|consign <venue> <item> <totes> <price>"
	              : "trade buy|sell|consign <principal> <venue> <item> <totes> <price>");
	const std::int64_t price = ParsePrice(operands[3]);
	const std::uint64_t totes = ParseCount(operands, 2, 0, 1, std::numeric_limits<unsigned>::max());
	if (consign)
		return Queue(
		    arguments, 1, Trade::kConsign, Trade::kVersion,
		    Encode(Trade::Consign{operands[0], operands[1], totes, price}, Trade::kVersion));
	return Queue(
	    arguments, 1, Trade::kPlace, Trade::kVersion,
	    Encode(
	        Trade::Place{
	            operands[0], operands[1], arguments[0] == "buy" ? World::Side::Buy : World::Side::Sell,
	            totes, price},
	        Trade::kVersion));
}


std::string ManifestConsole::CommandCancel(Arguments arguments)
{
	const Arguments operands =
	    Operands(arguments, 0, 1, m_pRemote ? "cancel <order>" : "cancel <principal> <order>");
	using Jettison::Serialise::BinaryArchive;
	const std::vector<std::byte> payload = BinaryArchive::Write(
	    Trade::Cancel{operands[0]}, Jettison::Serialise::FormatVersion{Trade::kVersion});
	return Queue(arguments, 0, Trade::kCancel, Trade::kVersion, payload);
}


std::string ManifestConsole::CommandLeaveGate(Arguments arguments)
{
	const Arguments operands = Operands(
	    arguments, 0, 1, m_pRemote ? "leave <ship>" : "leave <principal> <ship>");
	using Jettison::Serialise::BinaryArchive;
	const std::vector<std::byte> payload = BinaryArchive::Write(
	    Travel::LeaveGate{operands[0]},
	    Jettison::Serialise::FormatVersion{Travel::kLeaveGateVersion});
	return Queue(arguments, 0, Travel::kLeaveGate, Travel::kLeaveGateVersion, payload);
}


std::string ManifestConsole::CommandReport(Arguments arguments)
{
	const Arguments operands =
	    Operands(arguments, 0, 1, m_pRemote ? "report <venue>" : "report <principal> <venue>");
	const auto seen = SnapshotFor(m_pRemote ? std::string{} : arguments[0]);
	if (!seen)
		return std::string{kNoSnapshot};
	if (seen->first.companies.empty())
		throw std::runtime_error{"You have no company to buy a report for."};
	return Queue(
	    arguments, 0, Trade::kBuyReport, Trade::kVersion,
	    Encode(
	        Trade::BuyReport{seen->first.companies.front().companyId, operands[0]}, Trade::kVersion));
}


std::string ManifestConsole::CommandTravel(Arguments arguments)
{
	constexpr std::size_t kLeast = 2;
	constexpr std::size_t kMost = 4;

	// A tenth of g, in the Decimal's raw millionths.
	constexpr std::int64_t kRawTenthG = 100000;
	constexpr std::int64_t kRawPerMilliG = 1000;
	const std::size_t given = arguments.size() - (m_pRemote ? 0 : 1);
	const Arguments operands = Operands(
	    arguments, 0, std::clamp(given, kLeast, kMost),
	    m_pRemote ? "travel <ship> <venue> [thrust%] [g]"
	              : "travel <principal> <ship> <venue> [thrust%] [g]");
	Travel::Travel travel{operands[0], operands[1]};
	travel.thrustBps =
	    ParseCount(operands, 2, kPercent, 1, kPercent) * (Travel::kFullThrustBps / kPercent);
	if (operands.size() > 3)
	{
		const std::optional<sim::Decimal> g = sim::Decimal::TryParse(operands[3]);
		if (!g || g->Raw() <= 0 || g->Raw() % kRawTenthG != 0 ||
		    g->Raw() / kRawPerMilliG > std::numeric_limits<std::uint32_t>::max())
			throw std::runtime_error{std::format(
			    "expected an acceleration in tenths of g such as 0.5, got '{}'", operands[3])};
		travel.accelerationMilliG = static_cast<std::uint32_t>(g->Raw() / kRawPerMilliG);
	}
	using Jettison::Serialise::BinaryArchive;
	const std::vector<std::byte> payload =
	    BinaryArchive::Write(travel, Jettison::Serialise::FormatVersion{Travel::kVersion});
	return Queue(arguments, 0, Travel::kTravel, Travel::kVersion, payload);
}


std::string ManifestConsole::CommandService(Arguments arguments)
{
	const std::map<std::string_view, std::string_view> commands{
	    {"refill", Company::kRefill}, {"replace", Company::kReplace}, {"exchange", Company::kExchange}};
	const auto command = commands.find(arguments[0]);
	if (command == commands.end())
		throw std::runtime_error{
		    std::format("expected refill, replace or exchange, got '{}'", arguments[0])};
	const Arguments operands = Operands(
	    arguments, 1, 1,
	    m_pRemote ? "service refill|replace|exchange <ship>"
	              : "service refill|replace|exchange <principal> <ship>");
	using Jettison::Serialise::BinaryArchive;
	const std::vector<std::byte> payload = BinaryArchive::Write(
	    Company::Service{operands[0]}, Jettison::Serialise::FormatVersion{Company::kVersion});
	return Queue(arguments, 1, command->second, Company::kVersion, payload);
}


std::int64_t ManifestConsole::UpgradeQuote(
    const std::string &principalId, const std::string &shipId, const std::string &offerId)
{
	const auto seen = SnapshotFor(principalId);
	if (!seen)
		return 0;
	const auto &[snapshot, pContent] = *seen;
	const auto offer = std::ranges::find(pContent->offers, offerId, &Content::OfferDefinition::offerId);
	for (const Query::CompanyView &company : snapshot.companies)
	{
		const auto ship = std::ranges::find(company.ships, shipId, &Query::ShipView::shipId);
		if (ship == company.ships.end() || offer == pContent->offers.end())
			continue;
		const auto market = std::ranges::find(
		    snapshot.markets, ship->dockedAt,
		    [](const Query::MarketView &each) { return each.report.venueId; });
		if (market == snapshot.markets.end())
			continue;
		const auto station =
		    std::ranges::find(snapshot.stations, ship->dockedAt, &Query::StationView::venueId);
		const std::vector<World::Fitting> upgrades =
		    station != snapshot.stations.end() ? station->upgrades : std::vector<World::Fitting>{};
		return Company::UpgradePrice(*pContent, *offer, upgrades, market->fees.upgradeShareBps).price;
	}
	return 0;
}


std::string ManifestConsole::CommandFit(Arguments arguments)
{
	const Arguments operands = Operands(
	    arguments, 0, 3,
	    m_pRemote ? "fit <ship> <offer> <tier>" : "fit <principal> <ship> <offer> <tier>");
	using Jettison::Serialise::BinaryArchive;
	const std::vector<std::byte> payload = BinaryArchive::Write(
	    Company::Upgrade{
	        operands[0], operands[1],
	        ParseCount(operands, 2, 0, 1, std::numeric_limits<unsigned>::max()),
	        UpgradeQuote(m_pRemote ? std::string{} : arguments[0], operands[0], operands[1])},
	    Jettison::Serialise::FormatVersion{Company::kVersion});
	return Queue(arguments, 0, Company::kUpgrade, Company::kVersion, payload);
}


std::int64_t ManifestConsole::HullQuote(
    const std::string &principalId, const std::string &venueId, const std::string &hullId)
{
	const auto seen = SnapshotFor(principalId);
	if (!seen)
		return 0;
	const auto &[snapshot, pContent] = *seen;
	const Content::ShipClassSpec *pHull = Content::FindHull(*pContent, hullId);
	const auto market = std::ranges::find(
	    snapshot.markets, venueId, [](const Query::MarketView &each) { return each.report.venueId; });
	return pHull && pHull->price && market != snapshot.markets.end()
	           ? Company::HullPrice(*pContent, *pHull, market->fees.shipShareBps).price
	           : 0;
}


std::string ManifestConsole::CommandShip(Arguments arguments)
{
	const std::string &verb = arguments[0];
	if (verb == "sell")
	{
		constexpr std::array<std::string_view, 1> kShip{"ship"};
		return Queue(
		    arguments, 1, Company::kSellShip, Company::kVersion,
		    Encode(
		        Company::SellShip{Operands(arguments, 1, "ship sell", kShip, 0)[0]},
		        Company::kVersion));
	}
	constexpr std::array<std::string_view, 2> kNaming{"ship", "name"};
	if (verb == "rename")
	{
		const Arguments o = Operands(arguments, 1, "ship rename", kNaming, 0);
		return Queue(
		    arguments, 1, Company::kRenameShip, Company::kVersion,
		    Encode(Company::RenameShip{o[0], o[1]}, Company::kVersion));
	}
	if (verb == "moderate")
	{
		if (arguments.size() != 1 + kNaming.size())
			throw std::runtime_error{"usage: ship moderate <ship> <name>"};
		const std::vector<std::byte> payload =
		    Encode(Company::RenameShip{arguments[1], arguments[2]}, Company::kVersion);
		return m_pRemote ? Send(Company::kModerateShipName, Company::kVersion, payload)
		                 : Admit(kHost, Company::kModerateShipName, Company::kVersion, payload);
	}
	if (verb != "buy")
		throw std::runtime_error{std::format("expected buy, sell, rename or moderate, got '{}'", verb)};
	constexpr std::array<std::string_view, 3> kNames{"venue", "hull", "name"};
	const Arguments o = Operands(arguments, 1, "ship buy", kNames, 1);
	return Queue(
	    arguments, 1, Company::kBuyShip, Company::kVersion,
	    Encode(
	        Company::BuyShip{
	            o[0], o[1], HullQuote(m_pRemote ? std::string{} : arguments[1], o[0], o[1]),
	            o.size() > 2 ? o[2] : std::string{}},
	        Company::kVersion));
}


std::string ManifestConsole::CommandPolicy(Arguments arguments)
{
	constexpr std::array<std::string_view, 10> kNames{"ship",    "on|off", "target",  "allowance",
	                                                  "thrust%", "on|off", "margin%", "influence",
	                                                  "on|off",  "script"};
	constexpr std::size_t kOptional = 6;

	// Far past any trade there is.
	constexpr unsigned kMostMarginPercent = 100'000;
	const Arguments operands = Operands(arguments, 0, "policy", kNames, kOptional);
	World::Policy policy;
	policy.enabled = ParseSwitch(operands[1]);
	policy.targetProfit = ParseCredits(operands[2]);
	policy.lossAllowance = ParseCredits(operands[3]);
	policy.thrustBps = ParseCount(operands, 4, 0, 0, kPercent) * kBpsPerPercent;
	policy.contracts = operands.size() > 5 && ParseSwitch(operands[5]);
	policy.leastMarginBps = ParseCount(operands, 6, 0, 0, kMostMarginPercent) * kBpsPerPercent;
	policy.influence = operands.size() > 7 ? ParseCredits(operands[7]) : 0;
	policy.scouting = operands.size() > 8 && ParseSwitch(operands[8]);
	policy.script = operands.size() > 9 ? operands[9] : std::string{};
	return Queue(
	    arguments, 0, Policy::kSet, Policy::kVersion,
	    Encode(
	        Policy::Set{
	            operands[0], policy.enabled, policy.targetProfit, policy.lossAllowance,
	            policy.thrustBps, policy.contracts, policy.leastMarginBps, policy.influence,
	            policy.scouting, policy.script},
	        Policy::kVersion));
}


std::string ManifestConsole::CommandRoute(Arguments arguments)
{
	const std::size_t first = m_pRemote ? 0 : 1;
	Policy::SetRoute route;
	const Arguments operands = arguments.subspan(std::min(first, arguments.size()));
	const auto word = [&operands](std::size_t at) -> const std::string &
	{
		if (at >= operands.size())
			throw std::runtime_error{"usage: route [principal] <ship> off|<stops>, each stop <venue> "
			                         "buy <item> <totes> <price> "
			                         "or <venue> sell <item> <price>"};
		return operands[at];
	};
	route.shipId = word(0);
	const bool off = word(1) == "off" && operands.size() == 2;
	for (std::size_t at = off ? 2 : 1; at < operands.size();)
	{
		World::RouteStop &stop = route.stops.emplace_back();
		stop.venueId = word(at++);
		const std::string &verb = word(at++);
		if (verb != "buy" && verb != "sell")
			throw std::runtime_error{std::format("expected buy or sell, got '{}'", verb)};
		stop.side = verb == "buy" ? World::Side::Buy : World::Side::Sell;
		stop.itemId = word(at++);
		if (stop.side == World::Side::Buy)
		{
			(void)word(at);
			stop.totes = ParseCount(operands, at++, 0, 1, kMostCount);
		}
		stop.price = ParsePrice(word(at++));
	}
	return Queue(
	    arguments, 0, Policy::kSetRoute, Policy::kRouteVersion, Encode(route, Policy::kRouteVersion));
}


std::string ManifestConsole::CommandRefuel(Arguments arguments)
{
	constexpr std::array<std::string_view, 2> kNames{"ship", "on|off|call"};
	const Arguments operands = Operands(arguments, 0, "refuel", kNames, 0);
	if (operands[1] == "call")
		return Queue(
		    arguments, 0, Travel::kCallFuel, Travel::kCallFuelVersion,
		    Encode(Travel::CallFuel{operands[0]}, Travel::kCallFuelVersion));
	return Queue(
	    arguments, 0, Company::kSetRefuel, Company::kVersion,
	    Encode(Company::SetRefuel{operands[0], ParseSwitch(operands[1])}, Company::kVersion));
}


std::string ManifestConsole::CommandInsure(Arguments arguments)
{
	constexpr std::array<std::string_view, 2> kNames{"ship", "never|once|always|claim"};
	const Arguments operands = Operands(arguments, 0, "insure", kNames, 0);
	if (operands[1] == "claim")
		return Queue(
		    arguments, 0, Travel::kClaimInsurance, Travel::kInsuranceVersion,
		    Encode(Travel::ClaimInsurance{operands[0]}, Travel::kInsuranceVersion));
	const std::map<std::string_view, World::Insure> kChoices{
	    {"never", World::Insure::Never},
	    {"once", World::Insure::Once},
	    {"always", World::Insure::Always}};
	const auto chosen = kChoices.find(operands[1]);
	if (chosen == kChoices.end())
		throw std::runtime_error{
		    std::format("expected never, once, always or claim, got '{}'", operands[1])};
	return Queue(
	    arguments, 0, Travel::kSetInsurance, Travel::kInsuranceVersion,
	    Encode(Travel::SetInsurance{operands[0], chosen->second}, Travel::kInsuranceVersion));
}


std::string ManifestConsole::CommandFees(Arguments arguments)
{
	constexpr std::array<std::string_view, 7> kHead{
	    "venue",          "occupant fee", "arrears rate bps", "upgrade share bps",
	    "ship share bps", "handling bps", "haul bps"};
	constexpr std::array<std::string_view, 3> kClass{"class", "docking", "berth"};
	const std::size_t given = arguments.size() - (m_pRemote ? 0 : 1);
	const std::size_t classes = given > kHead.size() ? (given - kHead.size()) / kClass.size() : 0;
	std::vector<std::string_view> names{kHead.begin(), kHead.end()};
	for (std::size_t each = 0; each < std::max<std::size_t>(classes, 1); ++each)
		names.insert(names.end(), kClass.begin(), kClass.end());

	// A count that is not the head and whole classes is the usage, not a guess.
	const Arguments operands = Operands(arguments, 0, "fees", names, 0);
	World::Fees fees;
	fees.berthPerOccupantHour = ParseCredits(operands[1]);
	const auto bps = [&operands](std::size_t at)
	{
		return static_cast<int>(
		    ParseCount(operands, at, 0, 0, static_cast<unsigned>(std::numeric_limits<int>::max())));
	};
	fees.arrearsRateBps = bps(2);
	fees.upgradeShareBps = bps(3);
	fees.shipShareBps = bps(4);
	fees.handlingBps = bps(5);
	fees.haulBps = bps(6);
	for (std::size_t at = kHead.size(); at < operands.size(); at += kClass.size())
		fees.classes.push_back(
		    {operands[at], ParseCredits(operands[at + 1]), ParseCredits(operands[at + 2])});
	return Queue(
	    arguments, 0, Company::kSetFees, Company::kVersion,
	    Encode(Company::SetFees{operands[0], std::move(fees)}, Company::kVersion));
}


std::string ManifestConsole::CommandFound(Arguments arguments)
{
	constexpr std::array<std::string_view, 3> kNames{"region", "company", "name"};
	const Arguments operands = Operands(arguments, 0, "found", kNames, 0);
	return Queue(
	    arguments, 0, Company::kFound, Company::kVersion,
	    Encode(Company::Found{operands[0], operands[1], operands[2]}, Company::kVersion));
}


std::string ManifestConsole::CommandAccount(Arguments arguments)
{
	const bool named = arguments.size() >= 2 && arguments[0] == "--tokens";
	const std::vector<std::string_view> words(arguments.begin() + (named ? 2 : 0), arguments.end());
	const std::optional<Remote::AccountCommand> command = Remote::ParseAccountCommand(words);
	if (!command)
		throw std::runtime_error{
		    std::format("usage: account [--tokens <file>] one of\n{}", Remote::kAccountUsage)};
	const std::filesystem::path path =
	    named ? std::filesystem::path{arguments[1]} : Host::DefaultTokens();
	try
	{
		return Remote::RunAccountCommand(path, *command);
	}
	catch (const std::invalid_argument &refused)
	{
		throw std::runtime_error{std::format("account {}: refused, {}", command->verb, refused.what())};
	}
}


std::string ManifestConsole::CommandBuy(Arguments arguments)
{
	constexpr std::array<std::string_view, 3> kNames{"region", "company", "most"};
	const Arguments operands = Operands(arguments, 0, "buy", kNames, 0);
	return Queue(
	    arguments, 0, Company::kBuy, Company::kVersion,
	    Encode(Company::Buy{operands[0], operands[1], ParseCredits(operands[2])}, Company::kVersion));
}


std::string ManifestConsole::CommandLobby(Arguments arguments)
{
	constexpr std::array<std::string_view, 3> kNames{"region", "company", "quota bps"};
	const Arguments o = Operands(arguments, 0, "lobby", kNames, 0);
	return Queue(
	    arguments, 0, Company::kLobby, Company::kVersion,
	    Encode(
	        Company::Lobby{
	            o[0], o[1],
	            static_cast<int>(
	                ParseCount(o, 2, 0, 0, static_cast<unsigned>(std::numeric_limits<int>::max())))},
	        Company::kVersion));
}


std::string ManifestConsole::CommandTender(Arguments arguments)
{
	namespace Pro = Procurement;
	const std::string &verb = arguments[0];
	const auto operands =
	    [&](std::string_view named, std::span<const std::string_view> names, std::size_t optional = 0)
	{ return Operands(arguments, 1, std::format("tender {}", named), names, optional); };
	const auto queue = [&](std::string_view command, const auto &payload)
	{ return Queue(arguments, 1, command, Pro::kVersion, Encode(payload, Pro::kVersion)); };
	if (verb == "publish")
	{
		constexpr std::array<std::string_view, 8> kNames{
		    "region", "project", "item", "venue", "totes", "budget", "bid days", "delivery days"};
		const Arguments o = operands(verb, kNames);
		return queue(
		    Pro::kPublish,
		    Pro::Publish{
		        o[0], o[1], o[2], o[3], ParseCount(o, 4, 0, 1, kMostCount), ParseCredits(o[5]),
		        ParseCount(o, 6, 0, 1, kMostCount), ParseCount(o, 7, 0, 1, kMostCount)});
	}
	if (verb == "cancel" || verb == "abandon")
	{
		constexpr std::array<std::string_view, 1> kNames{"tender"};
		const Arguments o = operands(verb, kNames);
		return verb == "cancel" ? queue(Pro::kCancel, Pro::Cancel{o[0]})
		                        : queue(Pro::kAbandon, Pro::Abandon{o[0]});
	}
	if (verb == "bid")
	{
		constexpr std::array<std::string_view, 5> kNames{
		    "tender", "company", "total", "revision", "influence"};
		const Arguments o = operands(verb, kNames, 2);
		return queue(
		    Pro::kBid, Pro::Bid{
		                   o[0], o[1], ParseCredits(o[2]), ParseCount(o, 3, 0, 0, kMostCount),
		                   o.size() > 4 ? ParseCredits(o[4]) : 0});
	}
	if (verb == "withdraw")
	{
		constexpr std::array<std::string_view, 2> kNames{"tender", "company"};
		const Arguments o = operands(verb, kNames);
		return queue(Pro::kWithdraw, Pro::Withdraw{o[0], o[1]});
	}
	if (verb == "deliver")
	{
		constexpr std::array<std::string_view, 2> kNames{"tender", "ship"};
		const Arguments o = operands(verb, kNames);
		return queue(Pro::kDeliver, Pro::Deliver{o[0], o[1]});
	}
	throw std::runtime_error{
	    std::format("expected publish, cancel, bid, withdraw, deliver or abandon, got '{}'", verb)};
}


std::string ManifestConsole::CommandFreight(Arguments arguments)
{
	namespace Fr = Freight;
	const std::string &verb = arguments[0];
	if (verb == "list")
	{
		if (arguments.size() != 2)
			throw std::runtime_error{"usage: freight list <venue>"};
		return CommandTenders(arguments[1], Listing::Freight);
	}
	const auto operands =
	    [&](std::string_view named, std::span<const std::string_view> names, std::size_t optional = 0)
	{ return Operands(arguments, 1, std::format("freight {}", named), names, optional); };
	const auto queue = [&](std::string_view command, const auto &payload)
	{ return Queue(arguments, 1, command, Fr::kVersion, Encode(payload, Fr::kVersion)); };
	if (verb == "post")
	{
		constexpr std::array<std::string_view, 8> kNames{"company",     "item",         "origin",
		                                                 "destination", "totes",        "most fee",
		                                                 "bid days",    "delivery days"};
		const Arguments o = operands(verb, kNames);
		return queue(
		    Fr::kPost,
		    Fr::Post{
		        o[0], o[1], o[2], o[3], ParseCount(o, 4, 0, 1, kMostCount), ParseCredits(o[5]),
		        ParseCount(o, 6, 0, 1, kMostCount), ParseCount(o, 7, 0, 1, kMostCount)});
	}
	if (verb == "cancel" || verb == "abandon")
	{
		constexpr std::array<std::string_view, 1> kNames{"freight"};
		const Arguments o = operands(verb, kNames);
		return verb == "cancel" ? queue(Fr::kCancel, Fr::Cancel{o[0]})
		                        : queue(Fr::kAbandon, Fr::Abandon{o[0]});
	}
	if (verb == "bid")
	{
		constexpr std::array<std::string_view, 4> kNames{"freight", "company", "fee", "revision"};
		const Arguments o = operands(verb, kNames, 1);
		return queue(
		    Fr::kBid, Fr::Bid{o[0], o[1], ParseCredits(o[2]), ParseCount(o, 3, 0, 0, kMostCount)});
	}
	if (verb == "withdraw")
	{
		constexpr std::array<std::string_view, 2> kNames{"freight", "company"};
		const Arguments o = operands(verb, kNames);
		return queue(Fr::kWithdraw, Fr::Withdraw{o[0], o[1]});
	}
	if (verb == "collect" || verb == "deliver")
	{
		constexpr std::array<std::string_view, 2> kNames{"freight", "ship"};
		const Arguments o = operands(verb, kNames);
		return verb == "collect" ? queue(Fr::kCollect, Fr::Collect{o[0], o[1]})
		                         : queue(Fr::kDeliver, Fr::Deliver{o[0], o[1]});
	}
	throw std::runtime_error{std::format(
	    "expected post, cancel, bid, withdraw, collect, deliver, abandon or list, got '{}'", verb)};
}


std::string ManifestConsole::CommandPassengers(Arguments arguments)
{
	const std::string &verb = arguments[0];
	if (verb == "list")
	{
		if (arguments.size() != 2)
			throw std::runtime_error{"usage: passengers list <venue>"};
		return CommandTenders(arguments[1], Listing::Passengers);
	}
	if (verb != "board" && verb != "putoff")
		throw std::runtime_error{std::format("expected board, putoff or list, got '{}'", verb)};
	constexpr std::array<std::string_view, 2> kNames{"party", "ship"};
	const Arguments o = Operands(arguments, 1, std::format("passengers {}", verb), kNames, 0);
	constexpr std::uint32_t kVersion = Travel::kPassengersVersion;
	return verb == "board" ? Queue(
	                             arguments, 1, Travel::kBoard, kVersion,
	                             Encode(Travel::Board{o[0], o[1]}, kVersion))
	                       : Queue(
	                             arguments, 1, Travel::kPutOff, kVersion,
	                             Encode(Travel::PutOff{o[0], o[1]}, kVersion));
}


std::string ManifestConsole::CommandReceipt(Arguments arguments)
{
	const std::string &verb = arguments[0];
	if (verb == "list")
	{
		if (arguments.size() != 2)
			throw std::runtime_error{"usage: receipt list <venue>"};
		return CommandTenders(arguments[1], Listing::Receipts);
	}
	const auto operands = [&](std::string_view named, std::span<const std::string_view> names)
	{ return Operands(arguments, 1, std::format("receipt {}", named), names, 0); };
	const auto queue = [&](std::string_view command, const auto &payload)
	{ return Queue(arguments, 1, command, Trade::kVersion, Encode(payload, Trade::kVersion)); };
	if (verb == "issue")
	{
		constexpr std::array<std::string_view, 3> kNames{"venue", "item", "totes"};
		const Arguments o = operands(verb, kNames);
		return queue(
		    Trade::kIssueWarrant, Trade::IssueWarrant{o[0], o[1], ParseCount(o, 2, 0, 1, kMostCount)});
	}
	if (verb == "offer")
	{
		constexpr std::array<std::string_view, 2> kNames{"receipt", "price"};
		const Arguments o = operands(verb, kNames);
		return queue(Trade::kOfferWarrant, Trade::OfferWarrant{o[0], ParseCredits(o[1])});
	}
	if (verb == "buy")
	{
		constexpr std::array<std::string_view, 3> kNames{"receipt", "totes", "price"};
		const Arguments o = operands(verb, kNames);
		return queue(
		    Trade::kBuyWarrant,
		    Trade::BuyWarrant{o[0], ParseCount(o, 1, 0, 1, kMostCount), ParseCredits(o[2])});
	}
	if (verb == "collect")
	{
		constexpr std::array<std::string_view, 2> kNames{"receipt", "totes"};
		const Arguments o = operands(verb, kNames);
		return queue(
		    Trade::kCollectWarrant, Trade::CollectWarrant{o[0], ParseCount(o, 1, 0, 1, kMostCount)});
	}
	throw std::runtime_error{
	    std::format("expected issue, offer, buy, collect or list, got '{}'", verb)};
}


std::string ManifestConsole::CommandForward(Arguments arguments)
{
	const std::string &verb = arguments[0];
	if (verb == "list")
	{
		if (arguments.size() != 2)
			throw std::runtime_error{"usage: forward list <venue>"};
		return CommandTenders(arguments[1], Listing::Forwards);
	}
	const auto operands = [&](std::span<const std::string_view> names)
	{ return Operands(arguments, 1, std::format("forward {}", verb), names, 0); };
	const auto queue = [&](std::string_view command, const auto &payload)
	{ return Queue(arguments, 1, command, Trade::kVersion, Encode(payload, Trade::kVersion)); };
	if (verb == "sell" || verb == "buy")
	{
		constexpr std::array<std::string_view, 5> kNames{"venue", "item", "totes", "price", "days"};
		const Arguments o = operands(kNames);
		return queue(
		    Trade::kOfferForward,
		    Trade::OfferForward{
		        o[0], o[1], ParseCount(o, 2, 0, 1, kMostCount), ParseCredits(o[3]),
		        static_cast<std::uint32_t>(
		            ParseCount(o, 4, 0, 1, std::numeric_limits<std::uint32_t>::max())),
		        verb == "sell"});
	}
	if (verb == "accept")
	{
		constexpr std::array<std::string_view, 4> kNames{"contract", "totes", "price", "due step"};
		const Arguments o = operands(kNames);
		return queue(
		    Trade::kAcceptForward, Trade::AcceptForward{
		                               o[0], ParseCount(o, 1, 0, 1, kMostCount), ParseCredits(o[2]),
		                               ParseCount(o, 3, 0, 1, kMostCount)});
	}
	if (verb == "withdraw")
	{
		constexpr std::array<std::string_view, 1> kNames{"contract"};
		return queue(Trade::kWithdrawForward, Trade::WithdrawForward{operands(kNames)[0]});
	}
	if (verb == "deliver")
	{
		constexpr std::array<std::string_view, 2> kNames{"contract", "receipt"};
		const Arguments o = operands(kNames);
		return queue(Trade::kDeliverForward, Trade::DeliverForward{o[0], o[1]});
	}
	throw std::runtime_error{
	    std::format("expected sell, buy, accept, withdraw, deliver or list, got '{}'", verb)};
}


std::string ManifestConsole::CommandAuction(Arguments arguments)
{
	const std::string &verb = arguments[0];
	if (verb == "list")
	{
		if (arguments.size() != 2)
			throw std::runtime_error{"usage: auction list <venue>"};
		return CommandTenders(arguments[1], Listing::Auctions);
	}
	if (verb != "bid")
		throw std::runtime_error{std::format("expected bid or list, got '{}'", verb)};
	constexpr std::array<std::string_view, 2> kNames{"auction", "credits"};
	const Arguments o = Operands(arguments, 1, "auction bid", kNames, 0);
	return Queue(
	    arguments, 1, Trade::kBidAuction, Trade::kVersion,
	    Encode(Trade::BidAuction{o[0], ParseCredits(o[1])}, Trade::kVersion));
}


std::string ManifestConsole::CommandLoan(Arguments arguments)
{
	const std::string &verb = arguments[0];
	if (verb == "list")
	{
		if (arguments.size() != 2)
			throw std::runtime_error{"usage: loan list <venue>"};
		return CommandTenders(arguments[1], Listing::Loans);
	}
	const auto operands = [&](std::span<const std::string_view> names)
	{ return Operands(arguments, 1, std::format("loan {}", verb), names, 0); };
	const auto queue = [&](std::string_view command, const auto &payload)
	{ return Queue(arguments, 1, command, Trade::kVersion, Encode(payload, Trade::kVersion)); };
	const auto days = [](const Arguments &from)
	{
		return static_cast<std::uint32_t>(
		    ParseCount(from, 3, 0, 1, std::numeric_limits<std::uint32_t>::max()));
	};
	if (verb == "ask")
	{
		constexpr std::array<std::string_view, 4> kNames{"receipt", "credits", "rate", "days"};
		const Arguments o = operands(kNames);
		return queue(
		    Trade::kAskLoan,
		    Trade::AskLoan{
		        o[0], ParseCredits(o[1]),
		        static_cast<int>(ParseCount(
		            o, 2, 0, 0, static_cast<std::uint64_t>(std::numeric_limits<int>::max()))),
		        days(o)});
	}
	if (verb == "grant")
	{
		constexpr std::array<std::string_view, 4> kNames{"loan", "credits", "interest", "days"};
		const Arguments o = operands(kNames);
		return queue(
		    Trade::kGrantLoan, Trade::GrantLoan{o[0], ParseCredits(o[1]), ParseCredits(o[2]), days(o)});
	}
	if (verb == "end")
	{
		constexpr std::array<std::string_view, 1> kNames{"loan"};
		return queue(Trade::kEndLoan, Trade::EndLoan{operands(kNames)[0]});
	}
	throw std::runtime_error{std::format("expected ask, grant, end or list, got '{}'", verb)};
}


std::string ManifestConsole::CommandProject(Arguments arguments)
{
	namespace Pro = Procurement;
	if (arguments[0] != "queue" && arguments[0] != "cancel")
		throw std::runtime_error{std::format("expected queue or cancel, got '{}'", arguments[0])};
	constexpr std::array<std::string_view, 2> kNames{"region", "project"};
	const Arguments o = Operands(arguments, 1, std::format("project {}", arguments[0]), kNames, 0);
	return arguments[0] == "queue" ? Queue(
	                                     arguments, 1, Pro::kQueue, Pro::kVersion,
	                                     Encode(Pro::Queue{o[0], o[1]}, Pro::kVersion))
	                               : Queue(
	                                     arguments, 1, Pro::kCancelProject, Pro::kVersion,
	                                     Encode(Pro::CancelProject{o[0], o[1]}, Pro::kVersion));
}


std::string ManifestConsole::CommandDevelopment(Arguments arguments)
{
	constexpr std::array<std::string_view, 3> kNames{"region", "on|off", "limit"};
	const Arguments o = Operands(arguments, 0, "development", kNames, 0);
	return Queue(
	    arguments, 0, Procurement::kSetDevelopment, Procurement::kVersion,
	    Encode(
	        Procurement::SetDevelopment{o[0], ParseSwitch(o[1]), ParseCredits(o[2])},
	        Procurement::kVersion));
}


std::string ManifestConsole::CommandTax(Arguments arguments)
{
	constexpr std::array<std::string_view, 2> kNames{"region", "rate bps"};
	const Arguments o = Operands(arguments, 0, "tax", kNames, 0);
	return Queue(
	    arguments, 0, Trade::kSetWageTax, Trade::kVersion,
	    Encode(
	        Trade::SetWageTax{
	            o[0], static_cast<int>(ParseCount(
	                      o, 1, 0, 0, static_cast<unsigned>(std::numeric_limits<int>::max())))},
	        Trade::kVersion));
}


std::string ManifestConsole::CommandQuota(Arguments arguments)
{
	constexpr std::array<std::string_view, 2> kNames{"region", "quota bps"};
	const Arguments o = Operands(arguments, 0, "quota", kNames, 0);
	return Queue(
	    arguments, 0, Trade::kSetQuota, Trade::kVersion,
	    Encode(
	        Trade::SetQuota{
	            o[0], static_cast<int>(ParseCount(
	                      o, 1, 0, 0, static_cast<unsigned>(std::numeric_limits<int>::max())))},
	        Trade::kVersion));
}


std::string ManifestConsole::CommandWage(Arguments arguments)
{
	constexpr std::array<std::string_view, 2> kNames{"region", "wage bps"};
	const Arguments o = Operands(arguments, 0, "wage", kNames, 0);
	return Queue(
	    arguments, 0, Trade::kSetMinimumWage, Trade::kVersion,
	    Encode(
	        Trade::SetMinimumWage{
	            o[0], static_cast<int>(ParseCount(
	                      o, 1, 0, 0, static_cast<unsigned>(std::numeric_limits<int>::max())))},
	        Trade::kVersion));
}


std::string ManifestConsole::CommandIncome(Arguments arguments)
{
	constexpr std::array<std::string_view, 3> kNames{"region", "on|off", "credits"};
	const Arguments o = Operands(arguments, 0, "income", kNames, 0);
	return Queue(
	    arguments, 0, Trade::kSetBasicIncome, Trade::kVersion,
	    Encode(Trade::SetBasicIncome{o[0], ParseSwitch(o[1]), ParseCredits(o[2])}, Trade::kVersion));
}


std::string ManifestConsole::CommandFines(Arguments arguments)
{
	constexpr std::array<std::string_view, 2> kNames{"region", "override bps"};
	const Arguments o = Operands(arguments, 0, "fines", kNames, 0);
	return Queue(
	    arguments, 0, Travel::kSetFines, Travel::kVersion,
	    Encode(
	        Travel::SetFines{
	            o[0], static_cast<int>(ParseCount(
	                      o, 1, 0, 0, static_cast<unsigned>(std::numeric_limits<int>::max())))},
	        Travel::kVersion));
}


std::string ManifestConsole::CommandBan(Arguments arguments)
{
	constexpr std::array<std::string_view, 3> kNames{"polity", "item", "on|off"};
	const Arguments o = Operands(arguments, 0, "ban", kNames, 0);
	return Queue(
	    arguments, 0, Travel::kSetBan, Travel::kVersion,
	    Encode(Travel::SetBan{o[0], o[1], ParseSwitch(o[2])}, Travel::kVersion));
}


std::string ManifestConsole::CommandCredit(Arguments arguments)
{
	constexpr std::array<std::string_view, 3> kNames{"region", "limit", "rate bps"};
	const Arguments o = Operands(arguments, 0, "credit", kNames, 0);
	return Queue(
	    arguments, 0, Trade::kOfferCredit, Trade::kVersion,
	    Encode(
	        Trade::OfferCredit{
	            o[0], ParseCredits(o[1]),
	            static_cast<int>(
	                ParseCount(o, 2, 0, 0, static_cast<unsigned>(std::numeric_limits<int>::max())))},
	        Trade::kVersion));
}


std::string ManifestConsole::CommandForgive(Arguments arguments)
{
	constexpr std::array<std::string_view, 2> kNames{"region", "company"};
	const Arguments o = Operands(arguments, 0, "forgive", kNames, 0);
	return Queue(
	    arguments, 0, Travel::kForgive, Travel::kVersion,
	    Encode(Travel::Forgive{o[0], o[1]}, Travel::kVersion));
}


std::string ManifestConsole::CommandFare(Arguments arguments)
{
	constexpr std::array<std::string_view, 2> kNames{"gate", "scale bps"};
	const Arguments o = Operands(arguments, 0, "fare", kNames, 0);
	return Queue(
	    arguments, 0, Travel::kSetFareScale, Travel::kVersion,
	    Encode(
	        Travel::SetFareScale{
	            o[0], static_cast<int>(ParseCount(
	                      o, 1, 0, 0, static_cast<unsigned>(std::numeric_limits<int>::max())))},
	        Travel::kVersion));
}


std::string ManifestConsole::CommandHaul(Arguments arguments)
{
	constexpr std::array<std::string_view, 3> kNames{"ship", "planet", "partner planet"};
	const Arguments o = Operands(arguments, 0, "haul", kNames, 0);
	return Queue(
	    arguments, 0, Company::kHaulMoongate, Company::kVersion,
	    Encode(Company::HaulMoongate{o[0], o[1], o[2]}, Company::kVersion));
}


std::string ManifestConsole::CommandTerms(Arguments arguments)
{
	const std::size_t start = m_pRemote ? 0 : 1;
	const Arguments o = Operands(
	    arguments, 0, std::max(arguments.size(), start + 2) - start,
	    "terms <principal> <venue> <priority bps> [company]...");
	return Queue(
	    arguments, 0, Travel::kSetTerms, Travel::kBookingVersion,
	    Encode(
	        Travel::SetTerms{
	            o[0],
	            static_cast<int>(
	                ParseCount(o, 1, 0, 0, static_cast<unsigned>(std::numeric_limits<int>::max()))),
	            {o.begin() + 2, o.end()}},
	        Travel::kBookingVersion));
}


std::string ManifestConsole::CommandBooking(Arguments arguments)
{
	const std::string &verb = arguments[0];
	const auto operands = [&](std::span<const std::string_view> names)
	{ return Operands(arguments, 1, std::format("booking {}", verb), names, 0); };
	const auto queue = [&](std::string_view command, const auto &payload)
	{
		return Queue(
		    arguments, 1, command, Travel::kBookingVersion, Encode(payload, Travel::kBookingVersion));
	};
	if (verb == "quote")
	{
		constexpr std::array<std::string_view, 2> kNames{"ship", "venue"};
		const Arguments o = operands(kNames);
		return Quote(o[0], o[1], m_pRemote ? std::string{} : arguments[1]);
	}
	if (verb == "book")
	{
		constexpr std::array<std::string_view, 5> kNames{
		    "ship", "venue", "standard|priority", "revision", "most"};
		const Arguments o = operands(kNames);
		if (o[2] != "standard" && o[2] != "priority")
			throw std::runtime_error{std::format("expected standard or priority, got '{}'", o[2])};
		return queue(
		    Travel::kBook,
		    Travel::Book{
		        o[0], o[1],
		        o[2] == "priority" ? World::PriorityClass::Priority : World::PriorityClass::Standard,
		        ParseCount(o, 3, 0, 0, std::numeric_limits<unsigned>::max()), ParseCredits(o[4])});
	}
	if (verb == "cancel")
	{
		constexpr std::array<std::string_view, 1> kNames{"ship"};
		return queue(Travel::kCancelBooking, Travel::CancelBooking{operands(kNames)[0]});
	}
	throw std::runtime_error{std::format("expected quote, book or cancel, got '{}'", verb)};
}


std::optional<std::pair<Query::Snapshot, const Content::ContentSet *>> ManifestConsole::SnapshotFor(
    const std::string &principalId)
{
	if (m_pRemote)
	{
		if (!m_pRemote->Latest())
			return std::nullopt;
		const std::string &scenario = m_pRemote->Welcomed()->scenario;
		if (!m_scenarioContent || m_scenarioName != scenario)
		{
			m_scenarioContent = Host::Validate({m_contentSource, {}, scenario});
			m_scenarioName = scenario;
		}
		return std::pair{*m_pRemote->Latest(), &*m_scenarioContent};
	}
	Jettison::Host::Session &hosted = Hosted();
	const Host::Services services = Host::HostedServices(hosted);
	return std::pair{
	    Query::Observe(
	        hosted.World(), services.identities, {Command::ActorKind::Principal, principalId}),
	    &services.fleet.Content()};
}


std::string ManifestConsole::CommandPort(Arguments arguments)
{
	const std::string &verb = arguments[0];
	const auto operands = [&](std::span<const std::string_view> names)
	{ return Operands(arguments, 1, std::format("port {}", verb), names, 0); };
	const auto queue = [&](std::string_view command, const auto &payload)
	{ return Queue(arguments, 1, command, Company::kVersion, Encode(payload, Company::kVersion)); };
	if (verb == "sites")
	{
		(void)operands({});
		return Ports(m_pRemote ? std::string{} : arguments[1]);
	}
	if (verb == "start")
	{
		constexpr std::array<std::string_view, 2> kNames{"site", "company"};
		const Arguments o = operands(kNames);
		return queue(Company::kStartPort, Company::StartPort{o[0], o[1]});
	}
	if (verb == "deliver")
	{
		constexpr std::array<std::string_view, 2> kNames{"site", "ship"};
		const Arguments o = operands(kNames);
		return queue(Company::kDeliverPort, Company::DeliverPort{o[0], o[1]});
	}
	if (verb == "abandon")
	{
		constexpr std::array<std::string_view, 1> kNames{"site"};
		return queue(Company::kAbandonPort, Company::AbandonPort{operands(kNames)[0]});
	}
	if (verb == "bid")
	{
		constexpr std::array<std::string_view, 3> kNames{"site", "company", "share bps"};
		const Arguments o = operands(kNames);
		return queue(
		    Company::kBidOperation,
		    Company::BidOperation{o[0], o[1], ParseCount(o, 2, 0, 0, kMostShareBps)});
	}
	if (verb == "upgrade")
	{
		constexpr std::array<std::string_view, 3> kNames{"venue", "offer", "tier"};
		const Arguments o = operands(kNames);
		return queue(
		    Company::kUpgradeStation,
		    Company::UpgradeStation{
		        o[0], o[1], ParseCount(o, 2, 0, 1, std::numeric_limits<unsigned>::max())});
	}
	throw std::runtime_error{
	    std::format("expected sites, start, deliver, abandon, bid or upgrade, got '{}'", verb)};
}


std::string ManifestConsole::Ports(const std::string &principalId)
{
	const auto seen = SnapshotFor(principalId);
	if (!seen)
		return std::string{kNoSnapshot};
	const Query::Snapshot &snapshot = seen->first;
	const Content::ContentSet &content = *seen->second;
	const Content::PortTuning &port = content.tuning.ports;
	std::string text = std::format(
	    "A port costs {} credits, {} bps of it charged at its start and never refunded; it must be "
	    "built "
	    "within {} days, {} of them worked once its goods are in:",
	    port.cost, port.mobilisationBps, port.deadlineDays, port.workDays);
	for (const Content::ItemTotes &input : port.inputs)
		text += std::format(" {} {}", input.totes, input.itemId);
	for (const Content::VenueDefinition &venue : Content::SelectedScenario(content).venues)
	{
		if (venue.site.empty())
			continue;
		const auto view = std::ranges::find(snapshot.ports, venue.venueId, &Query::PortView::venueId);
		const auto operation =
		    std::ranges::find(snapshot.operations, venue.venueId, &Query::OperationView::venueId);
		text += std::format("\n  {}, {}'s site", venue.venueId, venue.site);
		if (const auto station =
		        std::ranges::find(snapshot.stations, venue.venueId, &Query::StationView::venueId);
		    station != snapshot.stations.end())
			for (const World::Fitting &upgrade : station->upgrades)
				text += std::format(", {} {}", upgrade.skillId, upgrade.tier);
		text += ": ";
		if (operation != snapshot.operations.end())
		{
			text += Describe(operation->operation);
			continue;
		}
		if (view == snapshot.ports.end())
		{
			text += "open";
			continue;
		}
		const World::Construction &held = view->construction;
		text += std::format(
		    "{}, {}, started step {}, deadline step {}", held.companyId,
		    Jettison::Reflect::EnumName(held.phase), held.started, held.deadline);
		if (held.phase == World::PortPhase::Working)
			text += std::format(", worked from step {}", held.begun);
		if (held.reserved > 0)
			text += std::format(", {} credits held", held.reserved);
		for (const World::Holding &holding : view->delivered)
			text += std::format(
			    "\n    delivered {} {} at {}", holding.available, holding.itemId, holding.venueId);
	}
	return text;
}


std::string ManifestConsole::CommandConcession(Arguments arguments)
{
	const std::string &verb = arguments[0];
	const auto operands = [&](std::span<const std::string_view> names)
	{ return Operands(arguments, 1, std::format("concession {}", verb), names, 0); };
	const auto queue = [&](std::string_view command, const auto &payload)
	{ return Queue(arguments, 1, command, Company::kVersion, Encode(payload, Company::kVersion)); };
	if (verb == "state")
	{
		(void)operands({});
		return Concessions(m_pRemote ? std::string{} : arguments[1]);
	}
	if (verb == "start")
	{
		constexpr std::array<std::string_view, 3> kNames{"region", "company", "venue"};
		const Arguments o = operands(kNames);
		return queue(Company::kStartExtraction, Company::StartExtraction{o[0], o[1], o[2]});
	}
	if (verb == "deliver")
	{
		constexpr std::array<std::string_view, 2> kNames{"extraction", "ship"};
		const Arguments o = operands(kNames);
		return queue(Company::kDeliverExtraction, Company::DeliverExtraction{o[0], o[1]});
	}
	if (verb == "colony")
	{
		constexpr std::array<std::string_view, 3> kNames{"region", "company", "name"};
		const Arguments o = operands(kNames);
		return queue(Company::kStartColony, Company::StartColony{o[0], o[1], o[2]});
	}
	if (verb == "supply")
	{
		constexpr std::array<std::string_view, 2> kNames{"colony", "ship"};
		const Arguments o = operands(kNames);
		return queue(Company::kDeliverColony, Company::DeliverColony{o[0], o[1]});
	}
	if (verb == "abandon")
	{
		constexpr std::array<std::string_view, 1> kNames{"colony"};
		return queue(Company::kAbandonColony, Company::AbandonColony{operands(kNames)[0]});
	}
	throw std::runtime_error{
	    std::format("expected state, start, deliver, colony, supply or abandon, got '{}'", verb)};
}


std::string ManifestConsole::Concessions(const std::string &principalId)
{
	const auto seen = SnapshotFor(principalId);
	if (!seen)
		return std::string{kNoSnapshot};
	const Query::Snapshot &snapshot = seen->first;
	const Content::ExtractionTuning &tuning = seen->second->tuning.extraction;
	constexpr double kMillisecondsPerHour = 3'600'000.0;
	constexpr double kWholePercent = 100.0;
	const auto hours = [](std::uint64_t milliseconds)
	{ return static_cast<double>(milliseconds) / kMillisecondsPerHour; };
	std::string text = std::format(
	    "Running {:.2f} h. An extraction project takes {} totes an hour for {} credits a day and "
	    "{} workers at {} credits an hour, a tote of {} standing in for {}, started with:",
	    hours(snapshot.running), tuning.totesPerHour, tuning.upkeep, tuning.workers,
	    tuning.wagePerWorkerHour, tuning.robotItem, tuning.workersPerRobot);
	for (const Content::ItemTotes &input : tuning.inputs)
		text += std::format(" {} {}", input.totes, input.itemId);
	const Content::ColonyTuning &colony = seen->second->tuning.colony;
	text += std::format(
	    ". A colony's claim holds {} credits for {} days, {} basis points of them kept if it lapses or "
	    "is abandoned; it fails after {} days in a row short of more than {:g}% of a need, counted "
	    "with a market "
	    "to buy from or {} days after it was founded with none. It brings {:.0f} people, founded with:",
	    colony.deposit, colony.deadlineDays, colony.chargeBps, colony.failDays,
	    colony.shortShare * 100.0, colony.portGraceDays, colony.founders);
	for (const Content::ItemTotes &input : colony.inputs)
		text += std::format(" {} {}", input.totes, input.itemId);
	for (const Content::TerraformStage &stage : colony.terraforming)
	{
		text += std::format(". {} days of {} take, each:", stage.days, stage.stageId);
		for (const Content::ItemTotes &input : stage.inputsPerDay)
			text += std::format(" {} {}", input.totes, input.itemId);
	}
	for (const Query::DepositsView &view : snapshot.deposits)
	{
		text += std::format(
		    "\n  {}, {} world:", view.regionId, Jettison::Reflect::EnumName(view.deposits.kind));
		for (const World::Lot &reserve : view.deposits.reserves)
			text += std::format(" {} {}", reserve.totes, reserve.itemId);
		if (!view.deposits.frontier)
		{
			text += ", the core";
			continue;
		}
		const World::Concession &concession = view.concession;
		if (concession.id.empty())
			text += std::format(
			    ", frontier: its first port's company is granted {:.2f} h",
			    hours(view.deposits.termMilliseconds));
		else
			text += std::format(
			    ", {} to {}, granted at {:.2f} h, {:.2f} h left, revision {}{}", concession.id,
			    concession.companyId, hours(concession.grantedAt),
			    hours(concession.remainingMilliseconds), concession.revision,
			    concession.Exclusive() ? ", exclusive" : ", spent: open to all");
	}
	for (const Query::ExtractionView &view : snapshot.extractions)
	{
		const World::Extraction &extraction = view.extraction;
		text += std::format(
		    "\n  {}: {} in {} to {}, {}{}, extracted {}, received {}", view.extractionId,
		    extraction.companyId, extraction.regionId, extraction.venueId,
		    Jettison::Reflect::EnumName(extraction.phase), extraction.idle ? " (idle)" : "",
		    extraction.extracted, extraction.received);
		if (extraction.robots > 0)
			text += std::format(", {} robots", extraction.robots);
		for (const World::Lot &lot : extraction.surface)
			text += std::format(", {} {} on the surface", lot.totes, lot.itemId);
		for (const World::Lot &lot : extraction.transit)
			text += std::format(", {} {} in transit", lot.totes, lot.itemId);
		for (const World::Holding &holding : view.delivered)
			text += std::format(
			    "\n    delivered {} {} at {}", holding.available, holding.itemId, holding.venueId);
	}
	for (const Query::ColonyView &view : snapshot.colonies)
	{
		text += std::format(
		    "\n  {}: {} of {} in {}, {}", view.colonyId, view.colony.displayName, view.colony.companyId,
		    view.colony.regionId, Jettison::Reflect::EnumName(view.colony.phase));
		if (view.colony.phase == World::ColonyPhase::Gathering)
			text += std::format(
			    ", deposit {}, lapses at step {}", view.colony.deposit, view.colony.deadline);
		if (view.colony.shortDays > 0)
			text += std::format(", {} short days in a row", view.colony.shortDays);
		for (std::size_t at = 0; view.colony.terraformedDays > 0 && at < colony.terraforming.size();
		     ++at)
			text += std::format(
			    ", {} {:.0f}%", colony.terraforming[at].stageId,
			    kWholePercent *
			        Content::StageDone(colony.terraforming, at, view.colony.terraformedDays));
		for (const World::Holding &holding : view.delivered)
			text += std::format(
			    "\n    delivered {} {} at {}", holding.available, holding.itemId, holding.venueId);
	}
	return text;
}


std::string ManifestConsole::CommandExpedition(Arguments arguments)
{
	const std::string &verb = arguments[0];
	const auto operands = [&](std::span<const std::string_view> names)
	{ return Operands(arguments, 1, std::format("expedition {}", verb), names, 0); };
	const auto queue = [&](std::string_view command, const auto &payload)
	{ return Queue(arguments, 1, command, Company::kVersion, Encode(payload, Company::kVersion)); };
	if (verb == "state")
	{
		(void)operands({});
		return Expeditions(m_pRemote ? std::string{} : arguments[1]);
	}
	if (verb == "fund" || verb == "fund-public")
	{
		const bool government = verb == "fund-public";
		constexpr std::array<std::string_view, 5> kNames{
		    "sponsor", "venue", "jump point", "system", "target jump point"};
		const Arguments o = Operands(arguments, 1, std::format("expedition {}", verb), kNames, 1);
		return queue(
		    Company::kFundExpedition,
		    Company::FundExpedition{
		        government ? std::string{} : o[0], o[1], o[2], o[3],
		        o.size() > 4 ? o[4] : std::string{}, government ? o[0] : std::string{}});
	}
	if (verb == "cancel" || verb == "extend")
	{
		constexpr std::array<std::string_view, 1> kNames{"expedition"};
		const Arguments o = operands(kNames);
		return verb == "cancel" ? queue(Company::kCancelExpedition, Company::CancelExpedition{o[0]})
		                        : queue(Company::kExtendExpedition, Company::ExtendExpedition{o[0]});
	}
	if (verb == "raise")
	{
		constexpr std::array<std::string_view, 2> kNames{"expedition", "credits"};
		const Arguments o = operands(kNames);
		const unsigned credits = ParseCount(o, 1, 1, 1, std::numeric_limits<unsigned>::max());
		return queue(
		    Company::kRaiseExpeditionCap,
		    Company::RaiseExpeditionCap{o[0], static_cast<std::int64_t>(credits)});
	}
	if (verb == "deliver")
	{
		constexpr std::array<std::string_view, 2> kNames{"expedition", "ship"};
		const Arguments o = operands(kNames);
		return queue(Company::kDeliverExpedition, Company::DeliverExpedition{o[0], o[1]});
	}
	if (verb == "launch")
	{
		constexpr std::array<std::string_view, 1> kNames{"expedition"};
		const Arguments o = operands(kNames);
		return queue(Company::kLaunchExpedition, Company::LaunchExpedition{o[0]});
	}
	if (verb == "ban")
	{
		const std::size_t start = m_pRemote ? 1 : 2;
		const Arguments o = Operands(
		    arguments, 1, std::max(arguments.size(), start + 1) - start,
		    "expedition ban <principal> <expedition> [company]...");
		return queue(Company::kSetPairBans, Company::SetPairBans{o[0], {o.begin() + 1, o.end()}});
	}
	if (verb == "outage")
	{
		constexpr std::array<std::string_view, 2> kNames{"expedition", "hours"};
		const Arguments o = operands(kNames);
		constexpr unsigned kMostHours = 876'000;
		return queue(
		    Company::kSetPairOutage,
		    Company::SetPairOutage{o[0], static_cast<double>(ParseCount(o, 1, 0, 0, kMostHours))});
	}
	throw std::runtime_error{std::format(
	    "expected state, fund, fund-public, deliver, launch, cancel, extend, raise, ban or outage, "
	    "got '{}'",
	    verb)};
}


std::string ManifestConsole::Expeditions(const std::string &principalId)
{
	const auto seen = SnapshotFor(principalId);
	if (!seen)
		return std::string{kNoSnapshot};
	const Query::Snapshot &snapshot = seen->first;
	const Content::ExpeditionTuning &tuning = seen->second->tuning.expeditions;
	constexpr double kMillisecondsPerHour = 3'600'000.0;
	const auto hours = [](std::uint64_t milliseconds)
	{ return static_cast<double>(milliseconds) / kMillisecondsPerHour; };
	std::string text = std::format(
	    "Running {:.2f} h. An expedition's services cost {} credits, {} bps of them charged as it is "
	    "funded and never refunded, the rest held with {} bps more until launch, and a government's "
	    "funding holds {} credits of its equipment's tenders more; its gate is worked {} days once "
	    "its equipment is in; it flies at {} times light speed at a pacing of {:.4f} and is "
	    "commissioned {:.2f} running hours. Its equipment:",
	    hours(snapshot.running), tuning.services, tuning.mobilisationBps, tuning.contingencyBps,
	    tuning.publicEquipment, tuning.workDays, tuning.ftlMultiple, tuning.pacing,
	    tuning.commissioningHours);
	for (const Content::ItemTotes &input : tuning.inputs)
		text += std::format(" {} {}", input.totes, input.itemId);
	for (const Query::ExpeditionView &view : snapshot.expeditions)
	{
		const World::Expedition &expedition = view.expedition;
		text += std::format(
		    "\n  {}: {} from {} at {} to {} at {}, {}", view.expeditionId,
		    expedition.regionId.empty() ? expedition.companyId : expedition.regionId,
		    expedition.venueId, expedition.jumpPoint, expedition.targetSystemId,
		    expedition.targetJumpPoint, Jettison::Reflect::EnumName(expedition.phase));
		if (expedition.reserved > 0)
			text += std::format(", {} credits held", expedition.reserved);
		if (expedition.phase == World::ExpeditionPhase::Building)
			text += std::format(", worked from step {}", expedition.begun);
		if (expedition.phase <= World::ExpeditionPhase::Building)
			text += std::format(", paused from step {} unless launched", expedition.deadline);
		if (expedition.convention != 0)
			text += std::format(
			    ", {:.2f} light years, launched at {:.2f} h, arriving at {:.2f} h, commissioned "
			    "{:.2f} h",
			    expedition.lightYears, hours(expedition.launchedAt),
			    hours(expedition.launchedAt + expedition.flightMilliseconds),
			    hours(expedition.commissioningMilliseconds));
		if (expedition.outageUntil > 0)
			text += std::format(", out of service until {:.2f} h", hours(expedition.outageUntil));
		for (const std::string &companyId : expedition.banned)
			text += std::format("\n    bars {}", companyId);
		for (const World::PairReturn &right : expedition.returns)
			text += std::format(
			    "\n    {} may return through {} for {} credits held", right.shipId, right.gateId,
			    right.fee);
		for (const World::Holding &holding : view.delivered)
			text += std::format(
			    "\n    delivered {} {} at {}", holding.available, holding.itemId, holding.venueId);
	}
	return text;
}


std::string ManifestConsole::Quote(
    const std::string &shipId, const std::string &venueId, const std::string &principalId)
{
	const auto seen = SnapshotFor(principalId);
	if (!seen)
		return std::string{kNoSnapshot};
	const Query::Snapshot &snapshot = seen->first;
	const Content::ContentSet &content = *seen->second;
	const Query::ShipView *pShip = nullptr;
	for (const Query::CompanyView &company : snapshot.companies)
		for (const Query::ShipView &ship : company.ships)
			pShip = ship.shipId == shipId ? &ship : pShip;
	const auto market = std::ranges::find(
	    snapshot.markets, venueId, [](const Query::MarketView &each) { return each.report.venueId; });
	const Content::VenueDefinition *pVenue = Content::FindVenue(content, venueId);
	const Content::ShipClassSpec *pHull = pShip ? Content::FindHull(content, pShip->hullId) : nullptr;
	if (!pHull || market == snapshot.markets.end() || !pVenue)
		throw std::runtime_error{"No such ship of yours, or no report of that venue's fees."};
	const Content::BookingsTuning &tuning = content.tuning.bookings;
	const World::Terms terms = market->terms.value_or(World::Terms{0, tuning.priorityBps, {}});
	std::string text = std::format(
	    "Quote for {} at {}, terms revision {}{}:", shipId, venueId, terms.revision,
	    pVenue->isPublic ? ", a public venue, which takes no bookings" : "");
	for (const World::PriorityClass priority :
	     {World::PriorityClass::Standard, World::PriorityClass::Priority})
	{
		const std::optional<World::BookingPrice> price = World::PriceOf(
		    market->fees, terms.priorityBps, Content::FeeClass(content, pShip->hullId),
		    pHull->occupants.value_or(0), pVenue->lifeSupportCapacity > 0, tuning.serviceHours,
		    priority);
		text += price ? std::format(
		                    " {} {} credits ({} to dock, {} an hour for {} hours);",
		                    Jettison::Reflect::EnumName(priority), price->cap, price->docking,
		                    price->perHour, tuning.serviceHours)
		              : std::format(" {} past the ledger;", Jettison::Reflect::EnumName(priority));
	}
	return text;
}


std::string ManifestConsole::CommandBook(Arguments arguments)
{
	if (m_pRemote)
		throw std::runtime_error{"Connected: book is the host's view; disconnect first."};
	Jettison::Host::Session &hosted = Hosted();
	const std::string &venueId = arguments[0];
	if (Host::HostedServices(hosted).identities.Find(World::Kind::VenueAccount, venueId) == entt::null)
		throw std::runtime_error{std::format("no venue '{}'", venueId)};

	std::vector<std::pair<std::string, World::Order>> orders;
	for (const auto &[entity, identity, order] :
	     hosted.World().Registry().view<const World::Identity, const World::Order>().each())
		if (order.venueId == venueId && (arguments.size() == 1 || order.itemId == arguments[1]))
			orders.emplace_back(identity.id, order);

	// By item, asks then bids, each best price first and oldest first within a price.
	std::ranges::sort(
	    orders,
	    [](const auto &left, const auto &right)
	    {
		    const World::Order &a = left.second;
		    const World::Order &b = right.second;
		    const auto price = [](const World::Order &order)
		    { return order.side == World::Side::Sell ? order.limit : -order.limit; };
		    return std::tuple{a.itemId, a.side != World::Side::Sell, price(a), a.sequence} <
		           std::tuple{b.itemId, b.side != World::Side::Sell, price(b), b.sequence};
	    });

	std::string book = std::format("{} at step {}:", venueId, *HostedStep());
	if (orders.empty())
		book += " no resting orders";
	for (const auto &[orderId, order] : orders)
		book += std::format(
		    "\n  {} {} {} totes at {}, {} by {} {}", order.itemId,
		    order.side == World::Side::Buy ? "bid" : "ask", order.remaining, Price(order.limit),
		    orderId, Jettison::Reflect::EnumName(order.ownerKind), order.ownerId);
	return book;
}


std::string ManifestConsole::CommandStep(Arguments arguments)
{
	if (m_pRemote)
		throw std::runtime_error{"Connected: the server steps its own world; disconnect first."};
	if (m_run)
		throw std::runtime_error{"Already stepping: stop first."};
	const std::uint64_t steps = ParseSteps(arguments);
	(void)Hosted();
	const std::uint64_t from = *HostedStep();
	m_run = Run{};
	m_run->steps = steps;
	try
	{
		if (Advance(kSlice))
			return StepReport(false);
	}
	catch (const std::exception &)
	{
		m_run.reset();
		throw;
	}
	return std::format(
	    "Stepping from step {} to step {}, or until a journey ends: stop ends it sooner.", from,
	    from + steps);
}


std::string ManifestConsole::CommandStop()
{
	if (!m_run)
		throw std::runtime_error{"Not stepping."};
	return StepReport(true);
}


bool ManifestConsole::Advance(std::chrono::milliseconds budget)
{
	Jettison::Sim::SimWorld &world = Hosted().World();
	Run &run = *m_run;
	const auto until = std::chrono::steady_clock::now() + budget;
	while (run.taken < run.steps && run.ended == entt::null && std::chrono::steady_clock::now() < until)
	{
		// Quiet steps passed over at once (Jettison::Sim::Quiet), to the state stepping leaves.
		run.taken += world.FastForward(world.Clock().Step() + (run.steps - run.taken));

		// What the engine raises is presentation's; the console reports from the world instead.
		(void)world.Events().Take();
		for (const auto &[entity, journey] : world.Registry().view<const World::Journey>().each())
		{
			const bool known = std::ranges::find(run.underWay, entity) != run.underWay.end();
			if (!journey.Ended() && !known)
				run.underWay.push_back(entity);
			else if (journey.Ended() && known)
				run.ended = entity;
		}
	}
	return run.taken == run.steps || run.ended != entt::null;
}


std::string ManifestConsole::StepReport(bool stopped)
{
	Jettison::Host::Session &hosted = Hosted();
	Jettison::Sim::SimWorld &world = hosted.World();
	const entt::entity ended = std::exchange(m_run, std::nullopt)->ended;
	const Command::Requests &requests = Host::HostedServices(hosted).requests;
	std::string report =
	    std::format("{} world at step {}.", stopped ? "Stopped: hosted" : "Hosted", *HostedStep());
	if (ended != entt::null)
	{
		const auto &journey = world.Registry().get<World::Journey>(ended);
		report += std::format(
		    "\n  {}'s journey to {}: {}{} at step {}, after {:.2f} days",
		    world.Registry().get<World::Identity>(ended).id, journey.venueId,
		    Jettison::Reflect::EnumName(journey.leg),
		    journey.leg == World::Leg::Failed
		        ? std::format(", {}", Jettison::Reflect::EnumName(journey.failure))
		        : "",
		    *HostedStep(), Days(*HostedStep() - journey.started));
	}
	std::vector<std::pair<Command::Actor, std::uint64_t>> unreported;
	for (auto &[actor, sequence] : m_unreported)
	{
		if (const Command::Completed *outcome = requests.Outcome(actor, sequence))
			report += std::format(
			    "\n  {}'s request {}, {}: {} at step {}", actor.id, sequence, outcome->request.command,
			    Jettison::Reflect::EnumName(outcome->result), outcome->step);
		else
			unreported.emplace_back(std::move(actor), sequence);
	}
	m_unreported = std::move(unreported);
	return report;
}


std::optional<std::pair<std::uint64_t, std::uint64_t>> ManifestConsole::Stepping() const
{
	if (!m_run)
		return std::nullopt;
	return std::pair{m_run->taken, m_run->steps};
}


std::string ManifestConsole::CommandConnect(const std::string &endpoint, const std::string &token)
{
	if (m_run)
		throw std::runtime_error{"Stepping: stop first."};
	std::optional<Remote::Endpoint> parsed = Remote::ParseEndpoint(endpoint);
	if (!parsed)
		throw std::runtime_error{std::format("expected host:port, got '{}'", endpoint)};
	const std::filesystem::path servers = m_servers.empty() ? Host::DefaultServers() : m_servers;
	std::optional<std::string> key = Remote::PinnedKey(Remote::ReadServers(servers), endpoint);
	if (!key)
		throw std::runtime_error{
		    std::format("The server list {} pins no key for {}.", servers.string(), endpoint)};

	// A failed connect keeps the connection there was; a replaced one is closed, and what it had not
	// heard complete is dropped with it.
	Link link{endpoint, std::move(parsed->host), parsed->port, std::move(*key), token};
	auto pRemote = Dial(link);
	if (m_pRemote)
		m_pRemote->Disconnect();
	const std::string dropped = Abandon();
	m_pRemote = std::move(pRemote);
	m_link = std::move(link);
	return std::format("Connecting to {}.{}", endpoint, dropped);
}


std::unique_ptr<Remote::Client> ManifestConsole::Dial(const Link &link) const
{
	// What the server's world content is checked against: the console's own, its content source mounted
	// as the server mounts its package.
	auto pRemote = std::make_unique<Remote::Client>(link.address, link.port, link.key, link.token);
	pRemote->Hold(Host::DescribeContent({m_contentSource, {}, {}}));
	return pRemote;
}


void ManifestConsole::TakeWelcome(std::vector<std::string> &lines)
{
	// The ledger answers a sequence it admitted as that request: completed, with its first result, or
	// still queued. One the server never kept is admitted now, in order.
	const std::vector<Remote::Outbox::Resent> resent = m_outbox.Welcome(*m_pRemote);

	// Nothing of a session comes before its welcome.
	lines.insert(
	    lines.begin(), std::format(
	                       "Connected to {} as {}; your next request is {}.", m_link.endpoint,
	                       m_pRemote->Welcomed()->actorId, *m_outbox.Next()));
	for (const Remote::Outbox::Resent &request : resent)
		lines.push_back(
		    std::format(
		        "Sent request {} to the server{}.", request.sequence, request.again ? " again" : ""));
}


std::string ManifestConsole::Abandon()
{
	std::string dropped;
	for (const std::uint64_t sequence : m_outbox.Abandon())
		dropped +=
		    std::format("{}{}", dropped.empty() ? " Requests not heard complete: " : ", ", sequence);
	m_watched.clear();
	m_tendersAwaited = false;
	m_freightAwaited = false;
	m_passengersAwaited = false;
	m_receiptsAwaited = false;
	m_forwardsAwaited = false;
	m_auctionsAwaited = false;
	m_loansAwaited = false;
	return dropped.empty() ? dropped : dropped + ".";
}


std::string ManifestConsole::CommandDisconnect()
{
	if (!m_pRemote)
		throw std::runtime_error{"Not connected."};
	m_pRemote->Disconnect();
	(void)m_pRemote->Poll(std::chrono::milliseconds{100});
	m_pRemote.reset();
	return std::format("Disconnected from {}.{}", m_link.endpoint, Abandon());
}


std::vector<std::string> ManifestConsole::Poll()
{
	std::vector<std::string> lines;
	if (m_run)
	{
		try
		{
			if (Advance(kSlice))
				lines.push_back(StepReport(false));
		}
		catch (const std::exception &error)
		{
			// As a step the command ran would: the error, the world where the step left it.
			m_run.reset();
			lines.push_back(std::format("Stepping ended at step {}: {}", *HostedStep(), error.what()));
		}
	}
	if (!m_pRemote)
		return lines;
	const bool welcomed = m_pRemote->Welcomed().has_value();
	std::vector<Remote::Reply> replies;
	try
	{
		replies = m_pRemote->Poll();
	}
	catch (const std::exception &error)
	{
		// A server that answers in another shape than its version's: nothing more of it is read.
		lines.push_back(
		    std::format("Disconnected from {}: {}.{}", m_link.endpoint, error.what(), Abandon()));
		m_pRemote.reset();
		return lines;
	}
	for (const Remote::Reply &reply : replies)
	{
		const Command::Receipt &receipt = reply.receipt;
		switch (receipt.status)
		{
			case Command::Receipt::Status::Queued:
				lines.push_back(
				    std::format(
				        "Request {} queued in order {}: it runs at the server's next step.",
				        reply.sequence, receipt.order));
				break;
			case Command::Receipt::Status::Completed:
				lines.push_back(
				    std::format(
				        "Request {}: {} at step {}.", reply.sequence,
				        Jettison::Reflect::EnumName(receipt.result), receipt.step));
				break;
			case Command::Receipt::Status::Refused:
				lines.push_back(
				    std::format(
				        "Request {} refused: {}.", reply.sequence,
				        Jettison::Reflect::EnumName(receipt.result)));
				break;
			case Command::Receipt::Status::Count: break;
		}
		m_outbox.Hear(reply);
	}
	if (!welcomed && m_pRemote->Welcomed())
		TakeWelcome(lines);
	m_pRemote->Watch(m_watched);
	if (m_tendersAwaited && m_pRemote->Latest() && m_pRemote->Latest()->tendersAt == m_watched)
	{
		lines.push_back(DescribeWatched(*m_pRemote->Latest()));
		m_tendersAwaited = false;
	}
	if (m_freightAwaited && m_pRemote->Latest() && m_pRemote->Latest()->tendersAt == m_watched)
	{
		lines.push_back(DescribeFreightAt(*m_pRemote->Latest()));
		m_freightAwaited = false;
	}
	if (m_passengersAwaited && m_pRemote->Latest() && m_pRemote->Latest()->tendersAt == m_watched)
	{
		lines.push_back(DescribePassengersAt(*m_pRemote->Latest()));
		m_passengersAwaited = false;
	}
	if (m_receiptsAwaited && m_pRemote->Latest() && m_pRemote->Latest()->tendersAt == m_watched)
	{
		lines.push_back(DescribeReceiptsAt(*m_pRemote->Latest()));
		m_receiptsAwaited = false;
	}
	if (m_forwardsAwaited && m_pRemote->Latest() && m_pRemote->Latest()->tendersAt == m_watched)
	{
		lines.push_back(DescribeForwardsAt(*m_pRemote->Latest()));
		m_forwardsAwaited = false;
	}
	if (m_auctionsAwaited && m_pRemote->Latest() && m_pRemote->Latest()->tendersAt == m_watched)
	{
		lines.push_back(DescribeAuctionsAt(*m_pRemote->Latest()));
		m_auctionsAwaited = false;
	}
	if (m_loansAwaited && m_pRemote->Latest() && m_pRemote->Latest()->tendersAt == m_watched)
	{
		lines.push_back(DescribeLoansAt(*m_pRemote->Latest()));
		m_loansAwaited = false;
	}
	if (!m_pRemote->Closed())
		return lines;

	// A connection lost after a welcome on this link is dialled again, and what it had not heard
	// complete is sent again once welcomed; a dial that fails says nothing more.
	const std::optional<std::string> &refused = m_pRemote->Refused();
	const Jettison::Net::Reason reason = *m_pRemote->Closed();
	const std::string why = refused ? *refused : std::string{Jettison::Net::ReasonName(reason)};
	if (m_outbox.Redials(*m_pRemote))
	{
		if (m_pRemote->Welcomed())
			lines.push_back(
			    std::format("Lost the connection to {}: {}; reconnecting.", m_link.endpoint, why));
		try
		{
			m_pRemote = Dial(m_link);
			return lines;
		}
		catch (const std::runtime_error &error)
		{
			lines.push_back(
			    std::format("Disconnected from {}: {}.{}", m_link.endpoint, error.what(), Abandon()));
			m_pRemote.reset();
			return lines;
		}
	}
	lines.push_back(std::format("Disconnected from {}: {}.{}", m_link.endpoint, why, Abandon()));
	m_pRemote.reset();
	return lines;
}
} // namespace Manifest::Tools
