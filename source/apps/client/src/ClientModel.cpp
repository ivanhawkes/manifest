#include <manifest/client/ClientModel.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <exception>
#include <functional>
#include <limits>
#include <map>
#include <numeric>
#include <ranges>
#include <set>
#include <span>
#include <tuple>
#include <utility>
#include <vector>

#include <glm/geometric.hpp>

#include <jettison/core/Log.h>
#include <jettison/core/Sorted.h>
#include <jettison/reflect/Reflect.h>
#include <jettison/serialise/Archive.h>
#include <jettison/sim/Controller.h>
#include <jettison/time/FixedStep.h>

#include <manifest/client/Bindings.h>
#include <manifest/client/CabinPages.h>
#include <manifest/client/Charts.h>
#include <manifest/client/Fleet.h>
#include <manifest/client/GalaxyMap.h>
#include <manifest/client/HelmSettings.h>
#include <manifest/client/HudMarks.h>
#include <manifest/client/PilotInput.h>
#include <manifest/client/ServerPicker.h>
#include <manifest/client/ShipCameras.h>
#include <manifest/client/ShipLook.h>
#include <manifest/client/SkillTree.h>
#include <manifest/client/VideoScreen.h>
#include <manifest/company/Company.h>
#include <manifest/content/Content.h>
#include <manifest/policy/Policy.h>
#include <manifest/procurement/Freight.h>
#include <manifest/procurement/Procurement.h>
#include <manifest/remote/Protocol.h>
#include <manifest/space/Galaxy.h>
#include <manifest/space/StarSystem.h>
#include <manifest/trade/Credit.h>
#include <manifest/trade/Trade.h>
#include <manifest/travel/Customs.h>
#include <manifest/travel/Passengers.h>
#include <manifest/travel/Travel.h>
#include <manifest/types/Decimal.h>
#include <manifest/world/LifeSupport.h>
#include <manifest/world/Passengers.h>
#include <manifest/world/Periods.h>
#include <manifest/world/State.h>

#include "ClientLog.h"

namespace Manifest::Client
{
namespace
{
using Command::ActorKind;
using Command::Receipt;
using Command::Result;

// Who provisions a player: the trusted local harness, as the console's host does.
const Command::Actor kHarness{ActorKind::Administrator, "Client"};

using Jettison::Time::kSecondsPerDay;
using Jettison::Time::kSecondsPerHour;
using Jettison::Time::kSecondsPerMinute;

// The longest a fast-forward asks the world for at once: a cruise between worlds takes days (D-090).
constexpr double kMostSeconds = 60 * kSecondsPerDay;

// The next journey's settings to begin with: the whole cruise thrust at 1 g, and their bounds; the
// world refuses an acceleration past what the ship's hull sustains.
constexpr std::int64_t kFullPercent = 100;
constexpr std::int64_t kBpsPerPercent = World::kFullThrustBps / kFullPercent;

// A ship's standing trade policy before its owner first sets one, as the autopilot screen offers it,
// what each press of the screen's buttons moves a setting by, a margin by a percent, and the most it
// goes to.
const World::Policy kNewPolicy{.contracts = true};
constexpr std::int64_t kCreditStep = 100;
constexpr std::int64_t kMostCredits = 1'000'000'000;
constexpr std::int64_t kThrustStepBps = 5 * kBpsPerPercent;
constexpr std::int64_t kMostMarginBps = 1'000 * kBpsPerPercent;

// The totes a new stop of a standing route buys, a few of a starter's hold.
constexpr std::uint64_t kNewStopTotes = 20;

// A hundredth of a credit, the least a press moves a stop's price by, and the most it goes to, past any
// price there is, both raw microcredits.
constexpr std::int64_t kCentRaw = Core::Decimal::kScale / 100;
constexpr std::int64_t kMostStopPrice = 1'000'000 * Core::Decimal::kScale;

// The most a Buy offers past a region's price as shown: its people's happiness moves it a little from
// one step to the next, and a credit more would refuse it (D-147).
constexpr std::int64_t kPriceRoomPercent = 1;

// What a press moves a region's basic income by, in credits for each thousand people a day, and the
// most the screen goes to; the world refuses one past its tuning's.
constexpr std::int64_t kIncomeStep = 50;
constexpr std::int64_t kMostIncome = 1'000'000;

// A development policy's spending limit where none has been set: some eleven of a project's lots of
// 45,000 credits (projects' lotCredits) out at once, and half a governance region's treasury. A best
// guess. What a press moves it by, and so the least the screen goes to, is a lot and a little over:
// under one nothing would be bought. The most is past any treasury.
constexpr std::int64_t kDevelopmentLimit = 500'000;
constexpr std::int64_t kLimitStep = 50'000;
constexpr std::int64_t kMostLimit = 100'000'000;

// What a press moves a region's fine by, in basis points, and the most the screen goes to; the world
// refuses one past its tuning's.
constexpr int kFineStepBps = 10 * static_cast<int>(kBpsPerPercent);
constexpr int kMostFineBps = 30'000;
constexpr double kPerThousand = 1'000.0;

// What a press moves a venue's charges by: a fee by a tenth of itself, at least a credit, and the
// interest on its arrears by a percent; its priority premium and a gate's fare by ten percent; and a
// region's wage tax by one and its minimum wage by five. The world refuses a rate past its tuning's;
// the screen goes no further than kMostRateBps.
constexpr std::int64_t kFeeTenth = 10;
constexpr int kPercentBps = static_cast<int>(kBpsPerPercent);
constexpr int kArrearsStepBps = kPercentBps;
constexpr int kPremiumStepBps = 10 * kPercentBps;
constexpr int kHaulageStepBps = kPercentBps / 2;
constexpr int kFareStepBps = 10 * kPercentBps;
constexpr int kTaxStepBps = kPercentBps;
constexpr int kWageStepBps = 5 * kPercentBps;
constexpr int kMostRateBps = 100'000;

// What a press moves a tender's bid, or the influence paid with it, by: a percent of its budget, at
// least a credit. And a public port's operation bid: a percent of its takings, from a tenth of them
// where the company has none, within a percent to all of them (D-164). Best guesses, as the rest.
constexpr std::int64_t kBidStepDivisor = 100;
constexpr int kShareStepBps = kPercentBps;
constexpr int kFirstShareBps = 10 * kPercentBps;
constexpr int kMostShareBps = 100 * kPercentBps;

// The systems an expedition's screen lists, the nearest of those far enough away.
constexpr std::size_t kMostSystems = 12;

// A party aboard due within these hours has little time left, a best guess: half a day.
constexpr std::int64_t kSoonHours = 12;

constexpr double kMillisecondsPerHour = 3'600'000.0;
constexpr std::int64_t kTenthsPerG = 10;
constexpr std::int64_t kLeastTenths =
    Travel::kLeastAccelerationMilliG * kTenthsPerG / Travel::kMilliGPerG;
constexpr std::int64_t kMostTenths = 30;

// The least time between dials after a lost connection: a dial to a server not yet back is answered
// or times out on its own, and this keeps one that closes at once from being dialled in a loop.
constexpr std::chrono::seconds kRedialInterval{1};


double Price(std::int64_t raw)
{
	return Core::Decimal::FromRaw(raw).ToDouble();
}


// What a press moves a stop's price by: a percent of it, in whole cents, at least one.
std::int64_t PriceStep(std::int64_t price)
{
	return std::max(kCentRaw, price / kFullPercent / kCentRaw * kCentRaw);
}


// The most the stops may pay for the good, 0 where none buys it.
std::int64_t MostPaid(const std::vector<World::RouteStop> &stops, const std::string &itemId)
{
	std::int64_t most = 0;
	for (const World::RouteStop &stop : stops)
		if (stop.side == World::Side::Buy && stop.itemId == itemId)
			most = std::max(most, stop.price);
	return most;
}


// Each good a stop may sell at no more than another pays for it, which its fees make a loss.
std::vector<std::string> SoldUnderCost(const std::vector<World::RouteStop> &stops)
{
	std::vector<std::string> goods;
	for (const World::RouteStop &stop : stops)
		if (stop.side == World::Side::Sell && stop.price <= MostPaid(stops, stop.itemId) &&
		    std::ranges::find(goods, stop.itemId) == goods.end())
			goods.push_back(stop.itemId);
	return goods;
}


std::int64_t Whole(double value)
{
	return std::llround(value);
}


// One side of a good's markets, best price by best price; a market with none on that side adds nothing.
struct Mean
{
	double sum{0.0};
	int count{0};


	void Add(std::int64_t raw)
	{
		if (raw == 0)
			return;
		sum += Price(raw);
		++count;
	}


	double Value() const
	{
		return count == 0 ? 0.0 : sum / count;
	}


	// How far a price is above the mean in whole percent, below 0 for under; 0 for no price.
	int PercentOver(std::int64_t raw) const
	{
		constexpr double kWholePercent = 100.0;
		return raw == 0 ? 0 : static_cast<int>(Whole((Price(raw) / Value() - 1.0) * kWholePercent));
	}
};


// The burn a journey is asked for at: the screen's thrust and acceleration.
Query::Burn BurnOf(const Screen &screen)
{
	constexpr auto kMilliGPerTenth = static_cast<std::int64_t>(Travel::kMilliGPerG) / kTenthsPerG;
	return {
	    static_cast<std::uint32_t>(screen.thrustPercent * kBpsPerPercent),
	    static_cast<std::uint32_t>(screen.accelerationTenths * kMilliGPerTenth)};
}


// The day, from 1, of a step of the world's, which lasts the seconds given.
std::uint64_t DayOf(std::uint64_t steps, double step)
{
	return static_cast<std::uint64_t>(static_cast<double>(steps) * step / kSecondsPerDay) + 1;
}


// The whole hours, rounded up, that the step is after the seconds the clock has run to.
std::int64_t HoursUntil(std::uint64_t steps, double step, double seconds)
{
	return static_cast<std::int64_t>(
	    std::ceil((static_cast<double>(steps) * step - seconds) / kSecondsPerHour));
}


std::uint64_t Totes(const std::vector<World::Holding> &holdings)
{
	return std::accumulate(
	    holdings.begin(), holdings.end(), std::uint64_t{0},
	    [](std::uint64_t sum, const World::Holding &holding) { return sum + holding.available; });
}


std::uint64_t Totes(const std::vector<Content::ItemTotes> &inputs)
{
	return std::accumulate(
	    inputs.begin(), inputs.end(), std::uint64_t{0},
	    [](std::uint64_t sum, const Content::ItemTotes &input) { return sum + input.totes; });
}


ShipRow MakeShip(const Query::ShipView &ship)
{
	ShipRow row;
	row.shipId = ship.shipId;
	row.displayName = ship.displayName;
	row.nameLocked = ship.nameLocked;
	row.insure =
	    Jettison::Reflect::EnumName(ship.insurance ? ship.insurance->when : World::Insure::Never);
	row.claim = ship.insurance ? ship.insurance->claim : 0;
	if (ship.journey)
		for (const World::Lot &lot : ship.journey->raided)
			row.raided.push_back({lot.itemId, lot.totes});
	if (ship.journey && ship.journey->customs)
	{
		row.customs = ship.journey->customs->searched ? "Searched" : "Passed";
		row.customsFine = ship.journey->customs->fine;
		for (const World::Lot &lot : ship.journey->customs->taken)
			row.seized.push_back({lot.itemId, lot.totes});
	}
	if (ship.journey)
	{
		row.alighted = ship.journey->alighted;
		row.fares = ship.journey->fares;
	}
	row.hullId = ship.hullId;
	row.dockedAt = ship.dockedAt;
	if (ship.journey)
	{
		row.destination = ship.journey->venueId;
		row.leg = std::string{Jettison::Reflect::EnumName(ship.journey->leg)};
		row.underWay = !ship.journey->Ended();
	}
	for (const World::Lot &lot : ship.cargo)
	{
		row.cargo.push_back({lot.itemId, lot.totes});
	}
	row.hold = ship.hold;
	row.reactionMass = Whole(ship.fuel.reactionMass);
	row.reactionMassMost = Whole(ship.fuelTanks.reactionMass);
	row.pellets = Whole(ship.fuel.pellets);
	row.pelletsMost = Whole(ship.fuelTanks.pellets);
	const World::LifeSupport &life = ship.lifeSupport;
	row.oxygen = Whole(std::accumulate(life.tanks.begin(), life.tanks.end(), 0.0));
	row.scrubbers = Whole(std::accumulate(life.cartridges.begin(), life.cartridges.end(), 0.0));
	row.connectedTo = life.connectedTo;
	if (ship.booking && ship.booking->Open())
	{
		row.bookedAt = ship.booking->venueId;
		row.bookedPriority = ship.booking->priority == World::PriorityClass::Priority;
		row.bookingCap = ship.booking->cap;
	}
	return row;
}
} // namespace


void RegisterTypes()
{
	// The payloads it sends and the server's messages, which no world of the game's has registered in a
	// connected client.
	Company::RegisterTypes();
	Policy::RegisterTypes();
	Trade::RegisterTypes();
	Travel::RegisterTypes();
	Remote::RegisterTypes();
	static const bool registered = []
	{
		using namespace Jettison::Reflect;
		constexpr Attribute kSaved = Attribute::Saved;
		RegisterType<GoodRow>("Manifest.Client.GoodRow")
		    .Field<&GoodRow::itemId>("itemId", kSaved)
		    .Field<&GoodRow::cased>("cased", kSaved)
		    .Field<&GoodRow::bid>("bid", kSaved)
		    .Field<&GoodRow::bidRaw>("bidRaw", kSaved)
		    .Field<&GoodRow::ask>("ask", kSaved)
		    .Field<&GoodRow::askRaw>("askRaw", kSaved)
		    .Field<&GoodRow::averageBid>("averageBid", kSaved)
		    .Field<&GoodRow::averageAsk>("averageAsk", kSaved)
		    .Field<&GoodRow::bidOver>("bidOver", kSaved)
		    .Field<&GoodRow::askOver>("askOver", kSaved)
		    .Field<&GoodRow::bought>("bought", kSaved)
		    .Field<&GoodRow::boughtDay>("boughtDay", kSaved)
		    .Field<&GoodRow::sold>("sold", kSaved)
		    .Field<&GoodRow::soldDay>("soldDay", kSaved)
		    .Field<&GoodRow::held>("held", kSaved)
		    .Field<&GoodRow::aboard>("aboard", kSaved);
		RegisterType<LotRow>("Manifest.Client.LotRow")
		    .Field<&LotRow::itemId>("itemId", kSaved)
		    .Field<&LotRow::totes>("totes", kSaved);
		RegisterType<StopRow>("Manifest.Client.StopRow")
		    .Field<&StopRow::venueId>("venueId", kSaved)
		    .Field<&StopRow::itemId>("itemId", kSaved)
		    .Field<&StopRow::buys>("buys", kSaved)
		    .Field<&StopRow::totes>("totes", kSaved)
		    .Field<&StopRow::price>("price", kSaved)
		    .Field<&StopRow::next>("next", kSaved);
		RegisterType<PassengerRow>("Manifest.Client.PassengerRow")
		    .Field<&PassengerRow::partyId>("partyId", kSaved)
		    .Field<&PassengerRow::originId>("originId", kSaved)
		    .Field<&PassengerRow::destinationId>("destinationId", kSaved)
		    .Field<&PassengerRow::people>("people", kSaved)
		    .Field<&PassengerRow::totes>("totes", kSaved)
		    .Field<&PassengerRow::fare>("fare", kSaved)
		    .Field<&PassengerRow::hoursLeft>("hoursLeft", kSaved)
		    .Field<&PassengerRow::dueDay>("dueDay", kSaved)
		    .Field<&PassengerRow::dueMinutes>("dueMinutes", kSaved)
		    .Field<&PassengerRow::soon>("soon", kSaved)
		    .Field<&PassengerRow::late>("late", kSaved);
		RegisterType<ShipRow>("Manifest.Client.ShipRow")
		    .Field<&ShipRow::shipId>("shipId", kSaved)
		    .Field<&ShipRow::displayName>("displayName", kSaved)
		    .Field<&ShipRow::nameLocked>("nameLocked", kSaved)
		    .Field<&ShipRow::chosen>("chosen", kSaved)
		    .Field<&ShipRow::insure>("insure", kSaved)
		    .Field<&ShipRow::claim>("claim", kSaved)
		    .Field<&ShipRow::raided>("raided", kSaved)
		    .Field<&ShipRow::customs>("customs", kSaved)
		    .Field<&ShipRow::seized>("seized", kSaved)
		    .Field<&ShipRow::customsFine>("customsFine", kSaved)
		    .Field<&ShipRow::passengers>("passengers", kSaved)
		    .Field<&ShipRow::alighted>("alighted", kSaved)
		    .Field<&ShipRow::fares>("fares", kSaved)
		    .Field<&ShipRow::hullId>("hullId", kSaved)
		    .Field<&ShipRow::dockedAt>("dockedAt", kSaved)
		    .Field<&ShipRow::destination>("destination", kSaved)
		    .Field<&ShipRow::leg>("leg", kSaved)
		    .Field<&ShipRow::underWay>("underWay", kSaved)
		    .Field<&ShipRow::cargo>("cargo", kSaved)
		    .Field<&ShipRow::aboard>("aboard", kSaved)
		    .Field<&ShipRow::hold>("hold", kSaved)
		    .Field<&ShipRow::reactionMass>("reactionMass", kSaved)
		    .Field<&ShipRow::reactionMassMost>("reactionMassMost", kSaved)
		    .Field<&ShipRow::pellets>("pellets", kSaved)
		    .Field<&ShipRow::pelletsMost>("pelletsMost", kSaved)
		    .Field<&ShipRow::oxygen>("oxygen", kSaved)
		    .Field<&ShipRow::scrubbers>("scrubbers", kSaved)
		    .Field<&ShipRow::connectedTo>("connectedTo", kSaved)
		    .Field<&ShipRow::bookedAt>("bookedAt", kSaved)
		    .Field<&ShipRow::bookedPriority>("bookedPriority", kSaved)
		    .Field<&ShipRow::bookingCap>("bookingCap", kSaved)
		    .Field<&ShipRow::autopilot>("autopilot", kSaved)
		    .Field<&ShipRow::contracts>("contracts", kSaved)
		    .Field<&ShipRow::marginPercent>("marginPercent", kSaved)
		    .Field<&ShipRow::targetProfit>("targetProfit", kSaved)
		    .Field<&ShipRow::lossAllowance>("lossAllowance", kSaved)
		    .Field<&ShipRow::autopilotThrust>("autopilotThrust", kSaved)
		    .Field<&ShipRow::scouting>("scouting", kSaved)
		    .Field<&ShipRow::script>("script", kSaved)
		    .Field<&ShipRow::edited>("edited", kSaved)
		    .Field<&ShipRow::stops>("stops", kSaved)
		    .Field<&ShipRow::soldUnderCost>("soldUnderCost", kSaved)
		    .Field<&ShipRow::heldBy>("heldBy", kSaved);
		RegisterType<ClampReading>("Manifest.Client.ClampReading")
		    .Field<&ClampReading::value>("value", kSaved)
		    .Field<&ClampReading::limit>("limit", kSaved)
		    .Field<&ClampReading::met>("met", kSaved);
		RegisterType<HelmReadout>("Manifest.Client.HelmReadout")
		    .Field<&HelmReadout::held>("held", kSaved)
		    .Field<&HelmReadout::assist>("assist", kSaved)
		    .Field<&HelmReadout::reference>("reference", kSaved)
		    .Field<&HelmReadout::speed>("speed", kSaved)
		    .Field<&HelmReadout::gear>("gear", kSaved)
		    .Field<&HelmReadout::gearOut>("gearOut", kSaved)
		    .Field<&HelmReadout::gearWarning>("gearWarning", kSaved)
		    .Field<&HelmReadout::berth>("berth", kSaved)
		    .Field<&HelmReadout::distance>("distance", kSaved)
		    .Field<&HelmReadout::bearing>("bearing", kSaved)
		    .Field<&HelmReadout::elevation>("elevation", kSaved)
		    .Field<&HelmReadout::across>("across", kSaved)
		    .Field<&HelmReadout::height>("height", kSaved)
		    .Field<&HelmReadout::top>("top", kSaved)
		    .Field<&HelmReadout::nose>("nose", kSaved)
		    .Field<&HelmReadout::closing>("closing", kSaved)
		    .Field<&HelmReadout::autoDocking>("autoDocking", kSaved)
		    .Field<&HelmReadout::stationDistance>("stationDistance", kSaved)
		    .Field<&HelmReadout::throttle>("throttle", kSaved)
		    .Field<&HelmReadout::engineWarmth>("engineWarmth", kSaved)
		    .Field<&HelmReadout::approach>("approach", kSaved)
		    .Field<&HelmReadout::flown>("flown", kSaved)
		    .Field<&HelmReadout::thrustRight>("thrustRight", kSaved)
		    .Field<&HelmReadout::thrustUp>("thrustUp", kSaved)
		    .Field<&HelmReadout::thrustAhead>("thrustAhead", kSaved)
		    .Field<&HelmReadout::felt>("felt", kSaved)
		    .Field<&HelmReadout::gravity>("gravity", kSaved)
		    .Field<&HelmReadout::pressed>("pressed", kSaved)
		    .Field<&HelmReadout::over>("over", kSaved)
		    .Field<&HelmReadout::above>("above", kSaved)
		    .Field<&HelmReadout::sinking>("sinking", kSaved)
		    .Field<&HelmReadout::low>("low", kSaved)
		    .Field<&HelmReadout::reactionMass>("reactionMass", kSaved)
		    .Field<&HelmReadout::pellets>("pellets", kSaved)
		    .Field<&HelmReadout::oxygenDays>("oxygenDays", kSaved)
		    .Field<&HelmReadout::massLow>("massLow", kSaved)
		    .Field<&HelmReadout::pelletsLow>("pelletsLow", kSaved)
		    .Field<&HelmReadout::oxygenLow>("oxygenLow", kSaved)
		    .Field<&HelmReadout::shielded>("shielded", kSaved)
		    .Field<&HelmReadout::shieldFront>("shieldFront", kSaved)
		    .Field<&HelmReadout::shieldSide>("shieldSide", kSaved)
		    .Field<&HelmReadout::shieldRear>("shieldRear", kSaved)
		    .Field<&HelmReadout::hard>("hard", kSaved)
		    .Field<&HelmReadout::descent>("descent", kSaved)
		    .Field<&HelmReadout::estimate>("estimate", kSaved)
		    .Field<&HelmReadout::contact>("contact", kSaved)
		    .Field<&HelmReadout::contactSpeed>("contactSpeed", kSaved)
		    .Field<&HelmReadout::contactBill>("contactBill", kSaved)
		    .Field<&HelmReadout::repairs>("repairs", kSaved)
		    .Field<&HelmReadout::owed>("owed", kSaved)
		    .Field<&HelmReadout::rescue>("rescue", kSaved)
		    .Field<&HelmReadout::airDays>("airDays", kSaved)
		    .Field<&HelmReadout::towedTo>("towedTo", kSaved)
		    .Field<&HelmReadout::rescueFee>("rescueFee", kSaved);
		RegisterType<HudMark>("Manifest.Client.HudMark")
		    .Field<&HudMark::shown>("shown", kSaved)
		    .Field<&HudMark::edge>("edge", kSaved)
		    .Field<&HudMark::x>("x", kSaved)
		    .Field<&HudMark::y>("y", kSaved)
		    .Field<&HudMark::angle>("angle", kSaved);
		RegisterType<HudView>("Manifest.Client.HudView")
		    .Field<&HudView::on>("on", kSaved)
		    .Field<&HudView::cabin>("cabin", kSaved)
		    .Field<&HudView::drift>("drift", kSaved)
		    .Field<&HudView::berth>("berth", kSaved)
		    .Field<&HudView::waypoint>("waypoint", kSaved)
		    .Field<&HudView::nose>("nose", kSaved);
		RegisterType<ScreenFigure>("Manifest.Client.ScreenFigure")
		    .Field<&ScreenFigure::value>("value", kSaved)
		    .Field<&ScreenFigure::digits>("digits", kSaved);
		RegisterType<ScreenLimit>("Manifest.Client.ScreenLimit")
		    .Field<&ScreenLimit::value>("value", kSaved)
		    .Field<&ScreenLimit::limit>("limit", kSaved)
		    .Field<&ScreenLimit::met>("met", kSaved);
		RegisterType<FlightReadings>("Manifest.Client.FlightReadings")
		    .Field<&FlightReadings::low>("low", kSaved)
		    .Field<&FlightReadings::speed>("speed", kSaved)
		    .Field<&FlightReadings::closing>("closing", kSaved)
		    .Field<&FlightReadings::opening>("opening", kSaved)
		    .Field<&FlightReadings::height>("height", kSaved)
		    .Field<&FlightReadings::sinking>("sinking", kSaved)
		    .Field<&FlightReadings::rising>("rising", kSaved);
		RegisterType<TargetReadings>("Manifest.Client.TargetReadings")
		    .Field<&TargetReadings::stage>("stage", kSaved)
		    .Field<&TargetReadings::berth>("berth", kSaved)
		    .Field<&TargetReadings::distance>("distance", kSaved)
		    .Field<&TargetReadings::kilometres>("kilometres", kSaved)
		    .Field<&TargetReadings::steep>("steep", kSaved)
		    .Field<&TargetReadings::aside>("aside", kSaved)
		    .Field<&TargetReadings::left>("left", kSaved)
		    .Field<&TargetReadings::rise>("rise", kSaved)
		    .Field<&TargetReadings::down>("down", kSaved)
		    .Field<&TargetReadings::throttle>("throttle", kSaved);
		RegisterType<DockingReadings>("Manifest.Client.DockingReadings")
		    .Field<&DockingReadings::target>("target", kSaved)
		    .Field<&DockingReadings::speed>("speed", kSaved)
		    .Field<&DockingReadings::closing>("closing", kSaved)
		    .Field<&DockingReadings::opening>("opening", kSaved)
		    .Field<&DockingReadings::across>("across", kSaved)
		    .Field<&DockingReadings::height>("height", kSaved)
		    .Field<&DockingReadings::top>("top", kSaved)
		    .Field<&DockingReadings::nose>("nose", kSaved)
		    .Field<&DockingReadings::match>("match", kSaved)
		    .Field<&DockingReadings::gear>("gear", kSaved);
		RegisterType<ThrustReadings>("Manifest.Client.ThrustReadings")
		    .Field<&ThrustReadings::ahead>("ahead", kSaved)
		    .Field<&ThrustReadings::right>("right", kSaved)
		    .Field<&ThrustReadings::up>("up", kSaved)
		    .Field<&ThrustReadings::throttle>("throttle", kSaved)
		    .Field<&ThrustReadings::heat>("heat", kSaved)
		    .Field<&ThrustReadings::gravity>("gravity", kSaved)
		    .Field<&ThrustReadings::pressed>("pressed", kSaved)
		    .Field<&ThrustReadings::assist>("assist", kSaved);
		RegisterType<StoresReadings>("Manifest.Client.StoresReadings")
		    .Field<&StoresReadings::target>("target", kSaved)
		    .Field<&StoresReadings::reactionMass>("reactionMass", kSaved)
		    .Field<&StoresReadings::pellets>("pellets", kSaved)
		    .Field<&StoresReadings::airDays>("airDays", kSaved)
		    .Field<&StoresReadings::massLow>("massLow", kSaved)
		    .Field<&StoresReadings::pelletsLow>("pelletsLow", kSaved)
		    .Field<&StoresReadings::airLow>("airLow", kSaved);
		RegisterType<CabinWarning>("Manifest.Client.CabinWarning")
		    .Field<&CabinWarning::name>("name", kSaved)
		    .Field<&CabinWarning::descent>("descent", kSaved)
		    .Field<&CabinWarning::credits>("credits", kSaved);
		RegisterType<EdgeReadings>("Manifest.Client.EdgeReadings")
		    .Field<&EdgeReadings::page>("page", kSaved)
		    .Field<&EdgeReadings::automatic>("automatic", kSaved)
		    .Field<&EdgeReadings::warning>("warning", kSaved);
		RegisterType<Scope>("Manifest.Client.Scope")
		    .Field<&Scope::metres>("metres", kSaved)
		    .Field<&Scope::reach>("reach", kSaved)
		    .Field<&Scope::kilometres>("kilometres", kSaved);
		RegisterType<MapReadings>("Manifest.Client.MapReadings")
		    .Field<&MapReadings::leg>("leg", kSaved);
		RegisterType<HelmSettings>("Manifest.Client.HelmSettings")
		    .Field<&HelmSettings::hud>("hud", kSaved)
		    .Field<&HelmSettings::invertPitch>("invertPitch", kSaved)
		    .Field<&HelmSettings::absoluteThrottle>("absoluteThrottle", kSaved)
		    .Field<&HelmSettings::invertThrottle>("invertThrottle", kSaved)
		    .Field<&HelmSettings::rampSeconds>("rampSeconds", kSaved)
		    .Field<&HelmSettings::rotationScale>("rotationScale", kSaved)
		    .Field<&HelmSettings::thrustScale>("thrustScale", kSaved)
		    .Field<&HelmSettings::deadZone>("deadZone", kSaved)
		    .Field<&HelmSettings::curve>("curve", kSaved);
		RegisterType<BindingRow>("Manifest.Client.BindingRow")
		    .Field<&BindingRow::id>("id", kSaved)
		    .Field<&BindingRow::name>("name", kSaved)
		    .Field<&BindingRow::keyboard>("keyboard", kSaved)
		    .Field<&BindingRow::gamepad>("gamepad", kSaved)
		    .Field<&BindingRow::joystick>("joystick", kSaved)
		    .Field<&BindingRow::note>("note", kSaved)
		    .Field<&BindingRow::listening>("listening", kSaved);
		RegisterType<BindingGroup>("Manifest.Client.BindingGroup")
		    .Field<&BindingGroup::name>("name", kSaved)
		    .Field<&BindingGroup::rows>("rows", kSaved);
		RegisterType<BindingScreen>("Manifest.Client.BindingScreen")
		    .Field<&BindingScreen::groups>("groups", kSaved);
		RegisterType<FixedView>("Manifest.Client.FixedView")
		    .Field<&FixedView::name>("name", kSaved)
		    .Field<&FixedView::eye>("eye", kSaved)
		    .Field<&FixedView::focus>("focus", kSaved)
		    .Field<&FixedView::panDegrees>("panDegrees", kSaved)
		    .Field<&FixedView::panArc>("panArc", kSaved)
		    .Field<&FixedView::cycle>("cycle", kSaved);
		RegisterType<ShipCameras>("Manifest.Client.ShipCameras")
		    .Field<&ShipCameras::follow>("follow", kSaved)
		    .Field<&ShipCameras::lookAhead>("lookAhead", kSaved)
		    .Field<&ShipCameras::seat>("seat", kSaved)
		    .Field<&ShipCameras::seatPitch>("seatPitch", kSaved)
		    .Field<&ShipCameras::sillPitch>("sillPitch", kSaved)
		    .Field<&ShipCameras::views>("views", kSaved);
		RegisterEnum<PortKind>("Manifest.Client.PortKind")
		    .Value<PortKind::Engine>("Engine")
		    .Value<PortKind::Jet>("Jet")
		    .ExpectCount(kPortKindCount);
		RegisterType<ThrusterPort>("Manifest.Client.ThrusterPort")
		    .Field<&ThrusterPort::at>("at", kSaved)
		    .Field<&ThrusterPort::exhaust>("exhaust", kSaved)
		    .Field<&ThrusterPort::radius>("radius", kSaved)
		    .Field<&ThrusterPort::kind>("kind", kSaved);
		RegisterEnum<CabinPlace>("Manifest.Client.CabinPlace")
		    .Value<CabinPlace::Left>("Left")
		    .Value<CabinPlace::Centre>("Centre")
		    .Value<CabinPlace::Right>("Right")
		    .ExpectCount(kCabinPlaces.size());
		RegisterEnum<CabinPage>("Manifest.Client.CabinPage")
		    .Value<CabinPage::Flight>("Flight")
		    .Value<CabinPage::Docking>("Docking")
		    .Value<CabinPage::Thrust>("Thrust")
		    .Value<CabinPage::Stores>("Stores")
		    .Value<CabinPage::Scope>("Scope")
		    .Value<CabinPage::Map>("Map")
		    .ExpectCount(kCabinPages.size());
		RegisterType<CabinButton>("Manifest.Client.CabinButton")
		    .Field<&CabinButton::screen>("screen", kSaved)
		    .Field<&CabinButton::page>("page", kSaved)
		    .Field<&CabinButton::at>("at", kSaved)
		    .Field<&CabinButton::facing>("facing", kSaved);
		RegisterType<CabinLamp>("Manifest.Client.CabinLamp")
		    .Field<&CabinLamp::at>("at", kSaved)
		    .Field<&CabinLamp::facing>("facing", kSaved)
		    .Field<&CabinLamp::along>("along", kSaved)
		    .Field<&CabinLamp::width>("width", kSaved)
		    .Field<&CabinLamp::glow>("glow", kSaved)
		    .Field<&CabinLamp::reach>("reach", kSaved);
		RegisterType<CabinSwitch>("Manifest.Client.CabinSwitch")
		    .Field<&CabinSwitch::at>("at", kSaved)
		    .Field<&CabinSwitch::facing>("facing", kSaved);
		RegisterType<ShipLook>("Manifest.Client.ShipLook")
		    .Field<&ShipLook::model>("model", kSaved)
		    .Field<&ShipLook::modelLength>("modelLength", kSaved)
		    .Field<&ShipLook::grip>("grip", kSaved)
		    .Field<&ShipLook::ports>("ports", kSaved)
		    .Field<&ShipLook::screens>("screens", kSaved)
		    .Field<&ShipLook::buttons>("buttons", kSaved)
		    .Field<&ShipLook::lamps>("lamps", kSaved)
		    .Field<&ShipLook::lampSwitch>("lampSwitch", kSaved)
		    .Field<&ShipLook::gearLever>("gearLever", kSaved)
		    .Field<&ShipLook::glows>("glows", kSaved);
		RegisterType<FineRow>("Manifest.Client.FineRow")
		    .Field<&FineRow::companyId>("companyId", kSaved)
		    .Field<&FineRow::credits>("credits", kSaved);
		RegisterType<CreditRow>("Manifest.Client.CreditRow")
		    .Field<&CreditRow::companyId>("companyId", kSaved)
		    .Field<&CreditRow::owed>("owed", kSaved)
		    .Field<&CreditRow::limit>("limit", kSaved)
		    .Field<&CreditRow::percent>("percent", kSaved)
		    .Field<&CreditRow::judgedDay>("judgedDay", kSaved)
		    .Field<&CreditRow::own>("own", kSaved)
		    .Field<&CreditRow::defaulted>("defaulted", kSaved);
		RegisterType<RegionRow>("Manifest.Client.RegionRow")
		    .Field<&RegionRow::regionId>("regionId", kSaved)
		    .Field<&RegionRow::governorId>("governorId", kSaved)
		    .Field<&RegionRow::health>("health", kSaved)
		    .Field<&RegionRow::happiness>("happiness", kSaved)
		    .Field<&RegionRow::powered>("powered", kSaved)
		    .Field<&RegionRow::powerMade>("powerMade", kSaved)
		    .Field<&RegionRow::powerDrawn>("powerDrawn", kSaved)
		    .Field<&RegionRow::powerMost>("powerMost", kSaved)
		    .Field<&RegionRow::peoplePowerPercent>("peoplePowerPercent", kSaved)
		    .Field<&RegionRow::industryPowerPercent>("industryPowerPercent", kSaved)
		    .Field<&RegionRow::computing>("computing", kSaved)
		    .Field<&RegionRow::capabilityPercent>("capabilityPercent", kSaved)
		    .Field<&RegionRow::computePercent>("computePercent", kSaved)
		    .Field<&RegionRow::computePowerPercent>("computePowerPercent", kSaved)
		    .Field<&RegionRow::corruption>("corruption", kSaved)
		    .Field<&RegionRow::basicIncomeOn>("basicIncomeOn", kSaved)
		    .Field<&RegionRow::basicIncome>("basicIncome", kSaved)
		    .Field<&RegionRow::forSale>("forSale", kSaved)
		    .Field<&RegionRow::price>("price", kSaved)
		    .Field<&RegionRow::governed>("governed", kSaved)
		    .Field<&RegionRow::treasury>("treasury", kSaved)
		    .Field<&RegionRow::finePercent>("finePercent", kSaved)
		    .Field<&RegionRow::bans>("bans", kSaved)
		    .Field<&RegionRow::taxPercent>("taxPercent", kSaved)
		    .Field<&RegionRow::wagePercent>("wagePercent", kSaved)
		    .Field<&RegionRow::minimumWagePercent>("minimumWagePercent", kSaved)
		    .Field<&RegionRow::strikeEndsDay>("strikeEndsDay", kSaved)
		    .Field<&RegionRow::owed>("owed", kSaved)
		    .Field<&RegionRow::forgiven>("forgiven", kSaved)
		    .Field<&RegionRow::credit>("credit", kSaved)
		    .Field<&RegionRow::edited>("edited", kSaved);
		RegisterType<FeeRow>("Manifest.Client.FeeRow")
		    .Field<&FeeRow::padClass>("padClass", kSaved)
		    .Field<&FeeRow::docking>("docking", kSaved)
		    .Field<&FeeRow::berthPerHour>("berthPerHour", kSaved);
		RegisterType<ShareRow>("Manifest.Client.ShareRow")
		    .Field<&ShareRow::bps>("bps", kSaved)
		    .Field<&ShareRow::step>("step", kSaved)
		    .Field<&ShareRow::steps>("steps", kSaved)
		    .Field<&ShareRow::exampleId>("exampleId", kSaved)
		    .Field<&ShareRow::price>("price", kSaved)
		    .Field<&ShareRow::share>("share", kSaved);
		RegisterType<VenueRow>("Manifest.Client.VenueRow")
		    .Field<&VenueRow::venueId>("venueId", kSaved)
		    .Field<&VenueRow::fees>("fees", kSaved)
		    .Field<&VenueRow::berthPerOccupantHour>("berthPerOccupantHour", kSaved)
		    .Field<&VenueRow::arrearsPercent>("arrearsPercent", kSaved)
		    .Field<&VenueRow::handlingBps>("handlingBps", kSaved)
		    .Field<&VenueRow::haulBps>("haulBps", kSaved)
		    .Field<&VenueRow::haulage>("haulage", kSaved)
		    .Field<&VenueRow::share>("share", kSaved)
		    .Field<&VenueRow::shipShare>("shipShare", kSaved)
		    .Field<&VenueRow::bookable>("bookable", kSaved)
		    .Field<&VenueRow::priorityPercent>("priorityPercent", kSaved)
		    .Field<&VenueRow::denied>("denied", kSaved)
		    .Field<&VenueRow::denyId>("denyId", kSaved)
		    .Field<&VenueRow::bookings>("bookings", kSaved)
		    .Field<&VenueRow::edited>("edited", kSaved);
		RegisterType<GateRow>("Manifest.Client.GateRow")
		    .Field<&GateRow::gateId>("gateId", kSaved)
		    .Field<&GateRow::farePercent>("farePercent", kSaved)
		    .Field<&GateRow::edited>("edited", kSaved);
		RegisterType<SiteRow>("Manifest.Client.SiteRow")
		    .Field<&SiteRow::venueId>("venueId", kSaved)
		    .Field<&SiteRow::regionId>("regionId", kSaved)
		    .Field<&SiteRow::companyId>("companyId", kSaved)
		    .Field<&SiteRow::phase>("phase", kSaved)
		    .Field<&SiteRow::deadlineDay>("deadlineDay", kSaved)
		    .Field<&SiteRow::own>("own", kSaved)
		    .Field<&SiteRow::delivered>("delivered", kSaved)
		    .Field<&SiteRow::needed>("needed", kSaved)
		    .Field<&SiteRow::publicPort>("publicPort", kSaved)
		    .Field<&SiteRow::bidHours>("bidHours", kSaved)
		    .Field<&SiteRow::operatorId>("operatorId", kSaved)
		    .Field<&SiteRow::sharePercent>("sharePercent", kSaved)
		    .Field<&SiteRow::termEndDay>("termEndDay", kSaved)
		    .Field<&SiteRow::bidPlaced>("bidPlaced", kSaved)
		    .Field<&SiteRow::bidPercent>("bidPercent", kSaved)
		    .Field<&SiteRow::bidEdited>("bidEdited", kSaved);
		RegisterType<BookingRow>("Manifest.Client.BookingRow")
		    .Field<&BookingRow::shipId>("shipId", kSaved)
		    .Field<&BookingRow::companyId>("companyId", kSaved)
		    .Field<&BookingRow::priority>("priority", kSaved)
		    .Field<&BookingRow::state>("state", kSaved)
		    .Field<&BookingRow::cap>("cap", kSaved)
		    .Field<&BookingRow::taken>("taken", kSaved)
		    .Field<&BookingRow::arriveByDay>("arriveByDay", kSaved);
		RegisterType<DepositRow>("Manifest.Client.DepositRow")
		    .Field<&DepositRow::regionId>("regionId", kSaved)
		    .Field<&DepositRow::kind>("kind", kSaved)
		    .Field<&DepositRow::reserves>("reserves", kSaved)
		    .Field<&DepositRow::frontier>("frontier", kSaved)
		    .Field<&DepositRow::concessionCompanyId>("concessionCompanyId", kSaved)
		    .Field<&DepositRow::exclusive>("exclusive", kSaved)
		    .Field<&DepositRow::hoursLeft>("hoursLeft", kSaved)
		    .Field<&DepositRow::colonisable>("colonisable", kSaved);
		RegisterType<HaulRow>("Manifest.Client.HaulRow")
		    .Field<&HaulRow::regionId>("regionId", kSaved)
		    .Field<&HaulRow::venueId>("venueId", kSaved);
		RegisterType<ExtractionRow>("Manifest.Client.ExtractionRow")
		    .Field<&ExtractionRow::extractionId>("extractionId", kSaved)
		    .Field<&ExtractionRow::regionId>("regionId", kSaved)
		    .Field<&ExtractionRow::venueId>("venueId", kSaved)
		    .Field<&ExtractionRow::companyId>("companyId", kSaved)
		    .Field<&ExtractionRow::phase>("phase", kSaved)
		    .Field<&ExtractionRow::own>("own", kSaved)
		    .Field<&ExtractionRow::idle>("idle", kSaved)
		    .Field<&ExtractionRow::extracted>("extracted", kSaved)
		    .Field<&ExtractionRow::received>("received", kSaved)
		    .Field<&ExtractionRow::robots>("robots", kSaved)
		    .Field<&ExtractionRow::delivered>("delivered", kSaved)
		    .Field<&ExtractionRow::needed>("needed", kSaved);
		RegisterType<ColonyRow>("Manifest.Client.ColonyRow")
		    .Field<&ColonyRow::colonyId>("colonyId", kSaved)
		    .Field<&ColonyRow::displayName>("displayName", kSaved)
		    .Field<&ColonyRow::regionId>("regionId", kSaved)
		    .Field<&ColonyRow::companyId>("companyId", kSaved)
		    .Field<&ColonyRow::phase>("phase", kSaved)
		    .Field<&ColonyRow::own>("own", kSaved)
		    .Field<&ColonyRow::delivered>("delivered", kSaved)
		    .Field<&ColonyRow::needed>("needed", kSaved)
		    .Field<&ColonyRow::terraformedPercent>("terraformedPercent", kSaved)
		    .Field<&ColonyRow::takesGoods>("takesGoods", kSaved)
		    .Field<&ColonyRow::deposit>("deposit", kSaved)
		    .Field<&ColonyRow::deadlineDay>("deadlineDay", kSaved)
		    .Field<&ColonyRow::shortDays>("shortDays", kSaved);
		RegisterType<ExpeditionRow>("Manifest.Client.ExpeditionRow")
		    .Field<&ExpeditionRow::expeditionId>("expeditionId", kSaved)
		    .Field<&ExpeditionRow::sponsorId>("sponsorId", kSaved)
		    .Field<&ExpeditionRow::venueId>("venueId", kSaved)
		    .Field<&ExpeditionRow::jumpPoint>("jumpPoint", kSaved)
		    .Field<&ExpeditionRow::targetSystemId>("targetSystemId", kSaved)
		    .Field<&ExpeditionRow::targetJumpPoint>("targetJumpPoint", kSaved)
		    .Field<&ExpeditionRow::phase>("phase", kSaved)
		    .Field<&ExpeditionRow::own>("own", kSaved)
		    .Field<&ExpeditionRow::delivered>("delivered", kSaved)
		    .Field<&ExpeditionRow::needed>("needed", kSaved)
		    .Field<&ExpeditionRow::reserved>("reserved", kSaved)
		    .Field<&ExpeditionRow::deadlineDay>("deadlineDay", kSaved)
		    .Field<&ExpeditionRow::readyDay>("readyDay", kSaved);
		RegisterType<SystemRow>("Manifest.Client.SystemRow")
		    .Field<&SystemRow::systemId>("systemId", kSaved)
		    .Field<&SystemRow::lightYears>("lightYears", kSaved)
		    .Field<&SystemRow::jumpPoints>("jumpPoints", kSaved);
		RegisterType<LooseRow>("Manifest.Client.LooseRow")
		    .Field<&LooseRow::venueId>("venueId", kSaved)
		    .Field<&LooseRow::itemId>("itemId", kSaved)
		    .Field<&LooseRow::quantity>("quantity", kSaved);
		RegisterType<QuoteRow>("Manifest.Client.QuoteRow")
		    .Field<&QuoteRow::venueId>("venueId", kSaved)
		    .Field<&QuoteRow::revision>("revision", kSaved)
		    .Field<&QuoteRow::standard>("standard", kSaved)
		    .Field<&QuoteRow::priority>("priority", kSaved)
		    .Field<&QuoteRow::denied>("denied", kSaved);
		RegisterType<AccountRow>("Manifest.Client.AccountRow")
		    .Field<&AccountRow::id>("id", kSaved)
		    .Field<&AccountRow::email>("email", kSaved)
		    .Field<&AccountRow::role>("role", kSaved)
		    .Field<&AccountRow::locked>("locked", kSaved)
		    .Field<&AccountRow::token>("token", kSaved);
		RegisterType<HoldingRow>("Manifest.Client.HoldingRow")
		    .Field<&HoldingRow::venueId>("venueId", kSaved)
		    .Field<&HoldingRow::itemId>("itemId", kSaved)
		    .Field<&HoldingRow::available>("available", kSaved)
		    .Field<&HoldingRow::reserved>("reserved", kSaved);
		RegisterType<OrderRow>("Manifest.Client.OrderRow")
		    .Field<&OrderRow::orderId>("orderId", kSaved)
		    .Field<&OrderRow::venueId>("venueId", kSaved)
		    .Field<&OrderRow::itemId>("itemId", kSaved)
		    .Field<&OrderRow::side>("side", kSaved)
		    .Field<&OrderRow::price>("price", kSaved)
		    .Field<&OrderRow::remaining>("remaining", kSaved)
		    .Field<&OrderRow::totes>("totes", kSaved)
		    .Field<&OrderRow::consigned>("consigned", kSaved);
		RegisterType<TenderRow>("Manifest.Client.TenderRow")
		    .Field<&TenderRow::tenderId>("tenderId", kSaved)
		    .Field<&TenderRow::itemId>("itemId", kSaved)
		    .Field<&TenderRow::totes>("totes", kSaved)
		    .Field<&TenderRow::budget>("budget", kSaved)
		    .Field<&TenderRow::hoursLeft>("hoursLeft", kSaved)
		    .Field<&TenderRow::deliveryDays>("deliveryDays", kSaved)
		    .Field<&TenderRow::bidPlaced>("bidPlaced", kSaved)
		    .Field<&TenderRow::bidTotal>("bidTotal", kSaved)
		    .Field<&TenderRow::bidRevision>("bidRevision", kSaved)
		    .Field<&TenderRow::influencePaid>("influencePaid", kSaved)
		    .Field<&TenderRow::bidInfluence>("bidInfluence", kSaved)
		    .Field<&TenderRow::bidEdited>("bidEdited", kSaved);
		RegisterType<ReceiptRow>("Manifest.Client.ReceiptRow")
		    .Field<&ReceiptRow::receiptId>("receiptId", kSaved)
		    .Field<&ReceiptRow::itemId>("itemId", kSaved)
		    .Field<&ReceiptRow::totes>("totes", kSaved)
		    .Field<&ReceiptRow::price>("price", kSaved)
		    .Field<&ReceiptRow::own>("own", kSaved)
		    .Field<&ReceiptRow::value>("value", kSaved)
		    .Field<&ReceiptRow::pledged>("pledged", kSaved)
		    .Field<&ReceiptRow::otherId>("otherId", kSaved);
		RegisterType<ForwardRow>("Manifest.Client.ForwardRow")
		    .Field<&ForwardRow::forwardId>("forwardId", kSaved)
		    .Field<&ForwardRow::itemId>("itemId", kSaved)
		    .Field<&ForwardRow::totes>("totes", kSaved)
		    .Field<&ForwardRow::price>("price", kSaved)
		    .Field<&ForwardRow::margin>("margin", kSaved)
		    .Field<&ForwardRow::dueDay>("dueDay", kSaved)
		    .Field<&ForwardRow::own>("own", kSaved)
		    .Field<&ForwardRow::selling>("selling", kSaved)
		    .Field<&ForwardRow::accepted>("accepted", kSaved)
		    .Field<&ForwardRow::offersSale>("offersSale", kSaved)
		    .Field<&ForwardRow::receiptId>("receiptId", kSaved)
		    .Field<&ForwardRow::otherId>("otherId", kSaved);
		RegisterType<AuctionRow>("Manifest.Client.AuctionRow")
		    .Field<&AuctionRow::auctionId>("auctionId", kSaved)
		    .Field<&AuctionRow::itemId>("itemId", kSaved)
		    .Field<&AuctionRow::totes>("totes", kSaved)
		    .Field<&AuctionRow::bid>("bid", kSaved)
		    .Field<&AuctionRow::least>("least", kSaved)
		    .Field<&AuctionRow::endDay>("endDay", kSaved)
		    .Field<&AuctionRow::leading>("leading", kSaved)
		    .Field<&AuctionRow::own>("own", kSaved)
		    .Field<&AuctionRow::otherId>("otherId", kSaved);
		RegisterType<LoanRow>("Manifest.Client.LoanRow")
		    .Field<&LoanRow::loanId>("loanId", kSaved)
		    .Field<&LoanRow::itemId>("itemId", kSaved)
		    .Field<&LoanRow::totes>("totes", kSaved)
		    .Field<&LoanRow::value>("value", kSaved)
		    .Field<&LoanRow::principal>("principal", kSaved)
		    .Field<&LoanRow::interest>("interest", kSaved)
		    .Field<&LoanRow::days>("days", kSaved)
		    .Field<&LoanRow::dueDay>("dueDay", kSaved)
		    .Field<&LoanRow::own>("own", kSaved)
		    .Field<&LoanRow::lent>("lent", kSaved)
		    .Field<&LoanRow::otherId>("otherId", kSaved);
		RegisterType<FreightRow>("Manifest.Client.FreightRow")
		    .Field<&FreightRow::freightId>("freightId", kSaved)
		    .Field<&FreightRow::itemId>("itemId", kSaved)
		    .Field<&FreightRow::totes>("totes", kSaved)
		    .Field<&FreightRow::originId>("originId", kSaved)
		    .Field<&FreightRow::destinationId>("destinationId", kSaved)
		    .Field<&FreightRow::mostFee>("mostFee", kSaved)
		    .Field<&FreightRow::hoursLeft>("hoursLeft", kSaved)
		    .Field<&FreightRow::deliveryDays>("deliveryDays", kSaved)
		    .Field<&FreightRow::state>("state", kSaved)
		    .Field<&FreightRow::shipper>("shipper", kSaved)
		    .Field<&FreightRow::carrier>("carrier", kSaved)
		    .Field<&FreightRow::carrierId>("carrierId", kSaved)
		    .Field<&FreightRow::price>("price", kSaved)
		    .Field<&FreightRow::bond>("bond", kSaved)
		    .Field<&FreightRow::deliveryCloseDay>("deliveryCloseDay", kSaved)
		    .Field<&FreightRow::shipId>("shipId", kSaved)
		    .Field<&FreightRow::collected>("collected", kSaved)
		    .Field<&FreightRow::delivered>("delivered", kSaved)
		    .Field<&FreightRow::bidPlaced>("bidPlaced", kSaved)
		    .Field<&FreightRow::bidFee>("bidFee", kSaved)
		    .Field<&FreightRow::bidRevision>("bidRevision", kSaved)
		    .Field<&FreightRow::bidEdited>("bidEdited", kSaved)
		    .Field<&FreightRow::shipperId>("shipperId", kSaved);
		RegisterType<FuelWantedRow>("Manifest.Client.FuelWantedRow")
		    .Field<&FuelWantedRow::venueId>("venueId", kSaved)
		    .Field<&FuelWantedRow::itemId>("itemId", kSaved)
		    .Field<&FuelWantedRow::pays>("pays", kSaved)
		    .Field<&FuelWantedRow::sellerId>("sellerId", kSaved)
		    .Field<&FuelWantedRow::costs>("costs", kSaved)
		    .Field<&FuelWantedRow::hours>("hours", kSaved)
		    .Field<&FuelWantedRow::ageMinutes>("ageMinutes", kSaved);
		RegisterType<ReportRow>("Manifest.Client.ReportRow")
		    .Field<&ReportRow::venueId>("venueId", kSaved)
		    .Field<&ReportRow::ageMinutes>("ageMinutes", kSaved)
		    .Field<&ReportRow::bought>("bought", kSaved);
		RegisterType<RouteRow>("Manifest.Client.RouteRow")
		    .Field<&RouteRow::venueId>("venueId", kSaved)
		    .Field<&RouteRow::refusal>("refusal", kSaved)
		    .Field<&RouteRow::reason>("reason", kSaved)
		    .Field<&RouteRow::charges>("charges", kSaved)
		    .Field<&RouteRow::fuelPercent>("fuelPercent", kSaved)
		    .Field<&RouteRow::hours>("hours", kSaved)
		    .Field<&RouteRow::airShort>("airShort", kSaved)
		    .Field<&RouteRow::fuelShort>("fuelShort", kSaved)
		    .Field<&RouteRow::gates>("gates", kSaved)
		    .Field<&RouteRow::raidPercent>("raidPercent", kSaved)
		    .Field<&RouteRow::premium>("premium", kSaved)
		    .Field<&RouteRow::insured>("insured", kSaved)
		    .Field<&RouteRow::banned>("banned", kSaved)
		    .Field<&RouteRow::contraband>("contraband", kSaved)
		    .Field<&RouteRow::searchPercent>("searchPercent", kSaved)
		    .Field<&RouteRow::searchFine>("searchFine", kSaved)
		    .Field<&RouteRow::passengers>("passengers", kSaved);
		RegisterType<RouteGroup>("Manifest.Client.RouteGroup")
		    .Field<&RouteGroup::system>("system", kSaved)
		    .Field<&RouteGroup::planet>("planet", kSaved)
		    .Field<&RouteGroup::reach>("reach", kSaved)
		    .Field<&RouteGroup::jumps>("jumps", kSaved)
		    .Field<&RouteGroup::venues>("venues", kSaved);
		RegisterType<MarkRow>("Manifest.Client.MarkRow")
		    .Field<&MarkRow::conduct>("conduct", kSaved)
		    .Field<&MarkRow::points>("points", kSaved)
		    .Field<&MarkRow::day>("day", kSaved)
		    .Field<&MarkRow::otherId>("otherId", kSaved)
		    .Field<&MarkRow::reason>("reason", kSaved);
		RegisterType<Screen>("Manifest.Client.Screen")
		    .Field<&Screen::principal>("principal", kSaved)
		    .Field<&Screen::companyName>("companyName", kSaved)
		    .Field<&Screen::provisioned>("provisioned", kSaved)
		    .Field<&Screen::companyId>("companyId", kSaved)
		    .Field<&Screen::credits>("credits", kSaved)
		    .Field<&Screen::ships>("ships", kSaved)
		    .Field<&Screen::namingId>("namingId", kSaved)
		    .Field<&Screen::namingFrom>("namingFrom", kSaved)
		    .Field<&Screen::holdings>("holdings", kSaved)
		    .Field<&Screen::orders>("orders", kSaved)
		    .Field<&Screen::venueId>("venueId", kSaved)
		    .Field<&Screen::goods>("goods", kSaved)
		    .Field<&Screen::tendersKnown>("tendersKnown", kSaved)
		    .Field<&Screen::tenders>("tenders", kSaved)
		    .Field<&Screen::freight>("freight", kSaved)
		    .Field<&Screen::rides>("rides", kSaved)
		    .Field<&Screen::waiting>("waiting", kSaved)
		    .Field<&Screen::routes>("routes", kSaved)
		    .Field<&Screen::airDays>("airDays", kSaved)
		    .Field<&Screen::raiders>("raiders", kSaved)
		    .Field<&Screen::banned>("banned", kSaved)
		    .Field<&Screen::bannable>("bannable", kSaved)
		    .Field<&Screen::governs>("governs", kSaved)
		    .Field<&Screen::stopVenues>("stopVenues", kSaved)
		    .Field<&Screen::stopGoods>("stopGoods", kSaved)
		    .Field<&Screen::mostStops>("mostStops", kSaved)
		    .Field<&Screen::stopSharePercent>("stopSharePercent", kSaved)
		    .Field<&Screen::policyScripts>("policyScripts", kSaved)
		    .Field<&Screen::reports>("reports", kSaved)
		    .Field<&Screen::fuelWanted>("fuelWanted", kSaved)
		    .Field<&Screen::fuelCall>("fuelCall", kSaved)
		    .Field<&Screen::reportPrice>("reportPrice", kSaved)
		    .Field<&Screen::readId>("readId", kSaved)
		    .Field<&Screen::readGoods>("readGoods", kSaved)
		    .Field<&Screen::quotes>("quotes", kSaved)
		    .Field<&Screen::venues>("venues", kSaved)
		    .Field<&Screen::gates>("gates", kSaved)
		    .Field<&Screen::sites>("sites", kSaved)
		    .Field<&Screen::portCost>("portCost", kSaved)
		    .Field<&Screen::runningHours>("runningHours", kSaved)
		    .Field<&Screen::deposits>("deposits", kSaved)
		    .Field<&Screen::hauls>("hauls", kSaved)
		    .Field<&Screen::extractions>("extractions", kSaved)
		    .Field<&Screen::colonies>("colonies", kSaved)
		    .Field<&Screen::expeditions>("expeditions", kSaved)
		    .Field<&Screen::expeditionServices>("expeditionServices", kSaved)
		    .Field<&Screen::consignmentFee>("consignmentFee", kSaved)
		    .Field<&Screen::receipts>("receipts", kSaved)
		    .Field<&Screen::forwards>("forwards", kSaved)
		    .Field<&Screen::forwardMarginPercent>("forwardMarginPercent", kSaved)
		    .Field<&Screen::forwardMostDays>("forwardMostDays", kSaved)
		    .Field<&Screen::auctions>("auctions", kSaved)
		    .Field<&Screen::loans>("loans", kSaved)
		    .Field<&Screen::loanMostPercent>("loanMostPercent", kSaved)
		    .Field<&Screen::loanMostDays>("loanMostDays", kSaved)
		    .Field<&Screen::creditRepayPercent>("creditRepayPercent", kSaved)
		    .Field<&Screen::creditDefaultPercent>("creditDefaultPercent", kSaved)
		    .Field<&Screen::creditGraceDays>("creditGraceDays", kSaved)
		    .Field<&Screen::jumpPoints>("jumpPoints", kSaved)
		    .Field<&Screen::systems>("systems", kSaved)
		    .Field<&Screen::targetJumpPoints>("targetJumpPoints", kSaved)
		    .Field<&Screen::companies>("companies", kSaved)
		    .Field<&Screen::socialScore>("socialScore", kSaved)
		    .Field<&Screen::socialMost>("socialMost", kSaved)
		    .Field<&Screen::socialStart>("socialStart", kSaved)
		    .Field<&Screen::marks>("marks", kSaved)
		    .Field<&Screen::loose>("loose", kSaved)
		    .Field<&Screen::regions>("regions", kSaved)
		    .Field<&Screen::thrustPercent>("thrustPercent", kSaved)
		    .Field<&Screen::accelerationTenths>("accelerationTenths", kSaved)
		    .Field<&Screen::fastForward>("fastForward", kSaved)
		    .Field<&Screen::day>("day", kSaved)
		    .Field<&Screen::minutes>("minutes", kSaved)
		    .Field<&Screen::status>("status", kSaved)
		    .Field<&Screen::connected>("connected", kSaved)
		    .Field<&Screen::admin>("admin", kSaved)
		    .Field<&Screen::accounts>("accounts", kSaved)
		    .Field<&Screen::issuedToken>("issuedToken", kSaved)
		    .Field<&Screen::accountStatus>("accountStatus", kSaved)
		    .Field<&Screen::accountBusy>("accountBusy", kSaved)
		    .Field<&Screen::accountUnanswered>("accountUnanswered", kSaved);
		RegisterType<TreeSubject>("Manifest.Client.TreeSubject")
		    .Field<&TreeSubject::id>("id", kSaved)
		    .Field<&TreeSubject::name>("name", kSaved)
		    .Field<&TreeSubject::chosen>("chosen", kSaved)
		    .Field<&TreeSubject::mark>("mark", kSaved);
		RegisterType<TreeNode>("Manifest.Client.TreeNode")
		    .Field<&TreeNode::id>("id", kSaved)
		    .Field<&TreeNode::name>("name", kSaved)
		    .Field<&TreeNode::initials>("initials", kSaved)
		    .Field<&TreeNode::picture>("picture", kSaved)
		    .Field<&TreeNode::column>("column", kSaved)
		    .Field<&TreeNode::row>("row", kSaved)
		    .Field<&TreeNode::state>("state", kSaved)
		    .Field<&TreeNode::rank>("rank", kSaved)
		    .Field<&TreeNode::ranks>("ranks", kSaved)
		    .Field<&TreeNode::pips>("pips", kSaved)
		    .Field<&TreeNode::cost>("cost", kSaved)
		    .Field<&TreeNode::poor>("poor", kSaved)
		    .Field<&TreeNode::offered>("offered", kSaved)
		    .Field<&TreeNode::standing>("standing", kSaved)
		    .Field<&TreeNode::underWay>("underWay", kSaved)
		    .Field<&TreeNode::progress>("progress", kSaved)
		    .Field<&TreeNode::chosen>("chosen", kSaved);
		RegisterType<TreeLink>("Manifest.Client.TreeLink")
		    .Field<&TreeLink::fromColumn>("fromColumn", kSaved)
		    .Field<&TreeLink::fromRow>("fromRow", kSaved)
		    .Field<&TreeLink::toColumn>("toColumn", kSaved)
		    .Field<&TreeLink::toRow>("toRow", kSaved)
		    .Field<&TreeLink::lane>("lane", kSaved)
		    .Field<&TreeLink::lanes>("lanes", kSaved)
		    .Field<&TreeLink::lit>("lit", kSaved);
		RegisterType<TreeNeed>("Manifest.Client.TreeNeed")
		    .Field<&TreeNeed::id>("id", kSaved)
		    .Field<&TreeNeed::name>("name", kSaved)
		    .Field<&TreeNeed::rank>("rank", kSaved)
		    .Field<&TreeNeed::met>("met", kSaved)
		    .Field<&TreeNeed::coming>("coming", kSaved);
		RegisterType<TreeGood>("Manifest.Client.TreeGood")
		    .Field<&TreeGood::itemId>("itemId", kSaved)
		    .Field<&TreeGood::held>("held", kSaved)
		    .Field<&TreeGood::totes>("totes", kSaved);
		RegisterType<TreeProject>("Manifest.Client.TreeProject")
		    .Field<&TreeProject::projectId>("projectId", kSaved)
		    .Field<&TreeProject::itemId>("itemId", kSaved)
		    .Field<&TreeProject::name>("name", kSaved)
		    .Field<&TreeProject::rank>("rank", kSaved)
		    .Field<&TreeProject::phase>("phase", kSaved)
		    .Field<&TreeProject::held>("held", kSaved)
		    .Field<&TreeProject::totes>("totes", kSaved)
		    .Field<&TreeProject::waiting>("waiting", kSaved)
		    .Field<&TreeProject::percent>("percent", kSaved)
		    .Field<&TreeProject::cancellable>("cancellable", kSaved);
		RegisterType<HullForSale>("Manifest.Client.HullForSale")
		    .Field<&HullForSale::hullId>("hullId", kSaved)
		    .Field<&HullForSale::hold>("hold", kSaved)
		    .Field<&HullForSale::price>("price", kSaved)
		    .Field<&HullForSale::shortOf>("shortOf", kSaved)
		    .Field<&HullForSale::refusals>("refusals", kSaved)
		    .Field<&HullForSale::buyable>("buyable", kSaved);
		RegisterType<ShipToSell>("Manifest.Client.ShipToSell")
		    .Field<&ShipToSell::shipId>("shipId", kSaved)
		    .Field<&ShipToSell::displayName>("displayName", kSaved)
		    .Field<&ShipToSell::resale>("resale", kSaved)
		    .Field<&ShipToSell::refusals>("refusals", kSaved)
		    .Field<&ShipToSell::sellable>("sellable", kSaved)
		    .Field<&ShipToSell::asked>("asked", kSaved);
		RegisterType<TreeDetail>("Manifest.Client.TreeDetail")
		    .Field<&TreeDetail::id>("id", kSaved)
		    .Field<&TreeDetail::name>("name", kSaved)
		    .Field<&TreeDetail::about>("about", kSaved)
		    .Field<&TreeDetail::state>("state", kSaved)
		    .Field<&TreeDetail::rank>("rank", kSaved)
		    .Field<&TreeDetail::ranks>("ranks", kSaved)
		    .Field<&TreeDetail::offered>("offered", kSaved)
		    .Field<&TreeDetail::needs>("needs", kSaved)
		    .Field<&TreeDetail::stat>("stat", kSaved)
		    .Field<&TreeDetail::now>("now", kSaved)
		    .Field<&TreeDetail::next>("next", kSaved)
		    .Field<&TreeDetail::cost>("cost", kSaved)
		    .Field<&TreeDetail::shortOf>("shortOf", kSaved)
		    .Field<&TreeDetail::share>("share", kSaved)
		    .Field<&TreeDetail::shareBps>("shareBps", kSaved)
		    .Field<&TreeDetail::undiscounted>("undiscounted", kSaved)
		    .Field<&TreeDetail::nowEach>("nowEach", kSaved)
		    .Field<&TreeDetail::nextEach>("nextEach", kSaved)
		    .Field<&TreeDetail::refusals>("refusals", kSaved)
		    .Field<&TreeDetail::buyable>("buyable", kSaved)
		    .Field<&TreeDetail::projectId>("projectId", kSaved)
		    .Field<&TreeDetail::nextRank>("nextRank", kSaved)
		    .Field<&TreeDetail::goods>("goods", kSaved)
		    .Field<&TreeDetail::days>("days", kSaved)
		    .Field<&TreeDetail::capability>("capability", kSaved)
		    .Field<&TreeDetail::capabilityHas>("capabilityHas", kSaved)
		    .Field<&TreeDetail::standing>("standing", kSaved)
		    .Field<&TreeDetail::underWay>("underWay", kSaved)
		    .Field<&TreeDetail::yard>("yard", kSaved)
		    .Field<&TreeDetail::newName>("newName", kSaved)
		    .Field<&TreeDetail::hulls>("hulls", kSaved)
		    .Field<&TreeDetail::ships>("ships", kSaved);
		RegisterType<TreeScreen>("Manifest.Client.TreeScreen")
		    .Field<&TreeScreen::kind>("kind", kSaved)
		    .Field<&TreeScreen::subjects>("subjects", kSaved)
		    .Field<&TreeScreen::subjectId>("subjectId", kSaved)
		    .Field<&TreeScreen::known>("known", kSaved)
		    .Field<&TreeScreen::treasury>("treasury", kSaved)
		    .Field<&TreeScreen::tendering>("tendering", kSaved)
		    .Field<&TreeScreen::spendingLimit>("spendingLimit", kSaved)
		    .Field<&TreeScreen::limitEdited>("limitEdited", kSaved)
		    .Field<&TreeScreen::queue>("queue", kSaved)
		    .Field<&TreeScreen::operated>("operated", kSaved)
		    .Field<&TreeScreen::sells>("sells", kSaved)
		    .Field<&TreeScreen::share>("share", kSaved)
		    .Field<&TreeScreen::shipShare>("shipShare", kSaved)
		    .Field<&TreeScreen::shareEdited>("shareEdited", kSaved)
		    .Field<&TreeScreen::nodes>("nodes", kSaved)
		    .Field<&TreeScreen::links>("links", kSaved)
		    .Field<&TreeScreen::columns>("columns", kSaved)
		    .Field<&TreeScreen::rows>("rows", kSaved)
		    .Field<&TreeScreen::detail>("detail", kSaved)
		    .Field<&TreeScreen::large>("large", kSaved)
		    .Field<&TreeScreen::textSize>("textSize", kSaved)
		    .Field<&TreeScreen::columnWidth>("columnWidth", kSaved)
		    .Field<&TreeScreen::gap>("gap", kSaved)
		    .Field<&TreeScreen::rowHeight>("rowHeight", kSaved)
		    .Field<&TreeScreen::middle>("middle", kSaved);
		RegisterType<SavedServer>("Manifest.Client.SavedServer")
		    .Field<&SavedServer::name>("name", kSaved)
		    .Field<&SavedServer::endpoint>("endpoint", kSaved);
		RegisterType<ServerScreen>("Manifest.Client.ServerScreen")
		    .Field<&ServerScreen::servers>("servers", kSaved)
		    .Field<&ServerScreen::status>("status", kSaved);
		RegisterType<ClientState>("Manifest.Client.State")
		    .Field<&ClientState::principal>("principal", kSaved)
		    .Field<&ClientState::thrustPercent>("thrustPercent", kSaved)
		    .Field<&ClientState::accelerationTenths>("accelerationTenths", kSaved)
		    .Field<&ClientState::fastForward>("fastForward", kSaved);
		RegisterGalaxyTypes();
		RegisterFleetTypes();
		RegisterVideoTypes();
		return true;
	}();
	(void)registered;
}


const ShipRow *ChosenShip(const Screen &screen)
{
	const auto chosen = std::ranges::find(screen.ships, true, &ShipRow::chosen);
	return chosen != screen.ships.end() ? &*chosen : nullptr;
}


std::vector<std::byte> WriteState(const ClientState &state)
{
	RegisterTypes();
	return Jettison::Serialise::BinaryArchive::Write(
	    state, Jettison::Serialise::FormatVersion{kSaveVersion});
}


ClientState ReadState(std::span<const std::byte> bytes)
{
	RegisterTypes();
	return Jettison::Serialise::BinaryArchive::Read<ClientState>(
	    bytes, Jettison::Serialise::FormatVersion{kSaveVersion});
}


ClientModel::ClientModel(Jettison::Sim::SimWorld &world, const Host::Services &services)
    : m_pWorld{&world}, m_services{services}
{
	m_screen.thrustPercent = kFullPercent;
	m_screen.accelerationTenths = kTenthsPerG;
	MakeScreen();
}


ClientModel::ClientModel(Remote::Client &remote, Dial dial, Contents contents)
    : m_pRemote{&remote}, m_dial{std::move(dial)}, m_contents{std::move(contents)}
{
	RegisterTypes();
	m_screen.thrustPercent = kFullPercent;
	m_screen.accelerationTenths = kTenthsPerG;
	m_screen.connected = true;
	MakeScreen();
}


std::vector<std::uint64_t> ClientModel::Kept() const
{
	return m_outbox.Kept();
}


std::optional<Jettison::Net::Reason> ClientModel::Closed() const
{
	if (m_unreadable)
		return Jettison::Net::Reason::BadMessage;
	return m_pRemote != nullptr ? m_pRemote->Closed() : std::nullopt;
}


std::optional<std::string> ClientModel::Refused() const
{
	return m_pRemote != nullptr ? m_pRemote->Refused() : std::nullopt;
}


void ClientModel::SetPrincipal(std::string principal)
{
	m_screen.principal = std::move(principal);
	Refresh();
}


ClientState ClientModel::State() const
{
	return {
	    m_screen.principal, m_screen.thrustPercent, m_screen.accelerationTenths, m_screen.fastForward};
}


void ClientModel::Restore(const ClientState &state)
{
	m_waiting.clear();
	m_last.reset();
	SetThrust(state.thrustPercent);
	SetAcceleration(state.accelerationTenths);
	m_screen.fastForward = state.fastForward;
	SetPrincipal(state.principal);
}


void ClientModel::Refresh()
{
	const std::string watched = m_marketShown ? m_screen.venueId : std::string{};
	std::optional<Query::Burn> burn;
	if (m_routesShown)
	{
		burn = BurnOf(m_screen);
		burn->shipId = m_shipId;
		if (const ShipRow *pShip = ChosenShip(m_screen))
			burn->shipId = pShip->shipId;
	}
	if (m_pRemote != nullptr)
	{
		Receive();
		Follow();
		m_pRemote->Watch(watched, burn);
		if (const std::optional<Remote::Welcome> &welcome = m_pRemote->Welcomed())
		{
			m_screen.principal = welcome->actorId;
			m_screen.admin =
			    welcome->role == Remote::Role::Admin || welcome->actorKind == ActorKind::Administrator;
		}
		if (m_pRemote->Latest())
			m_snapshot = *m_pRemote->Latest();
	}
	else
	{
		for (const auto &[actor, sequence] : std::vector{m_waiting})
			if (const auto outcome = m_services->requests.Outcome(actor, sequence))
				Hear(sequence, outcome->result);
		if (m_handover)
			if (const auto outcome = m_services->requests.Outcome(
			        {ActorKind::Principal, m_screen.principal}, m_handover->second))
				Hear(m_handover->second, outcome->result);
		m_snapshot = m_screen.principal.empty()
		                 ? Query::Snapshot{m_pWorld->Clock().Step(), {}}
		                 : Query::Observe(
		                       *m_pWorld, m_services->identities,
		                       {ActorKind::Principal, m_screen.principal}, watched);
		m_quotes.Add(
		    m_snapshot, *m_pWorld, m_services->identities, m_services->fleet,
		    {ActorKind::Principal, m_screen.principal}, burn);
	}
	MakeViews();
}


void ClientModel::MakeViews()
{
	MakeScreen();
	SortLists();
	MakeTrees();
	MakeReadout();
}


void ClientModel::MakeTrees()
{
	m_trees = {};
	const Content::ContentSet *pContent = m_treesShown ? Loaded() : nullptr;
	if (pContent == nullptr || m_snapshot.companies.empty())
		return;
	m_trees.kind = m_treeKind;
	if (m_treeKind == kRegionTrees)
		MakeRegionTrees(*pContent);
	else if (m_treeKind == kStationTrees)
		MakeStationTrees(*pContent);
	else
		MakeShipTrees(*pContent);

	// Kept, so the window does not move to another as a request changes what can be had.
	m_treeNode = m_trees.detail.id;
}


void ClientModel::MakeShipTrees(const Content::ContentSet &content)
{
	const Query::ShipView *pShip = Ship();
	if (pShip == nullptr)
		return;
	m_trees.subjectId = pShip->shipId;
	const Query::CompanyView &company = m_snapshot.companies.front();
	for (const Query::ShipView &ship : company.ships)
		m_trees.subjects.push_back({ship.shipId, ship.displayName, &ship == pShip});
	if (!m_shipTree)
		m_shipTree = MakeShipTree(content);
	ShowShipTree(m_trees, *m_shipTree, content, m_snapshot, *pShip, m_treeNode);
}


void ClientModel::MakeStationTrees(const Content::ContentSet &content)
{
	m_trees.subjects = TreeStations(content);
	const auto chosen = std::ranges::find(m_trees.subjects, true, &TreeSubject::chosen);
	if (chosen == m_trees.subjects.end())
		return;
	m_trees.subjectId = chosen->id;
	if (!m_stationTree)
		m_stationTree = MakeStationTree(content);
	ShowStationTree(
	    m_trees, *m_stationTree, content, m_snapshot, chosen->id, chosen->mark == kOperatedMark,
	    m_treeNode);

	for (ShipToSell &ship : m_trees.detail.ships)
		ship.asked = ship.shipId == m_saleAsked;

	// What its operator is changing, as the stations screen has it.
	if (const auto row = std::ranges::find(m_screen.venues, chosen->id, &VenueRow::venueId);
	    row != m_screen.venues.end())
	{
		m_trees.share = row->share;
		m_trees.shipShare = row->shipShare;
		m_trees.shareEdited = row->edited;
	}
}


std::vector<TreeSubject> ClientModel::TreeStations(const Content::ContentSet &content) const
{
	std::vector<TreeSubject> stations;
	const auto add = [&stations](const std::string &venueId, std::string_view mark)
	{
		if (std::ranges::find(stations, venueId, &TreeSubject::id) == stations.end())
			stations.push_back({venueId, venueId, false, std::string{mark}});
	};

	// The gates they operate are among them.
	for (const std::string &id : m_snapshot.operated)
		if (Content::FindVenue(content, id) != nullptr)
			add(id, kOperatedMark);
	if (!m_snapshot.companies.empty())
		for (const Query::ShipView &ship : m_snapshot.companies.front().ships)
			if (!ship.dockedAt.empty())
				add(ship.dockedAt, kDockedMark);
	if (m_sortKey)
		std::ranges::stable_sort(
		    stations, {}, [this](const TreeSubject &station)
		    { return std::pair{station.mark != kOperatedMark, m_sortKey(station.id)}; });
	auto chosen = std::ranges::find(stations, m_treeStation, &TreeSubject::id);
	if (chosen == stations.end())
		chosen = stations.begin();
	if (chosen != stations.end())
		chosen->chosen = true;
	return stations;
}


void ClientModel::MakeRegionTrees(const Content::ContentSet &content)
{
	const Query::RegionView *pRegion = TreeRegion();
	if (pRegion == nullptr)
		return;
	m_trees.subjectId = pRegion->regionId;
	for (const RegionRow &region : m_screen.regions)
		m_trees.subjects.push_back(
		    {region.regionId, region.regionId, region.regionId == pRegion->regionId});
	m_trees.known = pRegion->knowledge && pRegion->facilities;
	if (!m_trees.known)
		return;
	m_trees.treasury = pRegion->treasury.value_or(0);
	const World::Development policy = pRegion->development.value_or(World::Development{});
	if (const auto draft = m_limitDrafts.find(pRegion->regionId);
	    draft != m_limitDrafts.end() && draft->second == policy.limit)
		m_limitDrafts.erase(draft);
	m_trees.spendingLimit = SpendingLimit(*pRegion);
	m_trees.limitEdited = policy.tender && m_trees.spendingLimit != policy.limit;
	const auto [tree, added] = m_regionTrees.try_emplace(pRegion->restorable);
	if (added)
		tree->second = MakeRegionTree(content, pRegion->restorable);
	ShowRegionTree(
	    m_trees, tree->second, content, *pRegion, m_snapshot.ports,
	    m_pWorld != nullptr ? m_pWorld->FixedStep() : Host::kFixedStep, m_treeNode);

	// The policy keeps why it last waited until it tenders again, which no project past gathering its
	// goods waits on.
	const bool gathering =
	    std::ranges::find(
	        m_trees.queue, Jettison::Reflect::EnumName(World::ProjectPhase::Tendering),
	        &TreeProject::phase) != m_trees.queue.end();
	if (!policy.tender)
		m_trees.tendering = "off";
	else if (policy.wait == World::DevelopmentWait::None || !gathering)
		m_trees.tendering = "on";
	else
		m_trees.tendering = Jettison::Reflect::EnumName(policy.wait);
}


std::int64_t ClientModel::SpendingLimit(const Query::RegionView &region) const
{
	if (const auto draft = m_limitDrafts.find(region.regionId); draft != m_limitDrafts.end())
		return draft->second;
	return region.development && region.development->limit > 0 ? region.development->limit
	                                                           : kDevelopmentLimit;
}


const Query::RegionView *ClientModel::TreeRegion() const
{
	const std::vector<Query::RegionView> &regions = m_snapshot.regions;
	auto chosen = std::ranges::find(regions, m_treeRegion, &Query::RegionView::regionId);
	if (chosen == regions.end())
		chosen = std::ranges::find_if(
		    regions, [](const Query::RegionView &region) { return region.knowledge.has_value(); });
	if (chosen == regions.end())
		chosen = regions.begin();
	return chosen == regions.end() ? nullptr : &*chosen;
}


Receipt ClientModel::FitSystem(std::string_view skillId)
{
	const Content::ContentSet *pContent = Loaded();
	const Query::ShipView *pShip = Ship();
	const Content::OfferDefinition *pOffer =
	    pContent != nullptr ? OfferOf(*pContent, skillId) : nullptr;
	if (pShip == nullptr || pOffer == nullptr)
		return Refuse(Result::UnknownTarget);
	return Send(
	    Company::kUpgrade, Company::kVersion,
	    Company::Upgrade{
	        pShip->shipId, pOffer->offerId,
	        static_cast<std::uint32_t>(TierOf(pShip->systems, skillId)) + 1,
	        ChargeAt(m_snapshot, *pContent, pShip->dockedAt, *pOffer).price});
}


Receipt ClientModel::FitStation(std::string_view skillId)
{
	const Content::ContentSet *pContent = Loaded();
	if (pContent == nullptr)
		return Refuse(Result::UnknownTarget);
	const std::vector<TreeSubject> stations = TreeStations(*pContent);
	const auto station = std::ranges::find(stations, true, &TreeSubject::chosen);
	const Content::OfferDefinition *pOffer = OfferOf(*pContent, skillId);
	if (station == stations.end() || pOffer == nullptr)
		return Refuse(Result::UnknownTarget);
	return Send(
	    Company::kUpgradeStation, Company::kVersion,
	    Company::UpgradeStation{
	        station->id, pOffer->offerId,
	        static_cast<std::uint32_t>(TierOf(UpgradesOf(m_snapshot, station->id), skillId)) + 1});
}


Receipt ClientModel::BuyShip(const std::string &hullId, std::string name)
{
	const Content::ContentSet *pContent = Loaded();
	if (pContent == nullptr)
		return Refuse(Result::UnknownTarget);
	const std::vector<TreeSubject> stations = TreeStations(*pContent);
	const auto station = std::ranges::find(stations, true, &TreeSubject::chosen);
	const Content::ShipClassSpec *pHull = Content::FindHull(*pContent, hullId);
	if (station == stations.end() || pHull == nullptr)
		return Refuse(Result::UnknownTarget);
	if (!pHull->price)
		return Refuse(Result::NotForSale);
	return Send(
	    Company::kBuyShip, Company::kVersion,
	    Company::BuyShip{
	        station->id, hullId, HullChargeAt(m_snapshot, *pContent, station->id, *pHull).price,
	        std::move(name)});
}


Receipt ClientModel::SellShip(const std::string &shipId)
{
	m_saleAsked.clear();
	return Send(Company::kSellShip, Company::kVersion, Company::SellShip{shipId});
}


void ClientModel::AskName(std::string shipId)
{
	const auto ship = std::ranges::find(m_screen.ships, shipId, &ShipRow::shipId);
	m_namingFrom = ship != m_screen.ships.end() ? ship->displayName : std::string{};
	m_namingId = std::move(shipId);
}


Receipt ClientModel::RenameShip(std::string name)
{
	const std::string shipId = m_namingId;

	// The name it has already changes nothing for the field to close on.
	if (name == m_namingFrom)
		AskName({});
	return Send(Company::kRenameShip, Company::kVersion, Company::RenameShip{shipId, std::move(name)});
}


Receipt ClientModel::QueueProject(const std::string &projectId)
{
	const Query::RegionView *pRegion = TreeRegion();
	if (pRegion == nullptr)
		return Refuse(Result::UnknownTarget);
	return Send(
	    Procurement::kQueue, Procurement::kVersion, Procurement::Queue{pRegion->regionId, projectId});
}


Receipt ClientModel::CancelProject(const std::string &projectId)
{
	const Query::RegionView *pRegion = TreeRegion();
	if (pRegion == nullptr)
		return Refuse(Result::UnknownTarget);
	return Send(
	    Procurement::kCancelProject, Procurement::kVersion,
	    Procurement::CancelProject{pRegion->regionId, projectId});
}


Receipt ClientModel::SetDevelopment(bool tender)
{
	const Query::RegionView *pRegion = TreeRegion();
	if (pRegion == nullptr)
		return Refuse(Result::UnknownTarget);
	return Send(
	    Procurement::kSetDevelopment, Procurement::kVersion,
	    Procurement::SetDevelopment{pRegion->regionId, tender, SpendingLimit(*pRegion)});
}


void ClientModel::AdjustSpendingLimit(std::int64_t steps)
{
	const Query::RegionView *pRegion = TreeRegion();
	if (pRegion != nullptr && pRegion->treasury)
		m_limitDrafts[pRegion->regionId] =
		    std::clamp(SpendingLimit(*pRegion) + steps * kLimitStep, kLimitStep, kMostLimit);
}


void ClientModel::MakeReadout()
{
	// An auto-dock is shown until the ship has docked, over a connection with nothing predicted too,
	// so the pilot can take it back.
	if (const ShipRow *pShip = ChosenShip(m_screen); pShip != nullptr && !pShip->dockedAt.empty())
		m_autoDocking = false;
	m_readout = {};
	m_readout.held = m_autoDocking;
	m_readout.autoDocking = m_autoDocking;
	const auto readHull = [this]
	{
		const Query::ShipView *pShip = Ship();
		if (pShip == nullptr)
			return;
		ReadHull(
		    *pShip, m_snapshot.step, m_pWorld != nullptr ? m_pWorld->FixedStep() : Host::kFixedStep,
		    m_readout);
		if (const Content::ContentSet *pContent = Loaded())
			ReadRescue(*pShip, *pContent, m_readout);
	};
	readHull();
	if ((m_pWorld == nullptr && !m_pPrediction) || m_screen.ships.empty())
		return;

	// The station it flies by is the one it last docked at; coming in by hand, the one it comes to.
	const ShipRow &ship = *ChosenShip(m_screen);
	if (m_referenceOf != ship.shipId)
	{
		m_reference.clear();
		m_referenceOf = ship.shipId;
	}
	if (!ship.dockedAt.empty())
		m_reference = ship.dockedAt;
	else if (ship.leg == Jettison::Reflect::EnumName(World::Leg::Arriving) && !ship.destination.empty())
		m_reference = ship.destination;
	if (m_pPrediction)
		m_reference = m_pPrediction->Newest().frame;
	else if (m_reference.empty())
	{
		// A world loaded with the ship in flight: the station whose frame it flies in.
		const auto *pFrame = m_pWorld->Registry().try_get<Jettison::Physics::LocalFrame>(ShipEntity());
		if (pFrame && Content::FindVenue(m_services->fleet.Content(), pFrame->body) != nullptr)
			m_reference = pFrame->body;
	}
	if (!AtHelm() && !m_autoDocking)
	{
		// The next helm sends its first controls as soon as they are asked.
		m_flying = false;
		return;
	}
	const Manifest::Travel::Fleet &fleet = m_pPrediction ? m_pPrediction->Fleet() : m_services->fleet;
	m_readout = m_pPrediction ? ReadHelm(
	                                m_pPrediction->World(), fleet, ShipEntity(), StationEntity(),
	                                m_pPrediction->Near())
	                          : ReadHelm(*m_pWorld, fleet, ShipEntity(), StationEntity());
	readHull();
	if (const Query::ShipView *pShip = Ship())
		ReadStores(*pShip, fleet.Content(), m_readout);
	m_readout.held = true;
	m_readout.autoDocking = m_autoDocking;
	m_readout.assist = !m_flying || m_flown.assist;
	m_readout.reference = m_reference;
}


void ClientModel::MakeScreen()
{
	Screen &screen = m_screen;
	screen.provisioned = !m_snapshot.companies.empty();
	screen.companyId.clear();
	screen.credits = 0;
	screen.ships.clear();
	screen.namingId.clear();
	screen.namingFrom.clear();
	screen.holdings.clear();
	screen.orders.clear();
	screen.venueId.clear();
	screen.goods.clear();
	screen.tendersKnown = false;
	screen.tenders.clear();
	screen.fuelWanted.clear();
	screen.fuelCall = 0;
	screen.freight.clear();
	screen.rides = false;
	screen.waiting.clear();
	screen.routes.clear();
	screen.airDays = 0.0;
	screen.raiders = false;
	screen.reports.clear();
	screen.readId.clear();
	screen.readGoods.clear();
	screen.quotes.clear();
	screen.venues.clear();
	screen.gates.clear();
	screen.sites.clear();
	screen.portCost = 0;
	screen.runningHours = 0;
	screen.deposits.clear();
	screen.hauls.clear();
	screen.extractions.clear();
	screen.colonies.clear();
	screen.expeditions.clear();
	screen.expeditionServices = 0;
	screen.consignmentFee = 0;
	screen.receipts.clear();
	screen.forwards.clear();
	screen.forwardMarginPercent = 0;
	screen.forwardMostDays = 0;
	screen.auctions.clear();
	screen.loans.clear();
	screen.loanMostPercent = 0;
	screen.loanMostDays = 0;
	screen.creditRepayPercent = 0;
	screen.creditDefaultPercent = 0;
	screen.creditGraceDays = 0;
	screen.jumpPoints.clear();
	screen.systems.clear();
	screen.companies.clear();
	screen.marks.clear();
	screen.scored.clear();
	screen.loose.clear();
	screen.regions.clear();

	const double step = m_pWorld != nullptr ? m_pWorld->FixedStep() : Host::kFixedStep;
	const double seconds = static_cast<double>(m_snapshot.step) * step;
	screen.day = static_cast<std::uint64_t>(seconds / kSecondsPerDay) + 1;
	const double ofDay = std::fmod(seconds, kSecondsPerDay);
	screen.minutes = static_cast<std::int64_t>(ofDay / kSecondsPerMinute);
	if (!screen.provisioned)
		return;

	const Query::CompanyView &company = m_snapshot.companies.front();
	for (const Query::NameView &named : m_snapshot.names)
		if (named.id != company.companyId && World::IssuedNumber(World::Kind::Company, named.id))
			screen.companies.push_back(named.id);
	ApplySocial(screen, company, step);
	screen.companyId = company.companyId;
	screen.companyName = company.displayName;
	screen.credits = company.credits;
	std::erase_if(
	    m_lastDocked,
	    [&company](const auto &seen)
	    {
		    return std::ranges::find(company.ships, seen.first, &Query::ShipView::shipId) ==
		           company.ships.end();
	    });
	for (const Query::ShipView &ship : company.ships)
	{
		if (!ship.dockedAt.empty())
			m_lastDocked[ship.shipId] = ship.dockedAt;
		ShipRow &row = screen.ships.emplace_back(MakeShip(ship));
		if (ship.shipId == m_namingId && ship.displayName == m_namingFrom && !ship.nameLocked)
		{
			screen.namingId = m_namingId;
			screen.namingFrom = m_namingFrom;
		}
		row.chosen = &ship == Ship();
		std::uint64_t litres = 0;
		for (const World::Lot &lot : ship.cargo)
			litres += lot.totes * LitresPerTote(lot.itemId);
		for (const auto &[freightId, freight] : m_snapshot.freight)
			if (freight.state == World::TenderState::Awarded && freight.shipId == ship.shipId)
				litres += freight.Aboard() * LitresPerTote(freight.itemId);
		litres += World::PeopleOf(ship.passengers) * World::kPassengerTotes * Core::kLitresPerTote;
		row.aboard = (litres + Core::kLitresPerTote - 1) / Core::kLitresPerTote;
		World::Policy policy = ship.policy.value_or(kNewPolicy);
		if (const auto draft = m_drafts.find(ship.shipId); draft != m_drafts.end())
		{
			if (draft->second == policy)
				m_drafts.erase(draft);
			else
			{
				policy = draft->second;
				row.edited = true;
			}
		}
		row.autopilot = policy.enabled;
		row.contracts = policy.contracts;
		row.marginPercent = policy.leastMarginBps / kBpsPerPercent;
		row.targetProfit = policy.targetProfit;
		row.lossAllowance = policy.lossAllowance;
		row.autopilotThrust = policy.thrustBps / kBpsPerPercent;
		row.scouting = policy.scouting;
		row.script = policy.script;
		std::vector<World::RouteStop> stops =
		    ship.route ? ship.route->stops : std::vector<World::RouteStop>{};
		bool own = true;
		if (const auto draft = m_routeDrafts.find(ship.shipId); draft != m_routeDrafts.end())
		{
			if (draft->second == stops)
				m_routeDrafts.erase(draft);
			else
			{
				stops = draft->second;
				own = false;
				row.edited = true;
			}
		}
		row.soldUnderCost = SoldUnderCost(stops);
		for (std::size_t at = 0; at < stops.size(); ++at)
			row.stops.push_back(
			    {stops[at].venueId, stops[at].itemId, stops[at].side == World::Side::Buy,
			     stops[at].totes, Price(stops[at].price), own && ship.route->next == at});
		if (ship.policy && ship.policy->enabled && ship.job && ship.job->phase == World::Phase::Blocked)
			row.heldBy = Jettison::Reflect::EnumName(ship.job->blockage);
	}
	MakeStopChoices();
	for (const Query::RegionView &region : m_snapshot.regions)
	{
		RegionRow &row = screen.regions.emplace_back();
		row.regionId = region.regionId;
		row.governorId = region.governorId;
		row.health = std::llround(region.health);
		row.happiness = std::llround(region.happiness);
		if (region.grid)
		{
			row.powered = true;
			row.powerMade = std::llround(region.grid->made);
			row.powerDrawn = std::llround(region.grid->drawn);
			row.powerMost = std::llround(region.grid->capacity);
			row.peoplePowerPercent =
			    std::llround(region.grid->households * static_cast<double>(kFullPercent));
			row.industryPowerPercent =
			    std::llround(region.grid->industry * static_cast<double>(kFullPercent));
		}
		if (region.compute)
		{
			const World::Compute &compute = *region.compute;
			const auto percent = [](double share)
			{ return std::llround(share * static_cast<double>(kFullPercent)); };
			row.computing = true;
			row.capabilityPercent = percent(compute.capability);
			row.computePercent = percent(compute.wanted > 0.0 ? compute.made / compute.wanted : 0.0);
			row.computePowerPercent = percent(region.grid ? region.grid->dataCentres : 0.0);
		}
		row.corruption = std::string{Jettison::Reflect::EnumName(region.corruption)};
		row.forSale = region.price.has_value();
		row.price = region.price.value_or(0);
		row.governed = region.treasury.has_value();
		row.treasury = region.treasury.value_or(0);
		row.basicIncomeOn = region.basicIncomeOn;
		std::int64_t perThousand = region.basicIncome;
		if (const auto draft = m_incomeDrafts.find(region.regionId); draft != m_incomeDrafts.end())
		{
			const Trade::SetBasicIncome &set = draft->second;
			if (!row.governed ||
			    (set.enabled == region.basicIncomeOn && set.perThousand == region.basicIncome))
				m_incomeDrafts.erase(draft);
			else
			{
				row.basicIncomeOn = set.enabled;
				perThousand = set.perThousand;
				row.edited = true;
			}
		}
		row.basicIncome = static_cast<double>(perThousand) / kPerThousand;
		int fineBps = region.overrideFineBps;
		if (const auto draft = m_fineDrafts.find(region.regionId); draft != m_fineDrafts.end())
		{
			if (!row.governed || draft->second.overrideBps == region.overrideFineBps)
				m_fineDrafts.erase(draft);
			else
			{
				fineBps = draft->second.overrideBps;
				row.edited = true;
			}
		}
		row.finePercent = fineBps / kBpsPerPercent;
		row.bans = region.bans;
		int taxBps = region.wageTaxBps;
		if (const auto draft = m_taxDrafts.find(region.regionId); draft != m_taxDrafts.end())
		{
			if (!row.governed || draft->second.rateBps == region.wageTaxBps)
				m_taxDrafts.erase(draft);
			else
			{
				taxBps = draft->second.rateBps;
				row.edited = true;
			}
		}
		row.taxPercent = taxBps / kPercentBps;
		int minimumWageBps = region.minimumWageBps;
		if (const auto draft = m_wageDrafts.find(region.regionId); draft != m_wageDrafts.end())
		{
			if (!row.governed || draft->second.wageBps == region.minimumWageBps)
				m_wageDrafts.erase(draft);
			else
			{
				minimumWageBps = draft->second.wageBps;
				row.edited = true;
			}
		}
		row.wagePercent = region.wageBps / kPercentBps;
		row.minimumWagePercent = minimumWageBps / kPercentBps;
		row.strikeEndsDay = region.strikeEndsStep != 0 ? DayOf(region.strikeEndsStep, step) : 0;
		for (const Query::FineOwed &owed : region.owed)
			row.owed.push_back({owed.companyId, owed.credits});
		for (const World::Pardon &pardon : region.pardons)
			row.forgiven.push_back({pardon.companyId, pardon.credits});
		for (const World::CreditLine &line : region.credit)
		{
			CreditRow &lent = row.credit.emplace_back(
			    line.companyId, line.owed, line.limit, line.rateBps / kPercentBps, 0,
			    line.companyId == company.companyId, line.defaulted);
			if (line.owed == 0 || line.defaulted || Loaded() == nullptr)
				continue;

			// The end of the period of its grace that is under way today.
			const auto grace = static_cast<std::uint64_t>(Loaded()->tuning.credit.graceDays);
			const std::uint64_t today = DayOf(m_snapshot.step, step);
			lent.judgedDay = DayOf(line.since, step) + grace;
			while (lent.judgedDay < today)
				lent.judgedDay += grace;
		}
	}
	std::ranges::stable_partition(screen.regions, &RegionRow::governed);
	screen.governs = std::ranges::any_of(screen.regions, &RegionRow::governed);
	ListBans(screen);
	for (const World::Holding &holding : company.holdings)
		screen.holdings.push_back(
		    {holding.venueId, holding.itemId, holding.available, holding.reserved});
	for (const Query::OrderView &order : company.orders)
		screen.orders.push_back(
		    {order.orderId, order.order.venueId, order.order.itemId,
		     std::string{Jettison::Reflect::EnumName(order.order.side)}, Price(order.order.limit),
		     order.order.remaining, order.order.totes, order.order.consigned});

	const Query::ShipView *ship = Ship();
	const std::string docked = ship != nullptr ? ship->dockedAt : std::string{};
	std::map<std::string_view, std::pair<Mean, Mean>> averages;
	for (const Query::MarketView &market : m_snapshot.markets)
		for (const World::Line &line : market.report.lines)
		{
			auto &[bid, ask] = averages[line.itemId];
			bid.Add(line.Bid());
			ask.Add(line.Ask());
		}
	const auto goodsOf = [this, &company, &averages, ship](const World::Report &report)
	{
		std::vector<GoodRow> goods;
		for (const World::Line &line : report.lines)
		{
			GoodRow &good = goods.emplace_back();
			good.itemId = line.itemId;
			good.cased = LitresPerTote(line.itemId) != Core::kLitresPerTote;
			good.bidRaw = line.Bid();
			good.bid = Price(good.bidRaw);
			good.askRaw = line.Ask();
			good.ask = Price(good.askRaw);
			const auto &[bid, ask] = averages.at(line.itemId);
			good.averageBid = bid.Value();
			good.averageAsk = ask.Value();
			good.bidOver = bid.PercentOver(good.bidRaw);
			good.askOver = ask.PercentOver(good.askRaw);
			good.bought = line.bought;
			good.boughtDay = line.boughtDay;
			good.sold = line.sold;
			good.soldDay = line.soldDay;
			good.held = Query::Held(company, report.venueId, line.itemId);
			good.aboard = ship != nullptr ? Query::Aboard(*ship, line.itemId) : 0;
		}
		return goods;
	};
	for (const Query::MarketView &market : m_snapshot.markets)
	{
		if (market.report.venueId != docked)
		{
			screen.reports.push_back(
			    {market.report.venueId,
			     static_cast<std::uint64_t>(
			         static_cast<double>(m_snapshot.step - market.report.observed) * step /
			         kSecondsPerMinute),
			     market.report.source == World::Source::Bought});
			if (market.report.venueId == m_readId)
			{
				screen.readId = m_readId;
				screen.readGoods = goodsOf(market.report);
			}
			continue;
		}
		screen.venueId = docked;
		screen.goods = goodsOf(market.report);
	}
	const Content::ContentSet *pLoaded = Loaded();
	// What a receipt's goods cost at the best ask there, 0 with no ask.
	const auto valueOf = [&](const World::Warrant &warrant) -> std::int64_t
	{
		const auto good = std::ranges::find(screen.goods, warrant.itemId, &GoodRow::itemId);
		const Core::ItemNode *pItem =
		    pLoaded != nullptr ? Content::FindItem(*pLoaded, warrant.itemId) : nullptr;
		if (good == screen.goods.end() || good->askRaw == 0 || pItem == nullptr)
			return 0;
		return Trade::Cost(
		           good->askRaw, Content::UnitsPerTote(*pItem) * static_cast<double>(warrant.totes),
		           true)
		    .value_or(0);
	};
	const auto othersOf = [&company](const std::string &id)
	{ return id == company.companyId ? std::string{} : id; };
	for (const Query::WarrantView &view : m_snapshot.warrants)
	{
		const World::Warrant &warrant = view.warrant;
		if (screen.venueId.empty() || warrant.venueId != screen.venueId)
			continue;
		screen.receipts.emplace_back(
		    view.warrantId, warrant.itemId, warrant.totes, warrant.price,
		    warrant.holderId == company.companyId, valueOf(warrant), !warrant.loanId.empty(),
		    othersOf(warrant.holderId));
	}
	if (pLoaded != nullptr)
	{
		screen.forwardMarginPercent = pLoaded->tuning.market.forwardMarginBps / kPercentBps;
		screen.forwardMostDays = pLoaded->tuning.market.forwardMostDays;
		screen.loanMostPercent = pLoaded->tuning.charges.maxArrearsRateBps / kPercentBps;
		screen.loanMostDays = pLoaded->tuning.market.loanMostDays;
		screen.creditRepayPercent = pLoaded->tuning.credit.repayShareBps / kPercentBps;
		screen.creditDefaultPercent = pLoaded->tuning.credit.defaultShareBps / kPercentBps;
		screen.creditGraceDays = pLoaded->tuning.credit.graceDays;
	}
	for (const Query::ForwardView &view : m_snapshot.forwards)
	{
		const World::Forward &forward = view.forward;
		if (screen.venueId.empty() || forward.venueId != screen.venueId)
			continue;
		ForwardRow &row = screen.forwards.emplace_back(
		    view.forwardId, forward.itemId, forward.totes, forward.price, forward.margin,
		    DayOf(forward.dueStep, step));
		row.selling = forward.sellerId == company.companyId;
		row.own = row.selling || forward.buyerId == company.companyId;
		row.accepted = !forward.sellerId.empty() && !forward.buyerId.empty();
		row.offersSale = !forward.sellerId.empty();
		row.otherId = othersOf(forward.sellerId) + othersOf(forward.buyerId);
		const auto receipt = std::ranges::find_if(
		    screen.receipts,
		    [&](const ReceiptRow &each)
		    {
			    return each.own && !each.pledged && each.itemId == forward.itemId &&
			           each.totes == forward.totes;
		    });
		if (row.selling && row.accepted && receipt != screen.receipts.end())
			row.receiptId = receipt->receiptId;
	}
	for (const Query::AuctionView &view : m_snapshot.auctions)
	{
		const World::Auction &auction = view.auction;
		if (!screen.venueId.empty() && auction.venueId == screen.venueId)
			screen.auctions.emplace_back(
			    view.auctionId, auction.itemId, auction.totes, auction.bid, auction.least,
			    DayOf(auction.endStep, step), auction.bidderId == company.companyId,
			    auction.debtorId == company.companyId, othersOf(auction.bidderId));
	}
	for (const Query::LoanView &view : m_snapshot.loans)
	{
		const World::Loan &loan = view.loan;
		if (!screen.venueId.empty() && view.warrant.venueId == screen.venueId)
			screen.loans.emplace_back(
			    view.loanId, view.warrant.itemId, view.warrant.totes, valueOf(view.warrant),
			    loan.principal, loan.interest, loan.days,
			    loan.lenderId.empty() ? 0 : DayOf(loan.dueStep, step),
			    loan.borrowerId == company.companyId, !loan.lenderId.empty(),
			    loan.borrowerId == company.companyId ? loan.lenderId : loan.borrowerId);
	}
	MakeRoutes();
	MakeFuelWanted(step);
	MakeOwned(step);
	MakeFrontier(step);
	for (const World::Loose &loose : company.loose)
		screen.loose.push_back({loose.venueId, loose.itemId, loose.quantity});
	MakeFreight(step);
	MakePassengers(step);
	screen.tendersKnown = !screen.venueId.empty() && m_snapshot.tendersAt == screen.venueId;
	if (!screen.tendersKnown)
		return;
	for (const auto &[tenderId, tender] : m_snapshot.tenders)
	{
		if (tender.venueId != screen.venueId || tender.state != World::TenderState::Open)
			continue;
		TenderRow &row = screen.tenders.emplace_back(
		    tenderId, tender.itemId, tender.totes, tender.budget,
		    HoursUntil(tender.bidClose, step, seconds), tender.deliveryDays);

		// The company's bid as the world holds it, and the player's change to it not yet sent.
		const auto placed = std::ranges::find(
		    company.bids, tenderId, [](const Query::BidView &view) { return view.bid.tenderId; });
		row.bidPlaced = placed != company.bids.end();
		row.bidTotal = row.bidPlaced ? placed->bid.total : tender.budget;
		row.bidRevision = row.bidPlaced ? placed->bid.revision : 0;
		row.influencePaid = row.bidPlaced ? placed->bid.influence : 0;
		if (const auto draft = m_bidDrafts.find(tenderId); draft != m_bidDrafts.end())
		{
			if (draft->second == std::pair<std::int64_t, std::int64_t>{row.bidTotal, 0})
				m_bidDrafts.erase(draft);
			else
			{
				std::tie(row.bidTotal, row.bidInfluence) = draft->second;
				row.bidEdited = true;
			}
		}
	}
}


void ClientModel::MakeFreight(double step)
{
	Screen &screen = m_screen;
	const Query::CompanyView &company = m_snapshot.companies.front();
	const double seconds = static_cast<double>(m_snapshot.step) * step;
	for (const Query::FreightView &view : m_snapshot.freight)
	{
		const World::Freight &freight = view.freight;
		FreightRow &row = screen.freight.emplace_back();
		row.freightId = view.freightId;
		row.itemId = freight.itemId;
		row.totes = freight.totes;
		row.originId = freight.originId;
		row.destinationId = freight.destinationId;
		row.mostFee = freight.budget;
		row.hoursLeft =
		    freight.state == World::TenderState::Open ? HoursUntil(freight.bidClose, step, seconds) : 0;
		row.deliveryDays = freight.deliveryDays;
		row.state = std::string{Jettison::Reflect::EnumName(freight.state)};
		row.shipper = freight.companyId == screen.companyId;
		row.carrier = !freight.carrierId.empty() && freight.carrierId == screen.companyId;
		row.carrierId = freight.carrierId;
		row.shipperId = row.shipper ? std::string{} : freight.companyId;
		row.price = freight.price;
		row.bond = freight.bond;
		row.deliveryCloseDay = freight.deliveryClose != 0 ? DayOf(freight.deliveryClose, step) : 0;
		row.shipId = freight.shipId;
		row.collected = freight.collected;
		row.delivered = freight.delivered;

		// The company's bid as the world holds it, and the player's change to it not yet sent.
		const auto placed = std::ranges::find(
		    company.bids, view.freightId, [](const Query::BidView &bid) { return bid.bid.tenderId; });
		row.bidPlaced = placed != company.bids.end();
		row.bidFee = row.bidPlaced ? placed->bid.total : freight.budget;
		row.bidRevision = row.bidPlaced ? placed->bid.revision : 0;
		if (const auto draft = m_freightDrafts.find(view.freightId); draft != m_freightDrafts.end())
		{
			if (draft->second == row.bidFee)
				m_freightDrafts.erase(draft);
			else
			{
				row.bidFee = draft->second;
				row.bidEdited = true;
			}
		}
	}
}


void ClientModel::MakePassengers(double step)
{
	const Content::ContentSet *pContent = Loaded();
	if (pContent == nullptr)
		return;
	m_screen.rides = Content::SelectedScenario(*pContent).passengers;
	const std::uint64_t hourSteps =
	    World::PeriodsOf(step, pContent->tuning.economy.intervalSeconds).hourSteps;
	const std::uint64_t lateSteps = pContent->tuning.passengers.lateHours * hourSteps;
	const double seconds = static_cast<double>(m_snapshot.step) * step;
	const auto rowOf = [&](const World::Party &party, bool aboard)
	{
		const double due = static_cast<double>(party.due) * step;
		return PassengerRow{
		    .partyId = party.partyId,
		    .originId = party.originId,
		    .destinationId = party.destinationId,
		    .people = party.people,
		    .totes = party.people * World::kPassengerTotes,
		    .fare = World::FareAt(party, m_snapshot.step, lateSteps),
		    .hoursLeft = aboard ? 0 : HoursUntil(party.until, step, seconds),
		    .dueDay = DayOf(party.due, step),
		    .dueMinutes = static_cast<std::int64_t>(std::fmod(due, kSecondsPerDay) / kSecondsPerMinute),
		    .soon = aboard && HoursUntil(party.due, step, seconds) <= kSoonHours,
		    .late = m_snapshot.step > party.due};
	};
	for (const Query::ShipView &ship : m_snapshot.companies.front().ships)
	{
		const auto row = std::ranges::find(m_screen.ships, ship.shipId, &ShipRow::shipId);
		if (row != m_screen.ships.end())
			for (const World::Party &party : ship.passengers)
				row->passengers.push_back(rowOf(party, true));
	}
	if (!m_screen.venueId.empty() && m_snapshot.tendersAt == m_screen.venueId)
		for (const World::Party &party : m_snapshot.passengers)
			m_screen.waiting.push_back(rowOf(party, false));
}


void ClientModel::MakeOwned(double step)
{
	Screen &screen = m_screen;
	const Content::ContentSet *pContent = Loaded();
	screen.reportPrice = pContent != nullptr ? pContent->tuning.market.reportPrice : 0;
	const auto operated = [this](const std::string &id)
	{ return std::ranges::binary_search(m_snapshot.operated, id); };
	const auto built = [this](const std::string &venueId)
	{
		const auto port = std::ranges::find(m_snapshot.ports, venueId, &Query::PortView::venueId);
		return port != m_snapshot.ports.end() && port->construction.phase == World::PortPhase::Built;
	};
	const auto dayOf = [step](std::uint64_t at) { return DayOf(at, step); };
	const double seconds = static_cast<double>(m_snapshot.step) * step;
	const Query::ShipView *pShip = Ship();
	for (const Query::MarketView &market : m_snapshot.markets)
	{
		const std::string &venueId = market.report.venueId;
		const World::Terms terms = Posted(market);
		const Content::VenueDefinition *pVenue =
		    pContent != nullptr ? Content::FindVenue(*pContent, venueId) : nullptr;
		const bool bookable = pVenue != nullptr && !pVenue->isPublic;
		if (operated(venueId))
		{
			VenueRow &row = screen.venues.emplace_back();
			std::pair<World::Fees, World::Terms> shown{market.fees, terms};
			if (const auto draft = m_venueDrafts.find(venueId); draft != m_venueDrafts.end())
			{
				const World::Terms &drafted = draft->second.second;
				if (draft->second.first == market.fees && drafted.priorityBps == terms.priorityBps &&
				    drafted.denied == terms.denied)
					m_venueDrafts.erase(draft);
				else
				{
					shown = draft->second;
					row.edited = true;
				}
			}
			row.venueId = venueId;
			for (const World::ClassFees &fees : shown.first.classes)
				row.fees.push_back({fees.padClass, fees.docking, fees.berthPerHour});
			row.berthPerOccupantHour = shown.first.berthPerOccupantHour;
			row.arrearsPercent = shown.first.arrearsRateBps / kPercentBps;
			row.handlingBps = shown.first.handlingBps;
			row.haulBps = shown.first.haulBps;
			row.haulage = market.haulage;
			if (pContent != nullptr)
			{
				const std::span<const World::Fitting> upgrades = UpgradesOf(m_snapshot, venueId);
				row.share = MakeShare(*pContent, upgrades, shown.first.upgradeShareBps);
				row.shipShare = MakeShipShare(*pContent, upgrades, shown.first.shipShareBps);
			}
			row.bookable = bookable;
			row.priorityPercent = shown.second.priorityBps / kPercentBps;
			row.denied = shown.second.denied;
			for (const Query::BookingView &view : m_snapshot.bookings)
				if (view.booking.venueId == venueId)
					row.bookings.push_back(
					    {view.shipId, view.booking.companyId,
					     view.booking.priority == World::PriorityClass::Priority,
					     std::string{Jettison::Reflect::EnumName(view.booking.state)}, view.booking.cap,
					     view.booking.taken, DayOf(view.booking.arriveBy, step)});
		}

		// A site's venue takes a booking once its port is built, and none where the ship is docked.
		if (!bookable || pShip == nullptr || pShip->dockedAt == venueId ||
		    (!pVenue->site.empty() && !built(venueId)))
			continue;
		const Content::ShipClassSpec *pHull = Content::FindHull(*pContent, pShip->hullId);
		if (pHull == nullptr)
			continue;
		QuoteRow &quote = screen.quotes.emplace_back(venueId, terms.revision);
		quote.denied = std::ranges::binary_search(terms.denied, screen.companyId);
		for (const World::PriorityClass priority :
		     {World::PriorityClass::Standard, World::PriorityClass::Priority})
		{
			const std::optional<World::BookingPrice> price = World::PriceOf(
			    market.fees, terms.priorityBps, Content::FeeClass(*pContent, pShip->hullId),
			    pHull->occupants.value_or(0), pVenue->lifeSupportCapacity > 0,
			    pContent->tuning.bookings.serviceHours, priority);
			(priority == World::PriorityClass::Priority ? quote.priority : quote.standard) =
			    price ? price->cap : 0;
		}
	}
	for (const World::GateFare &fare : m_snapshot.gates)
	{
		if (!operated(fare.gateId))
			continue;
		GateRow &row = screen.gates.emplace_back();
		int scaleBps = fare.scaleBps;
		if (const auto draft = m_fareDrafts.find(fare.gateId); draft != m_fareDrafts.end())
		{
			if (draft->second == fare.scaleBps)
				m_fareDrafts.erase(draft);
			else
			{
				scaleBps = draft->second;
				row.edited = true;
			}
		}
		row.gateId = fare.gateId;
		row.farePercent = scaleBps / kPercentBps;
	}

	if (pContent == nullptr)
		return;
	const Content::PortTuning &port = pContent->tuning.ports;
	screen.portCost = port.cost;
	std::uint64_t needed = 0;
	for (const Content::ItemTotes &input : port.inputs)
		needed += input.totes;
	for (const Content::VenueDefinition &venue : Content::SelectedScenario(*pContent).venues)
	{
		if (venue.site.empty())
			continue;
		SiteRow &row = screen.sites.emplace_back(venue.venueId, venue.site);
		row.needed = needed;
		const auto operation =
		    std::ranges::find(m_snapshot.operations, venue.venueId, &Query::OperationView::venueId);
		if (operation != m_snapshot.operations.end())
		{
			// A public port's: tendered for a company to run, whose sealed bid is shown, or run.
			const World::Operation &held = operation->operation;
			row.publicPort = true;
			row.operatorId = held.companyId;
			row.sharePercent = held.shareBps / kPercentBps;
			row.termEndDay = held.companyId.empty() ? 0 : dayOf(held.termEnd);
			if (held.bidClose != 0)
				row.bidHours = std::max<std::int64_t>(1, HoursUntil(held.bidClose, step, seconds));
			const auto bid =
			    std::ranges::find(held.bids, screen.companyId, &World::OperatingBid::companyId);
			row.bidPlaced = bid != held.bids.end();
			int shareBps = row.bidPlaced ? bid->shareBps : kFirstShareBps;
			if (const auto draft = m_operationDrafts.find(venue.venueId);
			    draft != m_operationDrafts.end())
			{
				if (row.bidHours == 0 || (row.bidPlaced && draft->second == bid->shareBps))
					m_operationDrafts.erase(draft);
				else
				{
					shareBps = draft->second;
					row.bidEdited = true;
				}
			}
			row.bidPercent = shareBps / kPercentBps;
			continue;
		}
		const auto view = std::ranges::find(m_snapshot.ports, venue.venueId, &Query::PortView::venueId);
		if (view == m_snapshot.ports.end())
			continue;
		const World::Construction &held = view->construction;
		row.companyId = held.companyId;
		row.phase = std::string{Jettison::Reflect::EnumName(held.phase)};
		row.deadlineDay = dayOf(held.deadline);
		row.own = held.companyId == screen.companyId;
		for (const World::Holding &holding : view->delivered)
			row.delivered += holding.available;
	}
}


void ClientModel::MakeFrontier(double step)
{
	Screen &screen = m_screen;
	const Content::ContentSet *pContent = Loaded();
	const auto hours = [](std::uint64_t milliseconds)
	{
		return static_cast<std::int64_t>(
		    std::ceil(static_cast<double>(milliseconds) / kMillisecondsPerHour));
	};
	screen.runningHours =
	    static_cast<std::int64_t>(static_cast<double>(m_snapshot.running) / kMillisecondsPerHour);
	for (const Query::DepositsView &view : m_snapshot.deposits)
	{
		DepositRow &row = screen.deposits.emplace_back();
		row.regionId = view.regionId;
		row.kind = std::string{Jettison::Reflect::EnumName(view.deposits.kind)};
		for (const World::Lot &reserve : view.deposits.reserves)
			row.reserves += reserve.totes;
		row.frontier = view.deposits.frontier;
		row.concessionCompanyId = view.concession.companyId;
		row.exclusive = view.concession.Exclusive();
		row.hoursLeft = view.concession.id.empty() ? hours(view.deposits.termMilliseconds)
		                                           : hours(view.concession.remainingMilliseconds);
		const auto region =
		    std::ranges::find(m_snapshot.regions, view.regionId, &Query::RegionView::regionId);
		row.colonisable = row.frontier && region != m_snapshot.regions.end() &&
		                  region->governorId.empty() &&
		                  std::ranges::none_of(
		                      m_snapshot.colonies,
		                      [&](const Query::ColonyView &colony)
		                      {
			                      return colony.colony.regionId == view.regionId &&
			                             colony.colony.phase <= World::ColonyPhase::Founded;
		                      });
		if (!row.frontier || pContent == nullptr)
			continue;

		// The venues its haul may go to: one the scenario opens, or a port built, that is public or the
		// player's organisation's.
		for (const Content::VenueDefinition &venue : Content::SelectedScenario(*pContent).venues)
		{
			const auto port =
			    std::ranges::find(m_snapshot.ports, venue.venueId, &Query::PortView::venueId);
			const bool built =
			    venue.site.empty() ||
			    (port != m_snapshot.ports.end() && port->construction.phase == World::PortPhase::Built);
			if (built &&
			    (venue.isPublic || std::ranges::binary_search(m_snapshot.operated, venue.venueId)) &&
			    std::ranges::find(venue.regions, view.regionId, &Content::RegionSelection::regionId) !=
			        venue.regions.end())
				screen.hauls.push_back({view.regionId, venue.venueId});
		}
	}
	const std::uint64_t equipment = pContent != nullptr ? Totes(pContent->tuning.extraction.inputs) : 0;
	for (const Query::ExtractionView &view : m_snapshot.extractions)
	{
		const World::Extraction &held = view.extraction;
		screen.extractions.push_back(
		    {view.extractionId, held.regionId, held.venueId, held.companyId,
		     std::string{Jettison::Reflect::EnumName(held.phase)}, held.companyId == screen.companyId,
		     held.idle, held.extracted, held.received, held.robots, Totes(view.delivered), equipment});
	}
	const std::uint64_t supplies = pContent != nullptr ? Totes(pContent->tuning.colony.inputs) : 0;
	for (const Query::ColonyView &view : m_snapshot.colonies)
	{
		const World::Colony &held = view.colony;
		screen.colonies.push_back(
		    {view.colonyId, held.displayName, held.regionId, held.companyId,
		     std::string{Jettison::Reflect::EnumName(held.phase)}, held.companyId == screen.companyId,
		     Totes(view.delivered), supplies});
		ColonyRow &row = screen.colonies.back();
		row.deposit = held.deposit;
		row.deadlineDay = held.phase == World::ColonyPhase::Gathering ? DayOf(held.deadline, step) : 0;
		row.shortDays = held.shortDays;
		if (pContent == nullptr)
			continue;
		std::uint64_t days = 0;
		for (const Content::TerraformStage &stage : pContent->tuning.colony.terraforming)
			days += stage.days;
		constexpr std::uint64_t kWholePercent = 100;
		if (days > 0)
			row.terraformedPercent = std::min(days, held.terraformedDays) * kWholePercent / days;
		row.takesGoods = held.phase == World::ColonyPhase::Gathering ||
		                 (held.phase == World::ColonyPhase::Founded &&
		                  std::ranges::none_of(
		                      Content::SelectedScenario(*pContent).regions,
		                      [&](const Content::RegionDefinition &region)
		                      { return region.regionId == held.regionId; }));
	}
	if (pContent == nullptr)
		return;
	const Content::ExpeditionTuning &tuning = pContent->tuning.expeditions;
	screen.expeditionServices = tuning.services;
	screen.consignmentFee = pContent->tuning.market.consignmentFeePerToteDay;
	const std::uint64_t kit = Totes(tuning.inputs);
	for (const Query::ExpeditionView &view : m_snapshot.expeditions)
	{
		const World::Expedition &held = view.expedition;
		const auto region =
		    std::ranges::find(m_snapshot.regions, held.regionId, &Query::RegionView::regionId);
		ExpeditionRow &row = screen.expeditions.emplace_back();
		row.expeditionId = view.expeditionId;
		row.sponsorId = held.companyId.empty() ? held.regionId : held.companyId;
		row.venueId = held.venueId;
		row.jumpPoint = held.jumpPoint;
		row.targetSystemId = held.targetSystemId;
		row.targetJumpPoint = held.targetJumpPoint;
		row.phase = std::string{Jettison::Reflect::EnumName(held.phase)};
		row.own = held.companyId.empty()
		              ? region != m_snapshot.regions.end() && region->treasury.has_value()
		              : held.companyId == screen.companyId;
		row.delivered = Totes(view.delivered);
		row.needed = kit;
		row.reserved = held.reserved;
		if (held.phase <= World::ExpeditionPhase::Building)
			row.deadlineDay = DayOf(held.deadline, step);
		if (held.phase == World::ExpeditionPhase::Building)
			row.readyDay = DayOf(held.begun, step) + tuning.workDays;
	}

	// A new one's choices, from the venue the ship is docked at.
	const Query::ShipView *pShip = Ship();
	const Content::VenueDefinition *pVenue =
	    pShip != nullptr ? Content::FindVenue(*pContent, pShip->dockedAt) : nullptr;
	const int origin = pVenue != nullptr ? pContent->galaxy.Find(pVenue->systemId) : -1;
	if (origin < 0)
		return;
	const auto &here = pContent->galaxy.systems[static_cast<std::size_t>(origin)];
	const auto jumpPointsOf = [pContent](const std::string &systemId)
	{
		std::vector<std::string> points;
		const auto system = std::ranges::find(pContent->systems, systemId, &Space::StarSystem::name);
		if (system != pContent->systems.end())
			for (const Space::Body &body : system->bodies)
				if (body.kind == Space::BodyKind::JumpPoint)
					points.push_back(body.name);
		return points;
	};
	screen.jumpPoints = jumpPointsOf(here.name);
	for (const Space::GalaxySystem &system : pContent->galaxy.systems)
	{
		const double lightYears = glm::distance(here.position, system.position);
		if (lightYears >= tuning.leastLightYears)
			screen.systems.push_back({system.name, lightYears});
	}
	std::ranges::sort(screen.systems, {}, &SystemRow::lightYears);
	if (screen.systems.size() > kMostSystems)
		screen.systems.resize(kMostSystems);
	for (SystemRow &system : screen.systems)
		system.jumpPoints = jumpPointsOf(system.systemId);
}


std::string_view ClientModel::GivenName(std::string_view id) const
{
	const Query::NameView *pName =
	    Jettison::Core::FindSorted(m_snapshot.names, id, &Query::NameView::id);
	return pName != nullptr ? std::string_view{pName->displayName} : std::string_view{};
}


std::optional<int> ClientModel::ScoreBeside(std::string_view id) const
{
	const Query::NameView *pName =
	    Jettison::Core::FindSorted(m_snapshot.names, id, &Query::NameView::id);
	if (pName == nullptr || m_snapshot.companies.empty() ||
	    id == m_snapshot.companies.front().companyId)
		return std::nullopt;
	const auto region = std::ranges::find(m_snapshot.regions, id, &Query::RegionView::governorId);
	return region != m_snapshot.regions.end() && region->treasury ? std::nullopt : pName->score;
}


void ClientModel::ListBans(Screen &screen)
{
	const Content::ContentSet *pContent = Loaded();
	const Query::ShipView *pShip = Ship();
	if (pContent == nullptr)
		return;

	// shortcut: the venue's governors' bans, not its operator's, right while every operator that bans
	// governs a region its venue serves; a venue's list in the snapshot when one does not.
	if (const Content::VenueDefinition *pVenue =
	        pShip != nullptr ? Content::FindVenue(*pContent, pShip->dockedAt) : nullptr)
		for (const Query::RegionView &region : m_snapshot.regions)
			if (std::ranges::any_of(
			        pVenue->regions, [&region](const Content::RegionSelection &served)
			        { return served.regionId == region.regionId; }))
				screen.banned.insert(screen.banned.end(), region.bans.begin(), region.bans.end());
	std::ranges::sort(screen.banned);
	const auto repeated = std::ranges::unique(screen.banned);
	screen.banned.erase(repeated.begin(), repeated.end());

	// Only while the screen is up: RmlUi loses track of the options of a list box it has never laid
	// out, and warns of each as a language chosen reads its document again.
	if (!m_regionsShown)
		return;
	for (const Content::ItemSelection &item : Content::SelectedScenario(*pContent).items)
		if (Content::Bannable(*pContent, item.itemId))
			screen.bannable.push_back(item.itemId);
}


void ClientModel::ApplySocial(Screen &screen, const Query::CompanyView &company, double fixedStep)
{
	for (const Query::NameView &named : m_snapshot.names)
		if (named.id == company.companyId)
			screen.socialScore = named.score.value_or(0);
		else if (named.score)
			screen.scored.push_back(named);
	if (const Content::ContentSet *pLoaded = Loaded())
	{
		screen.socialMost = pLoaded->tuning.social.most;
		screen.socialStart = pLoaded->tuning.social.start;
	}
	for (const World::Mark &mark : company.marks | std::views::reverse)
		screen.marks.push_back(
		    {std::string{Jettison::Reflect::EnumName(mark.conduct)},
		     std::format("{:+}", mark.points),
		     static_cast<std::uint64_t>(static_cast<double>(mark.step) * fixedStep / kSecondsPerDay) +
		         1,
		     mark.otherId,
		     {}});
}


void ClientModel::SortLists()
{
	if (!m_sortKey)
		return;

	// Stable, so a list by venue and then item is sorted by item first.
	const auto sort = [this](auto &rows, auto id)
	{
		std::ranges::stable_sort(
		    rows, {}, [this, id](const auto &row) -> const std::string &
		    { return m_sortKey(std::invoke(id, row)); });
	};
	Screen &screen = m_screen;
	sort(screen.goods, &GoodRow::itemId);
	sort(screen.readGoods, &GoodRow::itemId);
	sort(screen.reports, &ReportRow::venueId);
	sort(screen.holdings, &HoldingRow::itemId);
	sort(screen.holdings, &HoldingRow::venueId);
	sort(screen.loose, &LooseRow::itemId);
	sort(screen.loose, &LooseRow::venueId);
	sort(screen.regions, &RegionRow::regionId);
	std::ranges::stable_partition(screen.regions, &RegionRow::governed);
	for (ShipRow &ship : screen.ships)
		sort(ship.soldUnderCost, std::identity{});
	sort(screen.venues, &VenueRow::venueId);
	for (VenueRow &venue : screen.venues)
		sort(venue.denied, std::identity{});
	sort(screen.gates, &GateRow::gateId);
	sort(screen.quotes, &QuoteRow::venueId);
	sort(screen.sites, &SiteRow::venueId);
	sort(screen.deposits, &DepositRow::regionId);
	sort(screen.hauls, &HaulRow::venueId);
	sort(screen.hauls, &HaulRow::regionId);
	sort(screen.jumpPoints, std::identity{});
	for (SystemRow &system : screen.systems)
		sort(system.jumpPoints, std::identity{});
	sort(screen.companies, std::identity{});
	sort(screen.banned, std::identity{});
	sort(screen.bannable, std::identity{});
	for (RegionRow &region : screen.regions)
		sort(region.bans, std::identity{});
	for (RouteGroup &group : screen.routes)
		sort(group.venues, &RouteRow::venueId);
}


void ClientModel::MakeStopChoices()
{
	const Content::ContentSet *pContent = Loaded();
	std::set<std::string> venues;
	std::set<std::string> goods;
	for (const ShipRow &ship : m_screen.ships)
		for (const StopRow &stop : ship.stops)
		{
			venues.insert(stop.venueId);
			goods.insert(stop.itemId);
		}
	for (const Query::MarketView &market : m_snapshot.markets)
	{
		venues.insert(market.report.venueId);
		for (const World::Line &line : market.report.lines)
		{
			const Core::ItemNode *pItem =
			    pContent != nullptr ? Content::FindItem(*pContent, line.itemId) : nullptr;
			if (pItem == nullptr || !pItem->licensed)
				goods.insert(line.itemId);
		}
	}
	m_screen.stopVenues.assign(venues.begin(), venues.end());
	m_screen.stopGoods.assign(goods.begin(), goods.end());
	if (pContent != nullptr)
	{
		m_screen.stopSharePercent = std::llround(
		    pContent->tuning.autopilot.players.lotShare * static_cast<double>(kFullPercent));
		m_screen.policyScripts = !pContent->policyScripts.empty();
	}
}


void ClientModel::MakeFuelWanted(double step)
{
	const Content::ContentSet *pContent = Loaded();
	const Query::ShipView *pShip = Ship();
	if (pContent == nullptr || pShip == nullptr)
		return;
	std::set<std::string> pellets;
	for (const auto &[driveId, drive] : pContent->driveClasses)
		pellets.insert(drive.pelletItemId);
	for (const std::string &itemId : pellets)
	{
		const Core::ItemNode *pItem = Content::FindItem(*pContent, itemId);
		if (pItem == nullptr)
			continue;
		const auto tote = [&](std::int64_t raw)
		{ return std::llround(Price(raw) * Content::UnitsPerTote(*pItem)); };
		const auto lineOf = [&](const Query::MarketView &market) -> const World::Line *
		{
			const auto line = std::ranges::find(market.report.lines, itemId, &World::Line::itemId);
			return line == market.report.lines.end() ? nullptr : &*line;
		};
		for (const Query::MarketView &market : m_snapshot.markets)
		{
			const World::Line *pLine = lineOf(market);
			const Content::VenueDefinition *pVenue =
			    Content::FindVenue(*pContent, market.report.venueId);
			if (pLine == nullptr || pVenue == nullptr)
				continue;

			// The least asked about its own planet, or else anywhere, under what it bids.
			std::tuple<bool, std::int64_t, std::string> seller{true, pLine->Bid(), {}};
			for (const Query::MarketView &other : m_snapshot.markets)
			{
				const World::Line *pOther = lineOf(other);
				const Content::VenueDefinition *pAt =
				    Content::FindVenue(*pContent, other.report.venueId);
				if (pOther != nullptr && pAt != nullptr && pOther->Ask() > 0 &&
				    pOther->Ask() < pLine->Bid())
					seller = std::min(
					    seller,
					    {pAt->planetId != pVenue->planetId, pOther->Ask(), other.report.venueId});
			}
			const auto &[farther, asked, sellerId] = seller;
			if (sellerId.empty())
				continue;
			const auto entry = std::ranges::find(pVenue->market, itemId, &Content::MarketEntry::itemId);
			std::uint64_t offered = 0;
			for (const World::Level &ask : pLine->asks)
				offered += ask.totes;

			// A report cut at its most prices may leave out what makes up the reserve.
			if (entry == pVenue->market.end() || entry->production > 0.0 || offered >= entry->stock ||
			    pLine->asks.size() == World::kReportLevels)
				continue;
			FuelWantedRow &row = m_screen.fuelWanted.emplace_back();
			row.venueId = market.report.venueId;
			row.itemId = itemId;
			row.pays = tote(pLine->Bid());
			row.sellerId = sellerId;
			row.costs = tote(asked);
			row.ageMinutes = static_cast<std::uint64_t>(
			    static_cast<double>(m_snapshot.step - market.report.observed) * step /
			    kSecondsPerMinute);
			if (m_snapshot.tripsOf == pShip->shipId)
				if (const auto trip = std::ranges::find(
				        m_snapshot.trips, row.venueId, &Manifest::Travel::Trip::venueId);
				    trip != m_snapshot.trips.end())
					row.hours = trip->seconds / kSecondsPerHour;
		}
	}
	std::ranges::stable_sort(m_screen.fuelWanted, std::greater{}, &FuelWantedRow::pays);
	if (!pShip->dockedAt.empty())
		if (const auto call =
		        Manifest::Travel::FuelCallOf(*pContent, pShip->hullId, pShip->fuel, pShip->fuelTanks))
			m_screen.fuelCall = call->credits;
}


void ClientModel::MakeRoutes()
{
	const Query::ShipView *pShip = Ship();
	if (pShip == nullptr)
		return;
	const Content::ContentSet *pContent = Loaded();
	const Content::ScenarioDefinition *pScenario =
	    pContent != nullptr ? &Content::SelectedScenario(*pContent) : nullptr;
	m_screen.raiders = pScenario != nullptr && pScenario->raids;
	const auto share = [](double needed, double most)
	{ return most > 0.0 ? static_cast<std::int64_t>(std::ceil(needed / most * kFullPercent)) : 0; };

	const Content::ShipClassSpec *pHull =
	    pContent != nullptr ? Content::FindHull(*pContent, pShip->hullId) : nullptr;
	const double airSeconds = pHull != nullptr
	                              ? World::AirOf(
	                                    *pContent, *pHull, pShip->systems, pShip->lifeSupport,
	                                    World::PeopleOf(pShip->passengers))
	                                        .Days() *
	                                    Jettison::Time::kSecondsPerDay
	                              : std::numeric_limits<double>::infinity();

	if (pHull != nullptr && pHull->occupants.value_or(0) > 0 && std::isfinite(airSeconds))
		m_screen.airDays = airSeconds / Jettison::Time::kSecondsPerDay;

	// Whether the latest report of the venue shows pellets for the ship's drive on sale.
	const Content::DriveDefinition *pDrive =
	    pContent != nullptr ? Content::DriveOf(*pContent, pShip->hullId) : nullptr;
	const auto sellsPellets = [&](const std::string &venueId)
	{
		return std::ranges::any_of(
		    m_snapshot.markets,
		    [&](const Query::MarketView &market)
		    {
			    return market.report.venueId == venueId &&
			           std::ranges::any_of(
			               market.report.lines, [&](const World::Line &line)
			               { return line.itemId == pDrive->pelletItemId && line.Ask() > 0; });
		    });
	};

	// Each with how it is ordered: how far off it is, whether no way leads there, and its lanes.
	using Order = std::tuple<Manifest::Travel::Reach, bool, std::uint32_t>;
	std::map<std::pair<std::string, std::string>, std::pair<Order, RouteGroup>> places;
	const std::vector<Manifest::Travel::Trip> none;
	for (const Manifest::Travel::Trip &trip :
	     m_snapshot.tripsOf == pShip->shipId ? m_snapshot.trips : none)
	{
		const auto [place, first] = places.try_emplace({trip.systemId, trip.planetId});
		auto &[order, group] = place->second;
		const Order at{trip.reach, trip.result == Result::NoCourse, trip.jumps};
		order = first ? at : std::min(order, at);
		if (first)
		{
			group.system = trip.systemId;
			group.planet = trip.planetId;
			group.reach = Jettison::Reflect::EnumName(trip.reach);
		}
		group.jumps = std::get<std::uint32_t>(order);
		RouteRow &row = group.venues.emplace_back();
		row.venueId = trip.venueId;
		if (trip.result != Result::Succeeded)
			row.refusal = Jettison::Reflect::EnumName(trip.result);
		row.charges = trip.charges;
		row.fuelPercent = std::max(
		    share(trip.needed.reactionMass, pShip->fuelTanks.reactionMass),
		    share(trip.needed.pellets, pShip->fuelTanks.pellets));
		row.gates = trip.gates;
		row.hours = trip.seconds / kSecondsPerHour;
		row.airShort = trip.result == Result::Succeeded && trip.seconds > airSeconds;
		row.fuelShort =
		    trip.result == Result::Succeeded && trip.seconds > 0.0 && pDrive != nullptr &&
		    Manifest::Travel::FuelCallOf(*pContent, pShip->hullId, trip.left, pShip->fuelTanks) &&
		    !sellsPellets(trip.venueId);
		row.raidPercent = static_cast<double>(trip.raidBps) / kBpsPerPercent;
		row.premium = trip.premium;
		row.insured = trip.insured;
		row.banned = trip.customs.banned;
		for (const World::Lot &lot : trip.customs.contraband)
			row.contraband.push_back({lot.itemId, lot.totes});
		row.searchPercent = trip.customs.searchBps / kPercentBps;
		row.searchFine = trip.customs.fine;
		for (const World::Party &party : pShip->passengers)
			row.passengers += party.destinationId == trip.venueId ? party.people : 0;
	}
	std::vector<std::pair<Order, RouteGroup>> groups;
	groups.reserve(places.size());
	for (auto &[ids, group] : places)
		groups.push_back(std::move(group));
	std::ranges::stable_sort(groups, {}, &std::pair<Order, RouteGroup>::first);
	for (auto &[order, group] : groups)
	{
		std::ranges::sort(group.venues, {}, &RouteRow::venueId);
		m_screen.routes.push_back(std::move(group));
	}
}


GalaxyMap ClientModel::Map()
{
	const Content::ContentSet *pContent = Loaded();
	if (pContent == nullptr)
		return {};
	const Query::ShipView *pShip = Ship();
	std::vector<std::string> open;
	for (const Manifest::Travel::Trip &trip : m_snapshot.trips)
		open.push_back(trip.venueId);
	if (pShip != nullptr)
		for (const Query::ShipView &ship : m_snapshot.companies.front().ships)
			if (!ship.dockedAt.empty())
				open.push_back(ship.dockedAt);

	// Where it goes and came from, while no quote names them.
	if (pShip != nullptr && pShip->journey)
		open.push_back(pShip->journey->venueId);
	for (const auto &[shipId, venueId] : m_lastDocked)
		open.push_back(venueId);
	const auto source = [this](const Query::ShipView *pSeen) -> ShipSource
	{
		const auto docked = pSeen != nullptr ? m_lastDocked.find(pSeen->shipId) : m_lastDocked.end();
		return {
		    pSeen,
		    docked != m_lastDocked.end() ? std::string_view{docked->second} : std::string_view{}};
	};
	std::vector<ShipSource> others;
	if (pShip != nullptr)
		for (const Query::ShipView &ship : m_snapshot.companies.front().ships)
			if (&ship != pShip)
				others.push_back(source(&ship));
	return MakeGalaxyMap(
	    *pContent, {.open = open,
	                .expeditions = m_snapshot.expeditions,
	                .gates = m_snapshot.gates,
	                .ship = source(pShip),
	                .others = others});
}


World::Terms ClientModel::Posted(const Query::MarketView &market)
{
	const Content::ContentSet *pContent = Loaded();
	return market.terms.value_or(
	    World::Terms{0, pContent != nullptr ? pContent->tuning.bookings.priorityBps : 0, {}});
}


const Content::ContentSet *ClientModel::Loaded()
{
	if (m_services)
		return &m_services->fleet.Content();
	if (!m_content && m_contents && m_pRemote->Welcomed())
		m_content = m_contents(m_pRemote->Welcomed()->scenario);
	return m_content ? &*m_content : nullptr;
}


std::uint64_t ClientModel::LitresPerTote(std::string_view itemId)
{
	const Content::ContentSet *pContent = Loaded();
	const Core::ItemNode *pItem = pContent ? Content::FindItem(*pContent, itemId) : nullptr;
	return pItem ? Content::LitresPerTote(*pItem) : Core::kLitresPerTote;
}


const Query::ShipView *ClientModel::Ship() const
{
	if (m_snapshot.companies.empty() || m_snapshot.companies.front().ships.empty())
		return nullptr;
	const std::vector<Query::ShipView> &ships = m_snapshot.companies.front().ships;
	const auto chosen = std::ranges::find(ships, m_shipId, &Query::ShipView::shipId);
	return chosen != ships.end() ? &*chosen : &ships.front();
}


void ClientModel::ChooseShip(std::string shipId)
{
	const ShipRow *pNow = ChosenShip(m_screen);
	if (pNow != nullptr)
	{
		// One sold since it was shown.
		if (std::ranges::find(m_screen.ships, shipId, &ShipRow::shipId) == m_screen.ships.end())
			return;
		if (pNow->shipId != shipId)
		{
			LetGo(pNow->shipId);
			AskName({});
		}
	}
	m_shipId = std::move(shipId);
	MakeViews();
}


void ClientModel::LetGo(const std::string &shipId)
{
	// Asked for and not yet taken, it is left as soon as it is; the pilot waits on no answer.
	if (AtHelm() || m_helmAsked)
		(void)Send(
		    Manifest::Travel::kHelm, Manifest::Travel::kHelmVersion,
		    Manifest::Travel::Helm{shipId, false}, Answer::Ignored);
	m_helmAsked = false;
	m_autoDocking = false;
	m_handover.reset();
	m_flying = false;
	m_flightAt = {};
	m_pPrediction.reset();
}


FleetScreen ClientModel::Ships()
{
	return MakeFleet(
	    m_snapshot, m_screen.ships, Loaded(),
	    m_pWorld != nullptr ? m_pWorld->FixedStep() : Host::kFixedStep);
}


Receipt ClientModel::Refuse(Result result)
{
	m_waiting.clear();
	m_refused.reset();
	Conclude(result);
	return {Receipt::Status::Refused, result};
}


void ClientModel::Conclude(Result result)
{
	if (!m_refused && result != Result::Succeeded)
		m_refused = result;
	if (m_waiting.empty())
		m_last = m_refused.value_or(result);
}


void ClientModel::Hear(std::uint64_t sequence, Result result)
{
	if (const auto asked =
	        std::ranges::find(m_waiting, sequence, &std::pair<Command::Actor, std::uint64_t>::second);
	    asked != m_waiting.end())
	{
		m_waiting.erase(asked);
		Conclude(result);
	}
	if (m_handover && m_handover->second == sequence)
		HandOver(std::exchange(m_handover, std::nullopt)->first, result);
}


void ClientModel::Receive()
{
	if (m_unreadable)
		return;
	std::vector<Remote::Reply> replies;
	try
	{
		replies = m_pRemote->Poll();
	}
	catch (const std::exception &error)
	{
		// A server that answers in another shape than its version's, as the console treats one.
		Jettison::Core::Log(
		    Jettison::Core::Severity::Error, kClient, "The server sent what the client cannot read: {}",
		    error.what());
		m_unreadable = true;
		m_reconnecting = false;
		m_pRemote->Disconnect();
		return;
	}
	for (const Remote::Reply &reply : replies)
	{
		// A reply to a request whose sequence a newer one has taken answers nothing the model sent
		// under it now.
		if (!m_outbox.Hear(reply) || reply.receipt.status == Receipt::Status::Queued)
			continue;
		if (m_pPrediction && reply.receipt.status == Receipt::Status::Completed)
			m_pPrediction->Completed(reply.sequence, reply.receipt.step);
		Hear(reply.sequence, reply.receipt.result);
	}
	if (!m_welcomed && m_pRemote->Welcomed())
		TakeWelcome();
	TakeAccounts();
	if (m_pRemote->Closed())
		Redial();
}


void ClientModel::TakeAccounts()
{
	if (!m_accountAsked)
		return;
	const std::optional<Remote::AccountReply> &reply = m_pRemote->Accounts();
	if (reply && reply->id == *m_accountAsked)
	{
		m_screen.accounts.clear();
		for (const Remote::AccountView &account : reply->accounts)
			m_screen.accounts.push_back(
			    {account.id, account.email, std::string{Remote::RoleName(account.role)}, account.locked,
			     account.token});

		// The file holds only its digest, so it stays until the admin has it.
		if (!reply->token.empty())
			m_screen.issuedToken = reply->token;
		m_screen.accountStatus = reply->refusal;
	}
	else if (m_pRemote->Closed())
		m_screen.accountUnanswered = true;
	else
		return;
	m_accountAsked.reset();
	m_screen.accountBusy = false;
}


void ClientModel::Follow()
{
	const auto now = std::chrono::steady_clock::now();
	for (const Remote::Flight &flight : m_pRemote->TakeFlights())
	{
		// Of the ship let go for another, till the server has heard; or the other's, flown elsewhere.
		if (const ShipRow *pShip = ChosenShip(m_screen);
		    pShip != nullptr && pShip->shipId != flight.ship.shipId)
			continue;

		// Another of the actor's sessions steers: this one watches, and leaves the helm at once.
		if (!flight.steers)
		{
			m_flightAt = {};
			continue;
		}
		m_flightAt = now;

		// Made at the first Flight of the ship chosen in a station's frame, and again once it flies in
		// another's.
		if (m_pPrediction && (m_pPrediction->Newest().frame != flight.frame ||
		                      m_pPrediction->Newest().ship.shipId != flight.ship.shipId))
			m_pPrediction.reset();
		if (!m_pPrediction && m_contents && m_pRemote->Welcomed() && !m_screen.ships.empty() &&
		    ChosenShip(m_screen)->shipId == flight.ship.shipId)
		{
			if (!m_content)
				m_content = m_contents(m_pRemote->Welcomed()->scenario);
			if (Content::FindVenue(*m_content, flight.frame) != nullptr)
				m_pPrediction = std::make_shared<Prediction>(
				    *m_content, flight, ChosenShip(m_screen)->hullId, m_screen.companyId);
		}
		if (m_pPrediction)
			m_pPrediction->Take(flight);
	}
	if (!AtHelm())
		m_pPrediction.reset();
}


void ClientModel::TakeWelcome()
{
	m_welcomed = true;
	m_reconnecting = false;
	m_outbox.Welcome(*m_pRemote);
}


void ClientModel::Redial()
{
	// Only a connection lost after a welcome on this server is made again: a refusal, of the
	// connection or of its content, stops and the closing says why.
	m_reconnecting = m_dial && m_outbox.Redials(*m_pRemote);
	const auto now = std::chrono::steady_clock::now();
	if (!m_reconnecting || now < m_redialAt)
		return;
	m_redialAt = now + kRedialInterval;
	try
	{
		std::unique_ptr<Remote::Client> pRemote = m_dial();
		m_pRemote = pRemote.get();
		m_pRedialled = std::move(pRemote);
		m_welcomed = false;
	}
	catch (const std::exception &error)
	{
		Jettison::Core::Log(
		    Jettison::Core::Severity::Error, kClient, "The server cannot be dialled again: {}",
		    error.what());
		m_dial = nullptr;
		m_reconnecting = false;
	}
}


Receipt ClientModel::Admit(
    const Command::Actor &actor, std::string_view command, std::uint32_t version,
    std::span<const std::byte> payload, Answer answer)
{
	const auto refused = [this, answer](Result result)
	{
		if (answer == Answer::Awaited)
			return Refuse(result);
		if (answer == Answer::Joined)
			Conclude(result);
		return Receipt{Receipt::Status::Refused, result};
	};
	const auto queued = [&](std::uint64_t sequence)
	{
		m_sent = sequence;
		if (answer == Answer::Ignored)
			return;
		if (answer == Answer::Awaited)
		{
			m_waiting.clear();
			m_refused.reset();
		}
		m_waiting.emplace_back(actor, sequence);
		m_last.reset();
	};
	if (m_pRemote != nullptr)
	{
		if (Closed() && !m_reconnecting)
			return refused(Result::NotAuthorised);

		// Kept until heard complete or refused; one that cannot be sent now, the connection lost, is
		// sent once reconnected.
		const std::optional<Remote::Outbox::Sent> sent =
		    m_outbox.Send(*m_pRemote, command, version, payload);
		if (!sent)
			return refused(Result::NotAuthorised);
		queued(sent->sequence);
		return {Receipt::Status::Queued, Result::Succeeded, 0};
	}
	const std::uint64_t sequence = m_services->requests.NextSequence(actor);
	const Receipt receipt =
	    m_services->requests.Admit(*m_pWorld, actor, sequence, std::string{command}, version, payload);
	if (receipt.status == Receipt::Status::Refused)
		return refused(receipt.result);
	queued(sequence);
	return receipt;
}


template <typename T>
Receipt ClientModel::Send(
    std::string_view command, std::uint32_t version, const T &payload, Answer answer)
{
	const std::vector<std::byte> bytes =
	    Jettison::Serialise::BinaryArchive::Write(payload, Jettison::Serialise::FormatVersion{version});
	return Admit({ActorKind::Principal, m_screen.principal}, command, version, bytes, answer);
}


Receipt ClientModel::Provision(std::string principal, std::string companyName, std::string shipName)
{
	if (m_screen.provisioned)
		return Refuse(Result::AlreadyProvisioned);
	if (m_pRemote != nullptr)
		principal = m_screen.principal;
	const std::vector<std::byte> bytes = Jettison::Serialise::BinaryArchive::Write(
	    Company::Provision{principal, principal, companyName, shipName},
	    Jettison::Serialise::FormatVersion{Company::kVersion});
	const Receipt receipt = Admit(
	    m_pRemote != nullptr ? Command::Actor{ActorKind::Principal, principal} : kHarness,
	    Company::kProvision, Company::kVersion, bytes);
	if (receipt.status != Receipt::Status::Refused)
	{
		m_screen.principal = std::move(principal);
		m_screen.companyName = std::move(companyName);
	}
	return receipt;
}


Receipt ClientModel::Buy(std::string_view itemId)
{
	const auto good = std::ranges::find(m_screen.goods, itemId, &GoodRow::itemId);
	if (good == m_screen.goods.end())
		return Refuse(Result::NotDocked);
	return Send(
	    Trade::kPlace, Trade::kVersion,
	    Trade::Place{m_screen.venueId, good->itemId, World::Side::Buy, 1, good->askRaw});
}


Receipt ClientModel::Sell(std::string_view itemId)
{
	const auto good = std::ranges::find(m_screen.goods, itemId, &GoodRow::itemId);
	if (good == m_screen.goods.end())
		return Refuse(Result::NotDocked);
	return Send(
	    Trade::kPlace, Trade::kVersion,
	    Trade::Place{m_screen.venueId, good->itemId, World::Side::Sell, 1, good->bidRaw});
}


Receipt ClientModel::Consign(std::string_view itemId)
{
	const auto good = std::ranges::find(m_screen.goods, itemId, &GoodRow::itemId);
	if (good == m_screen.goods.end())
		return Refuse(Result::NotDocked);
	return Send(
	    Trade::kConsign, Trade::kVersion,
	    Trade::Consign{m_screen.venueId, good->itemId, good->held, good->askRaw});
}


Receipt ClientModel::IssueReceipt(std::string_view itemId)
{
	const auto good = std::ranges::find(m_screen.goods, itemId, &GoodRow::itemId);
	if (good == m_screen.goods.end())
		return Refuse(Result::NotDocked);
	return Send(
	    Trade::kIssueWarrant, Trade::kVersion,
	    Trade::IssueWarrant{m_screen.venueId, good->itemId, good->held});
}


Receipt ClientModel::OfferReceipt(const std::string &receiptId)
{
	const auto row = std::ranges::find(m_screen.receipts, receiptId, &ReceiptRow::receiptId);
	if (row == m_screen.receipts.end())
		return Refuse(Result::UnknownTarget);
	return Send(Trade::kOfferWarrant, Trade::kVersion, Trade::OfferWarrant{receiptId, row->value});
}


Receipt ClientModel::WithdrawReceipt(const std::string &receiptId)
{
	return Send(Trade::kOfferWarrant, Trade::kVersion, Trade::OfferWarrant{receiptId, 0});
}


Receipt ClientModel::BuyReceipt(const std::string &receiptId)
{
	const auto row = std::ranges::find(m_screen.receipts, receiptId, &ReceiptRow::receiptId);
	if (row == m_screen.receipts.end())
		return Refuse(Result::UnknownTarget);
	return Send(
	    Trade::kBuyWarrant, Trade::kVersion, Trade::BuyWarrant{receiptId, row->totes, row->price});
}


Receipt ClientModel::CollectReceipt(const std::string &receiptId)
{
	const auto row = std::ranges::find(m_screen.receipts, receiptId, &ReceiptRow::receiptId);
	if (row == m_screen.receipts.end())
		return Refuse(Result::UnknownTarget);
	return Send(Trade::kCollectWarrant, Trade::kVersion, Trade::CollectWarrant{receiptId, row->totes});
}


Receipt ClientModel::OfferForward(
    std::string itemId, std::uint64_t totes, std::int64_t price, std::uint32_t days, bool sell)
{
	if (m_screen.venueId.empty())
		return Refuse(Result::NotDocked);
	return Send(
	    Trade::kOfferForward, Trade::kVersion,
	    Trade::OfferForward{m_screen.venueId, std::move(itemId), totes, price, days, sell});
}


Receipt ClientModel::AcceptForward(const std::string &forwardId)
{
	const auto view = std::ranges::find(m_snapshot.forwards, forwardId, &Query::ForwardView::forwardId);
	if (view == m_snapshot.forwards.end())
		return Refuse(Result::UnknownTarget);
	return Send(
	    Trade::kAcceptForward, Trade::kVersion,
	    Trade::AcceptForward{
	        forwardId, view->forward.totes, view->forward.price, view->forward.dueStep});
}


Receipt ClientModel::WithdrawForward(const std::string &forwardId)
{
	return Send(Trade::kWithdrawForward, Trade::kVersion, Trade::WithdrawForward{forwardId});
}


Receipt ClientModel::DeliverForward(const std::string &forwardId)
{
	const auto row = std::ranges::find(m_screen.forwards, forwardId, &ForwardRow::forwardId);
	if (row == m_screen.forwards.end() || row->receiptId.empty())
		return Refuse(Result::UnknownTarget);
	return Send(
	    Trade::kDeliverForward, Trade::kVersion, Trade::DeliverForward{forwardId, row->receiptId});
}


Receipt ClientModel::AskLoan(
    const std::string &receiptId, std::int64_t principal, int percent, std::uint32_t days)
{
	if (percent > m_screen.loanMostPercent)
		return Refuse(Result::RateTooHigh);
	return Send(
	    Trade::kAskLoan, Trade::kVersion,
	    Trade::AskLoan{receiptId, principal, percent * kPercentBps, days});
}


Receipt ClientModel::GrantLoan(const std::string &loanId)
{
	const auto row = std::ranges::find(m_screen.loans, loanId, &LoanRow::loanId);
	if (row == m_screen.loans.end())
		return Refuse(Result::UnknownTarget);
	return Send(
	    Trade::kGrantLoan, Trade::kVersion,
	    Trade::GrantLoan{loanId, row->principal, row->interest, static_cast<std::uint32_t>(row->days)});
}


Receipt ClientModel::EndLoan(const std::string &loanId)
{
	return Send(Trade::kEndLoan, Trade::kVersion, Trade::EndLoan{loanId});
}


Receipt ClientModel::BidAuction(const std::string &auctionId)
{
	const auto row = std::ranges::find(m_screen.auctions, auctionId, &AuctionRow::auctionId);
	if (row == m_screen.auctions.end())
		return Refuse(Result::UnknownTarget);
	return Send(Trade::kBidAuction, Trade::kVersion, Trade::BidAuction{auctionId, row->least});
}


Receipt ClientModel::Cancel(std::string orderId)
{
	return Send(Trade::kCancel, Trade::kVersion, Trade::Cancel{std::move(orderId)});
}


Receipt ClientModel::Load(std::string_view itemId)
{
	const auto good = std::ranges::find(m_screen.goods, itemId, &GoodRow::itemId);
	if (good == m_screen.goods.end())
		return Refuse(Result::NotDocked);
	return Send(
	    Company::kLoad, Company::kVersion,
	    Company::Move{ChosenShip(m_screen)->shipId, m_screen.venueId, good->itemId, good->held});
}


Receipt ClientModel::Unload(std::string_view itemId)
{
	const auto good = std::ranges::find(m_screen.goods, itemId, &GoodRow::itemId);
	if (good == m_screen.goods.end())
		return Refuse(Result::NotDocked);
	return Send(
	    Company::kUnload, Company::kVersion,
	    Company::Move{ChosenShip(m_screen)->shipId, m_screen.venueId, good->itemId, good->aboard});
}


void ClientModel::SetThrust(std::int64_t percent)
{
	m_screen.thrustPercent = std::clamp<std::int64_t>(percent, 1, kFullPercent);
}


void ClientModel::SetAcceleration(std::int64_t tenths)
{
	m_screen.accelerationTenths = std::clamp(tenths, kLeastTenths, kMostTenths);
}


Receipt ClientModel::Travel(std::string venueId)
{
	if (m_screen.ships.empty())
		return Refuse(Result::UnknownTarget);
	namespace Journeys = Manifest::Travel;
	const Query::Burn burn = BurnOf(m_screen);
	return Send(
	    Journeys::kTravel, Journeys::kVersion,
	    Journeys::Travel{
	        ChosenShip(m_screen)->shipId, std::move(venueId), burn.thrustBps, burn.accelerationMilliG});
}


Receipt ClientModel::SetInsurance(std::string_view when, std::string shipId)
{
	const entt::meta_any chosen = Jettison::Reflect::EnumValue(entt::resolve<World::Insure>(), when);
	if (!chosen)
		return Refuse(Result::InvalidQuantity);
	return Send(
	    Manifest::Travel::kSetInsurance, Manifest::Travel::kInsuranceVersion,
	    Manifest::Travel::SetInsurance{std::move(shipId), chosen.cast<World::Insure>()});
}


Receipt ClientModel::ClaimInsurance(std::string shipId)
{
	return Send(
	    Manifest::Travel::kClaimInsurance, Manifest::Travel::kInsuranceVersion,
	    Manifest::Travel::ClaimInsurance{std::move(shipId)});
}


Receipt ClientModel::CallFuel()
{
	if (m_screen.ships.empty())
		return Refuse(Result::UnknownTarget);
	return Send(
	    Manifest::Travel::kCallFuel, Manifest::Travel::kCallFuelVersion,
	    Manifest::Travel::CallFuel{ChosenShip(m_screen)->shipId});
}


Receipt ClientModel::Helm(bool take)
{
	if (m_screen.ships.empty())
		return Refuse(Result::UnknownTarget);
	namespace Journeys = Manifest::Travel;

	// A helm taken or left sends its first controls afresh.
	m_flying = false;
	m_helmAsked = take;
	return Send(
	    Journeys::kHelm, Journeys::kHelmVersion, Journeys::Helm{ChosenShip(m_screen)->shipId, take});
}


Receipt ClientModel::AutoDock()
{
	if (m_screen.ships.empty() || m_reference.empty())
		return Refuse(Result::UnknownTarget);
	if (!AtHelm())
		return Refuse(Result::NotAuthorised);
	const ShipRow &ship = *ChosenShip(m_screen);
	if (!ship.dockedAt.empty())
		return Refuse(Result::AlreadyThere);
	if (m_handover)
		return {Receipt::Status::Queued, Result::Succeeded, 0};

	// Coming in to it already, its berth asked for, the docks need only the helm.
	if (ship.leg != Jettison::Reflect::EnumName(World::Leg::Arriving) ||
	    ship.destination != m_reference)
	{
		const Receipt asked = Travel(m_reference);
		if (asked.status != Receipt::Status::Refused)
			m_handover.emplace(Handover::Approach, m_sent);
		return asked;
	}
	return HandHelm(Handover::Leave, Answer::Awaited);
}


Receipt ClientModel::HandHelm(Handover step, Answer answer)
{
	// A helm taken or left sends its first controls afresh.
	m_flying = false;
	m_helmAsked = step == Handover::Take;
	const Receipt receipt = Send(
	    Manifest::Travel::kHelm, Manifest::Travel::kHelmVersion,
	    Manifest::Travel::Helm{ChosenShip(m_screen)->shipId, step == Handover::Take}, answer);
	if (receipt.status != Receipt::Status::Refused)
		m_handover.emplace(step, m_sent);
	return receipt;
}


void ClientModel::HandOver(Handover step, Result result)
{
	const bool done = result == Result::Succeeded;
	switch (step)
	{
		case Handover::Approach:
			m_autoDocking = done && (!AtHelm() || HandHelm(Handover::Leave, Answer::Ignored).status !=
			                                          Receipt::Status::Refused);
			break;

		// Refused, navigation may have taken the helm as the journey began (D-155).
		case Handover::Leave: m_autoDocking = done || result == Result::NotAuthorised; break;
		case Handover::Take: m_autoDocking = !done; break;
	}
}


Receipt ClientModel::TakeBack()
{
	if (!m_autoDocking)
		return Refuse(Result::NotAuthorised);
	if (m_handover && m_handover->first == Handover::Take)
		return {Receipt::Status::Queued, Result::Succeeded, 0};
	return HandHelm(Handover::Take, Answer::Awaited);
}


Receipt ClientModel::Fly(Manifest::Travel::Fly controls)
{
	if (m_screen.ships.empty())
		return Refuse(Result::UnknownTarget);
	controls.shipId = ChosenShip(m_screen)->shipId;

	// Over a connection, predicted from the step it is sent at, under the sequence it takes.
	const std::optional<std::uint64_t> sequence = m_outbox.Next();
	const Receipt receipt =
	    Send(Manifest::Travel::kFly, Manifest::Travel::kHelmVersion, controls, Answer::Ignored);
	if (m_pPrediction && sequence && receipt.status == Receipt::Status::Queued)
		m_pPrediction->Steer(controls, *sequence);
	return receipt;
}


std::optional<Receipt> ClientModel::Pilot(const Jettison::Physics::FlightControls &controls)
{
	const Jettison::Sim::SimWorld *pWorld =
	    m_pPrediction ? &std::as_const(*m_pPrediction).World() : m_pWorld;
	if (pWorld == nullptr || m_screen.ships.empty())
		return std::nullopt;
	Manifest::Travel::Fly fly = Quantise(controls);
	fly.referenceVenueId = m_reference;
	const auto steps = [pWorld](double seconds)
	{
		return Jettison::Time::StepsFor(seconds, pWorld->FixedStep(), Jettison::Time::StepRounding::Up)
		    .value_or(1);
	};
	const std::uint64_t since = pWorld->Clock().Step() - m_flownAt;
	const bool changed = fly.linear != m_flown.linear || fly.angular != m_flown.angular ||
	                     fly.assist != m_flown.assist ||
	                     fly.referenceVenueId != m_flown.referenceVenueId;
	const bool due = !m_flying || (changed && since >= steps(kFlyLeastSeconds)) ||
	                 since >= steps(kFlyKeepAliveSeconds);
	if (!due)
		return std::nullopt;
	const Receipt receipt = Fly(fly);
	if (receipt.status != Receipt::Status::Refused)
	{
		m_flown = fly;
		m_flownAt = pWorld->Clock().Step();
		m_flying = true;
	}
	return receipt;
}


bool ClientModel::AtHelm() const
{
	if (m_pRemote != nullptr)
		return std::chrono::steady_clock::now() - m_flightAt <=
		       std::chrono::duration<double>{kFlightLapseSeconds};
	const entt::entity ship = ShipEntity();
	return ship != entt::null && m_pWorld->Registry().all_of<Jettison::Sim::Helm>(ship);
}


entt::entity ClientModel::ShipEntity() const
{
	if (m_pPrediction)
		return m_pPrediction->Ship();
	if (m_pWorld == nullptr || m_screen.ships.empty())
		return entt::null;
	return m_services->identities.Find(World::Kind::Ship, ChosenShip(m_screen)->shipId);
}


entt::entity ClientModel::StationEntity() const
{
	if (m_pPrediction)
		return m_pPrediction->Fleet().StationOf(m_pPrediction->World().Registry(), m_reference);
	if (m_pWorld == nullptr || m_reference.empty())
		return entt::null;
	return m_services->fleet.StationOf(m_pWorld->Registry(), m_reference);
}


const Manifest::Travel::Fleet *ClientModel::Fleet() const
{
	if (m_pPrediction)
		return &m_pPrediction->Fleet();
	return m_services ? &m_services->fleet : nullptr;
}


Receipt ClientModel::Undock()
{
	if (m_screen.ships.empty())
		return Refuse(Result::UnknownTarget);
	namespace Journeys = Manifest::Travel;
	return Send(
	    Journeys::kUndock, Journeys::kHelmVersion, Journeys::Undock{ChosenShip(m_screen)->shipId});
}


Receipt ClientModel::Gear(bool out)
{
	if (m_screen.ships.empty())
		return Refuse(Result::UnknownTarget);
	namespace Journeys = Manifest::Travel;
	const Receipt receipt = Send(
	    Journeys::kGear, Journeys::kHelmVersion, Journeys::Gear{ChosenShip(m_screen)->shipId, out});

	// Over a connection, predicted from the step it is sent at, as a Fly is.
	if (m_pPrediction && receipt.status == Receipt::Status::Queued)
		m_pPrediction->Gear(out);
	return receipt;
}


Receipt ClientModel::Refill()
{
	if (m_screen.ships.empty())
		return Refuse(Result::UnknownTarget);
	return Send(Company::kRefill, Company::kVersion, Company::Service{ChosenShip(m_screen)->shipId});
}


Receipt ClientModel::Replace()
{
	if (m_screen.ships.empty())
		return Refuse(Result::UnknownTarget);
	return Send(Company::kReplace, Company::kVersion, Company::Service{ChosenShip(m_screen)->shipId});
}


Receipt ClientModel::SetRefuel(bool enabled, std::string shipId)
{
	if (m_screen.ships.empty())
		return Refuse(Result::UnknownTarget);
	return Send(
	    Company::kSetRefuel, Company::kVersion,
	    Company::SetRefuel{shipId.empty() ? ChosenShip(m_screen)->shipId : std::move(shipId), enabled});
}


Receipt ClientModel::SetAutopilot(bool enabled, std::uint32_t leastMarginBps)
{
	if (m_screen.ships.empty())
		return Refuse(Result::UnknownTarget);
	return Send(
	    Policy::kSet, Policy::kVersion,
	    Policy::Set{
	        .shipId = ChosenShip(m_screen)->shipId,
	        .enabled = enabled,
	        .contracts = true,
	        .leastMarginBps = leastMarginBps});
}


void ClientModel::AdjustAutopilot(
    const std::string &shipId, std::string_view setting, std::int64_t steps)
{
	if (m_snapshot.companies.empty())
		return;
	const std::vector<Query::ShipView> &ships = m_snapshot.companies.front().ships;
	const auto ship = std::ranges::find(ships, shipId, &Query::ShipView::shipId);
	if (ship == ships.end())
		return;
	World::Policy &draft =
	    m_drafts.try_emplace(shipId, ship->policy.value_or(kNewPolicy)).first->second;
	const auto moved = [steps](std::int64_t value, std::int64_t step, std::int64_t most)
	{ return std::clamp<std::int64_t>(value + steps * step, 0, most); };
	if (setting == "enabled")
		draft.enabled = !draft.enabled;
	else if (setting == "contracts")
		draft.contracts = !draft.contracts;
	else if (setting == "scouting")
		draft.scouting = !draft.scouting;
	else if (setting == "script")
	{
		// In the order of their names, and none after the last.
		const Content::ContentSet *pContent = Loaded();
		if (pContent == nullptr)
			return;
		const auto next = pContent->policyScripts.upper_bound(draft.script);
		draft.script = next == pContent->policyScripts.end() ? std::string{} : next->first;
	}
	else if (setting == "margin")
		draft.leastMarginBps =
		    static_cast<std::uint32_t>(moved(draft.leastMarginBps, kBpsPerPercent, kMostMarginBps));
	else if (setting == "target")
		draft.targetProfit = moved(draft.targetProfit, kCreditStep, kMostCredits);
	else if (setting == "allowance")
		draft.lossAllowance = moved(draft.lossAllowance, kCreditStep, kMostCredits);
	else if (setting == "thrust")
		draft.thrustBps =
		    static_cast<std::uint32_t>(moved(draft.thrustBps, kThrustStepBps, World::kFullThrustBps));
}


Receipt ClientModel::ApplyAutopilot(const std::string &shipId)
{
	const auto draft = m_drafts.find(shipId);
	const auto route = m_routeDrafts.find(shipId);
	if (draft == m_drafts.end() && route == m_routeDrafts.end())
		return Refuse(Result::UnknownTarget);

	// The route first, so that a policy turned on with it never begins a trade of its own.
	std::optional<Receipt> receipt;
	if (route != m_routeDrafts.end())
		receipt = Send(
		    Policy::kSetRoute, Policy::kRouteVersion, Policy::SetRoute{shipId, route->second},
		    Answer::Awaited);
	if (draft == m_drafts.end())
		return *receipt;
	const World::Policy &policy = draft->second;
	const Receipt sent = Send(
	    Policy::kSet, Policy::kVersion,
	    Policy::Set{
	        shipId, policy.enabled, policy.targetProfit, policy.lossAllowance, policy.thrustBps,
	        policy.contracts, policy.leastMarginBps, policy.influence, policy.scouting, policy.script},
	    receipt ? Answer::Joined : Answer::Awaited);
	return !receipt || sent.status != Receipt::Status::Refused ? sent : *receipt;
}


std::vector<World::RouteStop> *ClientModel::RouteDraft(const std::string &shipId, std::size_t at)
{
	if (m_snapshot.companies.empty())
		return nullptr;
	const std::vector<Query::ShipView> &ships = m_snapshot.companies.front().ships;
	const auto ship = std::ranges::find(ships, shipId, &Query::ShipView::shipId);
	if (ship == ships.end())
		return nullptr;
	const auto draft = m_routeDrafts.find(shipId);
	const std::size_t stops = draft != m_routeDrafts.end() ? draft->second.size()
	                          : ship->route                ? ship->route->stops.size()
	                                                       : 0;
	if (at > 0 && at >= stops)
		return nullptr;
	return &m_routeDrafts
	            .try_emplace(shipId, ship->route ? ship->route->stops : std::vector<World::RouteStop>{})
	            .first->second;
}


std::int64_t ClientModel::PriceReported(const World::RouteStop &stop) const
{
	for (const Query::MarketView &market : m_snapshot.markets)
		if (market.report.venueId == stop.venueId)
			for (const World::Line &line : market.report.lines)
				if (line.itemId == stop.itemId)
					if (const std::int64_t price =
					        stop.side == World::Side::Buy ? line.Ask() : line.Bid();
					    price > 0)
						return price;
	return Core::Decimal::kScale;
}


std::int64_t ClientModel::PriceOffered(
    const std::vector<World::RouteStop> &stops, const World::RouteStop &stop) const
{
	const std::int64_t reported = PriceReported(stop);
	if (stop.side == World::Side::Buy)
		return reported;
	const std::int64_t cost = MostPaid(stops, stop.itemId);
	return std::max(reported, std::min(cost + PriceStep(cost), kMostStopPrice));
}


void ClientModel::AddStop(const std::string &shipId)
{
	const std::vector<std::string> &venues = m_screen.stopVenues;
	std::vector<World::RouteStop> *pStops = RouteDraft(shipId);
	if (pStops == nullptr || pStops->size() >= World::kMostRouteStops || venues.empty() ||
	    m_screen.stopGoods.empty())
		return;

	// The first buys where the ship is; each after it is elsewhere, and sells what the one before
	// bought.
	World::RouteStop stop;
	stop.itemId = pStops->empty() ? m_screen.stopGoods.front() : pStops->back().itemId;
	stop.side = !pStops->empty() && pStops->back().side == World::Side::Buy ? World::Side::Sell
	                                                                        : World::Side::Buy;
	if (stop.side == World::Side::Buy)
		stop.totes = kNewStopTotes;
	const std::string last = pStops->empty() ? std::string{} : pStops->back().venueId;
	const auto elsewhere =
	    std::ranges::find_if(venues, [&last](const std::string &venueId) { return venueId != last; });
	stop.venueId = pStops->empty() && !m_screen.venueId.empty() ? m_screen.venueId
	               : elsewhere != venues.end()                  ? *elsewhere
	                                                            : last;
	stop.price = PriceOffered(*pStops, stop);
	pStops->push_back(std::move(stop));
}


void ClientModel::DropStop(const std::string &shipId, std::size_t at)
{
	if (std::vector<World::RouteStop> *pStops = RouteDraft(shipId, at); pStops && at < pStops->size())
		pStops->erase(pStops->begin() + static_cast<std::ptrdiff_t>(at));
}


void ClientModel::ChooseStop(
    const std::string &shipId, std::size_t at, std::string_view what, const std::string &id)
{
	// A list read again sends back what its row holds, which changes nothing.
	const auto row = std::ranges::find(m_screen.ships, shipId, &ShipRow::shipId);
	const std::vector<std::string> &choices =
	    what == "venue" ? m_screen.stopVenues : m_screen.stopGoods;
	if (row == m_screen.ships.end() || at >= row->stops.size() ||
	    (what == "venue" ? row->stops[at].venueId : row->stops[at].itemId) == id ||
	    std::ranges::find(choices, id) == choices.end())
		return;
	std::vector<World::RouteStop> *pStops = RouteDraft(shipId, at);
	if (pStops == nullptr || at >= pStops->size())
		return;
	World::RouteStop &stop = (*pStops)[at];
	(what == "venue" ? stop.venueId : stop.itemId) = id;
	stop.price = PriceOffered(*pStops, stop);
}


void ClientModel::AdjustStop(
    const std::string &shipId, std::size_t at, std::string_view what, std::int64_t steps)
{
	std::vector<World::RouteStop> *pStops = RouteDraft(shipId, at);
	if (pStops == nullptr || at >= pStops->size())
		return;
	World::RouteStop &stop = (*pStops)[at];
	if (what == "side")
	{
		const bool buys = stop.side == World::Side::Sell;
		stop.side = buys ? World::Side::Buy : World::Side::Sell;
		stop.totes = buys ? kNewStopTotes : 0;
		stop.price = PriceOffered(*pStops, stop);
	}
	else if (what == "totes" && stop.side == World::Side::Buy)
		stop.totes = static_cast<std::uint64_t>(std::clamp<std::int64_t>(
		    static_cast<std::int64_t>(stop.totes) + steps, 1,
		    static_cast<std::int64_t>(Core::kMaxWarehouseTotes)));
	else if (what == "price")
		stop.price = std::clamp(stop.price + steps * PriceStep(stop.price), kCentRaw, kMostStopPrice);
}


Trade::SetBasicIncome *ClientModel::IncomeDraft(const std::string &regionId)
{
	const auto region = std::ranges::find(m_snapshot.regions, regionId, &Query::RegionView::regionId);
	if (region == m_snapshot.regions.end() || !region->treasury)
		return nullptr;
	return &m_incomeDrafts
	            .try_emplace(
	                regionId,
	                Trade::SetBasicIncome{regionId, region->basicIncomeOn, region->basicIncome})
	            .first->second;
}


void ClientModel::TurnBasicIncome(const std::string &regionId)
{
	if (Trade::SetBasicIncome *pDraft = IncomeDraft(regionId))
		pDraft->enabled = !pDraft->enabled;
}


void ClientModel::AdjustBasicIncome(const std::string &regionId, std::int64_t steps)
{
	if (Trade::SetBasicIncome *pDraft = IncomeDraft(regionId))
		pDraft->perThousand =
		    std::clamp<std::int64_t>(pDraft->perThousand + steps * kIncomeStep, 0, kMostIncome);
}


Manifest::Travel::SetFines *ClientModel::FineDraft(const std::string &regionId)
{
	const auto region = std::ranges::find(m_snapshot.regions, regionId, &Query::RegionView::regionId);
	if (region == m_snapshot.regions.end() || !region->treasury)
		return nullptr;
	return &m_fineDrafts
	            .try_emplace(regionId, Manifest::Travel::SetFines{regionId, region->overrideFineBps})
	            .first->second;
}


void ClientModel::AdjustFines(const std::string &regionId, std::int64_t steps)
{
	if (Manifest::Travel::SetFines *pDraft = FineDraft(regionId))
		pDraft->overrideBps = std::clamp<int>(
		    pDraft->overrideBps + static_cast<int>(steps) * kFineStepBps, 0, kMostFineBps);
}


Receipt ClientModel::ResetFines(const std::string &regionId)
{
	m_fineDrafts.erase(regionId);
	return Send(
	    Manifest::Travel::kSetFines, Manifest::Travel::kVersion,
	    Manifest::Travel::SetFines{regionId, World::kDefaultFineBps});
}


Receipt ClientModel::Ban(const std::string &regionId, const std::string &itemId, bool banned)
{
	const auto region = std::ranges::find(m_snapshot.regions, regionId, &Query::RegionView::regionId);
	if (region == m_snapshot.regions.end() || !region->treasury || itemId.empty())
		return Refuse(Result::UnknownTarget);
	return Send(
	    Manifest::Travel::kSetBan, Manifest::Travel::kVersion,
	    Manifest::Travel::SetBan{region->governorId, itemId, banned});
}


Receipt ClientModel::Forgive(const std::string &regionId, const std::string &companyId)
{
	return Send(
	    Manifest::Travel::kForgive, Manifest::Travel::kVersion,
	    Manifest::Travel::Forgive{regionId, companyId});
}


Receipt ClientModel::ApplyRegion(const std::string &regionId)
{
	const auto income = m_incomeDrafts.find(regionId);
	const auto fines = m_fineDrafts.find(regionId);
	const auto tax = m_taxDrafts.find(regionId);
	const auto wage = m_wageDrafts.find(regionId);
	if (income == m_incomeDrafts.end() && fines == m_fineDrafts.end() && tax == m_taxDrafts.end() &&
	    wage == m_wageDrafts.end())
		return Refuse(Result::UnknownTarget);

	std::optional<Receipt> receipt;
	const auto send = [&](std::string_view command, std::uint32_t version, const auto &change)
	{
		const Receipt sent = Send(command, version, change, receipt ? Answer::Joined : Answer::Awaited);
		if (!receipt || sent.status != Receipt::Status::Refused)
			receipt = sent;
	};
	if (wage != m_wageDrafts.end())
		send(Trade::kSetMinimumWage, Trade::kVersion, wage->second);
	if (tax != m_taxDrafts.end())
		send(Trade::kSetWageTax, Trade::kVersion, tax->second);
	if (fines != m_fineDrafts.end())
		send(Manifest::Travel::kSetFines, Manifest::Travel::kVersion, fines->second);
	if (income != m_incomeDrafts.end())
		send(Trade::kSetBasicIncome, Trade::kVersion, income->second);
	return *receipt;
}


void ClientModel::Accounts(std::string verb, std::string accountId, std::string email)
{
	if (m_pRemote == nullptr || !m_screen.admin || m_accountAsked)
		return;
	const bool ban = verb == "ban";
	m_accountAsked = m_pRemote->Account(
	    Remote::AccountRequest{
	        0, ban ? std::string{"delete"} : std::move(verb), std::move(accountId),
	        email.empty() ? std::nullopt : std::optional{std::move(email)}, std::nullopt, ban});
	m_screen.accountBusy = m_accountAsked.has_value();
	m_screen.accountUnanswered = !m_accountAsked;
	m_screen.accountStatus.clear();
}


void ClientModel::DismissToken()
{
	m_screen.issuedToken.clear();
}


Receipt ClientModel::OfferCredit(const std::string &regionId, std::int64_t limit, int percent)
{
	if (percent > m_screen.loanMostPercent)
		return Refuse(Result::RateTooHigh);
	return Send(
	    Trade::kOfferCredit, Trade::kVersion,
	    Trade::OfferCredit{regionId, limit, percent * kPercentBps});
}


Receipt ClientModel::WithdrawCredit(const std::string &regionId)
{
	return Send(Trade::kOfferCredit, Trade::kVersion, Trade::OfferCredit{regionId, 0, 0});
}


Receipt ClientModel::BuyRegion(const std::string &regionId)
{
	const auto region = std::ranges::find(m_screen.regions, regionId, &RegionRow::regionId);
	if (region == m_screen.regions.end() || !region->forSale || m_screen.companyId.empty())
		return Refuse(Result::UnknownTarget);
	return Send(
	    Company::kBuy, Company::kVersion,
	    Company::Buy{
	        regionId, m_screen.companyId,
	        region->price + region->price * kPriceRoomPercent / kFullPercent});
}


void ClientModel::AdjustTax(const std::string &regionId, std::int64_t steps)
{
	const auto region = std::ranges::find(m_snapshot.regions, regionId, &Query::RegionView::regionId);
	if (region == m_snapshot.regions.end() || !region->treasury)
		return;
	Trade::SetWageTax &draft =
	    m_taxDrafts.try_emplace(regionId, Trade::SetWageTax{regionId, region->wageTaxBps})
	        .first->second;
	draft.rateBps =
	    std::clamp<int>(draft.rateBps + static_cast<int>(steps) * kTaxStepBps, 0, kMostRateBps);
}


void ClientModel::AdjustWage(const std::string &regionId, std::int64_t steps)
{
	const auto region = std::ranges::find(m_snapshot.regions, regionId, &Query::RegionView::regionId);
	if (region == m_snapshot.regions.end() || !region->treasury)
		return;
	Trade::SetMinimumWage &draft =
	    m_wageDrafts.try_emplace(regionId, Trade::SetMinimumWage{regionId, region->minimumWageBps})
	        .first->second;
	draft.wageBps = std::clamp<int>(
	    draft.wageBps + static_cast<int>(steps) * kWageStepBps, kFullPercent * kPercentBps,
	    kMostRateBps);
}


std::pair<World::Fees, World::Terms> *ClientModel::VenueDraft(const std::string &venueId)
{
	const auto row = std::ranges::find(m_screen.venues, venueId, &VenueRow::venueId);
	const auto market = std::ranges::find(
	    m_snapshot.markets, venueId, [](const Query::MarketView &each) { return each.report.venueId; });
	if (row == m_screen.venues.end() || market == m_snapshot.markets.end())
		return nullptr;
	return &m_venueDrafts.try_emplace(venueId, market->fees, Posted(*market)).first->second;
}


void ClientModel::AdjustVenue(const std::string &venueId, std::string_view setting, std::int64_t steps)
{
	std::pair<World::Fees, World::Terms> *pDraft = VenueDraft(venueId);
	if (pDraft == nullptr)
		return;
	auto &[fees, terms] = *pDraft;
	const auto fee = [steps](std::int64_t &value)
	{
		value = std::max<std::int64_t>(0, value + steps * std::max<std::int64_t>(1, value / kFeeTenth));
	};
	const auto rate = [steps](int &value, int step)
	{ value = std::clamp<int>(value + static_cast<int>(steps) * step, 0, kMostRateBps); };
	for (World::ClassFees &each : fees.classes)
	{
		if (setting == "docking-" + each.padClass)
			fee(each.docking);
		else if (setting == "berth-" + each.padClass)
			fee(each.berthPerHour);
	}
	if (setting == "occupant")
		fees.berthPerOccupantHour = std::max<std::int64_t>(0, fees.berthPerOccupantHour + steps);
	else if (setting == "arrears")
		rate(fees.arrearsRateBps, kArrearsStepBps);
	else if (setting == "priority")
		rate(terms.priorityBps, kPremiumStepBps);
	else if (const Content::ContentSet *pContent = Loaded();
	         pContent != nullptr && (setting == "handling" || setting == "haul"))
	{
		const Content::HaulageTuning &tuning = pContent->tuning.haulage;
		const bool haul = setting == "haul";
		int &value = haul ? fees.haulBps : fees.handlingBps;
		value = std::clamp<int>(
		    value + static_cast<int>(steps) * kHaulageStepBps, haul ? tuning.crewBps : 0,
		    haul ? tuning.mostHaulBps : tuning.mostHandlingBps);
	}
	else if (setting == "share" || setting == "shipShare")
		if (const auto row = std::ranges::find(m_screen.venues, venueId, &VenueRow::venueId);
		    row != m_screen.venues.end())
			SetShare(venueId, setting, (setting == "share" ? row->share : row->shipShare).step + steps);
}


void ClientModel::SetShare(const std::string &venueId, std::string_view setting, std::int64_t step)
{
	const Content::ContentSet *pContent = Loaded();
	const bool ofShips = setting == "shipShare";
	const auto row = std::ranges::find(m_screen.venues, venueId, &VenueRow::venueId);

	// A slider says so too when it is the screen that moves it.
	if (pContent == nullptr || row == m_screen.venues.end() ||
	    (ofShips ? row->shipShare : row->share).step == step)
		return;
	std::pair<World::Fees, World::Terms> *pDraft = VenueDraft(venueId);
	if (pDraft == nullptr)
		return;
	const Content::StationTuning &tuning = pContent->tuning.stations;
	const std::int64_t most = (tuning.mostShareBps - tuning.leastShareBps) / tuning.shareStepBps;
	(ofShips ? pDraft->first.shipShareBps : pDraft->first.upgradeShareBps) =
	    tuning.leastShareBps +
	    static_cast<int>(std::clamp<std::int64_t>(step, 0, most)) * tuning.shareStepBps;
}


void ClientModel::Deny(const std::string &venueId, const std::string &companyId, bool denied)
{
	std::pair<World::Fees, World::Terms> *pDraft = VenueDraft(venueId);
	if (pDraft == nullptr || companyId.empty())
		return;
	std::vector<std::string> &list = pDraft->second.denied;
	std::erase(list, companyId);
	if (denied)
		list.insert(std::ranges::lower_bound(list, companyId), companyId);
}


Receipt ClientModel::ApplyVenue(const std::string &venueId)
{
	const auto draft = m_venueDrafts.find(venueId);
	const auto market = std::ranges::find(
	    m_snapshot.markets, venueId, [](const Query::MarketView &each) { return each.report.venueId; });
	if (draft == m_venueDrafts.end() || market == m_snapshot.markets.end())
		return Refuse(Result::UnknownTarget);
	const auto &[fees, terms] = draft->second;
	const World::Terms posted = Posted(*market);
	std::optional<Receipt> charged;
	if (fees != market->fees)
		charged = Send(Company::kSetFees, Company::kVersion, Company::SetFees{venueId, fees});
	if (terms.priorityBps == posted.priorityBps && terms.denied == posted.denied)
		return charged ? *charged : Refuse(Result::UnknownTarget);
	const Receipt set = Send(
	    Manifest::Travel::kSetTerms, Manifest::Travel::kBookingVersion,
	    Manifest::Travel::SetTerms{venueId, terms.priorityBps, terms.denied},
	    charged ? Answer::Joined : Answer::Awaited);
	return charged && set.status == Receipt::Status::Refused ? *charged : set;
}


void ClientModel::AdjustFare(const std::string &gateId, std::int64_t steps)
{
	const auto fare = std::ranges::find(m_snapshot.gates, gateId, &World::GateFare::gateId);
	if (fare == m_snapshot.gates.end() || !std::ranges::binary_search(m_snapshot.operated, gateId))
		return;
	int &draft = m_fareDrafts.try_emplace(gateId, fare->scaleBps).first->second;
	draft = std::clamp<int>(draft + static_cast<int>(steps) * kFareStepBps, 0, kMostRateBps);
}


Receipt ClientModel::ApplyFare(const std::string &gateId)
{
	const auto draft = m_fareDrafts.find(gateId);
	if (draft == m_fareDrafts.end())
		return Refuse(Result::UnknownTarget);
	return Send(
	    Manifest::Travel::kSetFareScale, Manifest::Travel::kVersion,
	    Manifest::Travel::SetFareScale{gateId, draft->second});
}


Receipt ClientModel::StartPort(const std::string &venueId)
{
	if (m_screen.companyId.empty())
		return Refuse(Result::UnknownTarget);
	return Send(
	    Company::kStartPort, Company::kVersion, Company::StartPort{venueId, m_screen.companyId});
}


Receipt ClientModel::DeliverPort(const std::string &venueId)
{
	if (m_screen.ships.empty())
		return Refuse(Result::UnknownTarget);
	return Send(
	    Company::kDeliverPort, Company::kVersion,
	    Company::DeliverPort{venueId, ChosenShip(m_screen)->shipId});
}


Receipt ClientModel::AbandonPort(const std::string &venueId)
{
	return Send(Company::kAbandonPort, Company::kVersion, Company::AbandonPort{venueId});
}


Receipt ClientModel::Book(const std::string &venueId, bool priority)
{
	const auto quote = std::ranges::find(m_screen.quotes, venueId, &QuoteRow::venueId);
	if (quote == m_screen.quotes.end() || m_screen.ships.empty())
		return Refuse(Result::UnknownTarget);
	return Send(
	    Manifest::Travel::kBook, Manifest::Travel::kBookingVersion,
	    Manifest::Travel::Book{
	        ChosenShip(m_screen)->shipId, venueId,
	        priority ? World::PriorityClass::Priority : World::PriorityClass::Standard, quote->revision,
	        priority ? quote->priority : quote->standard});
}


Receipt ClientModel::CancelBooking()
{
	if (m_screen.ships.empty())
		return Refuse(Result::UnknownTarget);
	return Send(
	    Manifest::Travel::kCancelBooking, Manifest::Travel::kBookingVersion,
	    Manifest::Travel::CancelBooking{ChosenShip(m_screen)->shipId});
}


Receipt ClientModel::StartExtraction(const std::string &regionId, const std::string &venueId)
{
	if (m_screen.companyId.empty())
		return Refuse(Result::UnknownTarget);
	return Send(
	    Company::kStartExtraction, Company::kVersion,
	    Company::StartExtraction{regionId, m_screen.companyId, venueId});
}


Receipt ClientModel::DeliverExtraction(const std::string &extractionId)
{
	if (m_screen.ships.empty())
		return Refuse(Result::UnknownTarget);
	return Send(
	    Company::kDeliverExtraction, Company::kVersion,
	    Company::DeliverExtraction{extractionId, ChosenShip(m_screen)->shipId});
}


Receipt ClientModel::StartColony(const std::string &regionId, std::string displayName)
{
	if (m_screen.companyId.empty())
		return Refuse(Result::UnknownTarget);
	return Send(
	    Company::kStartColony, Company::kVersion,
	    Company::StartColony{regionId, m_screen.companyId, std::move(displayName)});
}


Receipt ClientModel::DeliverColony(const std::string &colonyId)
{
	if (m_screen.ships.empty())
		return Refuse(Result::UnknownTarget);
	return Send(
	    Company::kDeliverColony, Company::kVersion,
	    Company::DeliverColony{colonyId, ChosenShip(m_screen)->shipId});
}


Receipt ClientModel::AbandonColony(const std::string &colonyId)
{
	return Send(Company::kAbandonColony, Company::kVersion, Company::AbandonColony{colonyId});
}


Receipt ClientModel::FundExpedition(
    std::string jumpPoint, std::string targetSystemId, std::string targetJumpPoint)
{
	if (m_screen.companyId.empty() || m_screen.ships.empty() || ChosenShip(m_screen)->dockedAt.empty())
		return Refuse(Result::UnknownTarget);
	return Send(
	    Company::kFundExpedition, Company::kVersion,
	    Company::FundExpedition{
	        m_screen.companyId,
	        ChosenShip(m_screen)->dockedAt,
	        std::move(jumpPoint),
	        std::move(targetSystemId),
	        std::move(targetJumpPoint),
	        {}});
}


Receipt ClientModel::DeliverExpedition(const std::string &expeditionId)
{
	if (m_screen.ships.empty())
		return Refuse(Result::UnknownTarget);
	return Send(
	    Company::kDeliverExpedition, Company::kVersion,
	    Company::DeliverExpedition{expeditionId, ChosenShip(m_screen)->shipId});
}


Receipt ClientModel::LaunchExpedition(const std::string &expeditionId)
{
	return Send(Company::kLaunchExpedition, Company::kVersion, Company::LaunchExpedition{expeditionId});
}


void ClientModel::AdjustBid(const std::string &tenderId, std::string_view setting, std::int64_t steps)
{
	const auto row = std::ranges::find(m_screen.tenders, tenderId, &TenderRow::tenderId);
	if (row == m_screen.tenders.end())
		return;
	auto &[total, influence] =
	    m_bidDrafts.try_emplace(tenderId, row->bidTotal, row->bidInfluence).first->second;
	const std::int64_t step = std::max<std::int64_t>(1, row->budget / kBidStepDivisor);
	if (setting == "total")
		total = std::clamp<std::int64_t>(total + steps * step, 1, row->budget);
	else if (setting == "influence")
		influence = std::clamp<std::int64_t>(influence + steps * step, 0, kMostCredits);
}


Receipt ClientModel::PlaceBid(const std::string &tenderId)
{
	const auto row = std::ranges::find(m_screen.tenders, tenderId, &TenderRow::tenderId);
	if (row == m_screen.tenders.end() || m_screen.companyId.empty())
		return Refuse(Result::UnknownTarget);

	// What the player changed, which the screen may not have caught up with, else the bid as it stands.
	// Influence is paid as the bid is accepted, so what was sent is no longer to pay.
	const auto draft = m_bidDrafts.find(tenderId);
	const auto [total, influence] =
	    draft != m_bidDrafts.end() ? draft->second : std::pair{row->bidTotal, std::int64_t{0}};
	const Procurement::Bid bid{tenderId, m_screen.companyId, total, row->bidRevision, influence};
	m_bidDrafts.erase(tenderId);
	return Send(Procurement::kBid, Procurement::kVersion, bid);
}


Receipt ClientModel::BuyReport(const std::string &venueId)
{
	if (m_screen.companyId.empty())
		return Refuse(Result::UnknownTarget);
	ReadReport(venueId);
	return Send(Trade::kBuyReport, Trade::kVersion, Trade::BuyReport{m_screen.companyId, venueId});
}


Receipt ClientModel::PostFreight(
    std::string itemId, std::string destinationId, std::uint64_t totes, std::int64_t fee,
    std::uint32_t bidDays, std::uint32_t deliveryDays)
{
	if (m_screen.companyId.empty() || m_screen.ships.empty() || ChosenShip(m_screen)->dockedAt.empty())
		return Refuse(Result::UnknownTarget);
	return Send(
	    Freight::kPost, Freight::kVersion,
	    Freight::Post{
	        m_screen.companyId, std::move(itemId), ChosenShip(m_screen)->dockedAt,
	        std::move(destinationId), totes, fee, bidDays, deliveryDays});
}


Receipt ClientModel::CancelFreight(const std::string &freightId)
{
	return Send(Freight::kCancel, Freight::kVersion, Freight::Cancel{freightId});
}


void ClientModel::AdjustFreightBid(const std::string &freightId, std::int64_t steps)
{
	const auto row = std::ranges::find(m_screen.freight, freightId, &FreightRow::freightId);
	if (row == m_screen.freight.end() || row->state != "Open")
		return;
	std::int64_t &fee = m_freightDrafts.try_emplace(freightId, row->bidFee).first->second;
	const std::int64_t step = std::max<std::int64_t>(1, row->mostFee / kBidStepDivisor);
	fee = std::clamp<std::int64_t>(fee + steps * step, 1, row->mostFee);
}


Receipt ClientModel::BidFreight(const std::string &freightId)
{
	const auto row = std::ranges::find(m_screen.freight, freightId, &FreightRow::freightId);
	if (row == m_screen.freight.end() || m_screen.companyId.empty())
		return Refuse(Result::UnknownTarget);

	// What the player changed, which the screen may not have caught up with, else the bid as it stands.
	const auto draft = m_freightDrafts.find(freightId);
	const std::int64_t fee = draft != m_freightDrafts.end() ? draft->second : row->bidFee;
	m_freightDrafts.erase(freightId);
	return Send(
	    Freight::kBid, Freight::kVersion,
	    Freight::Bid{freightId, m_screen.companyId, fee, row->bidRevision});
}


Receipt ClientModel::WithdrawFreight(const std::string &freightId)
{
	if (m_screen.companyId.empty())
		return Refuse(Result::UnknownTarget);
	m_freightDrafts.erase(freightId);
	return Send(
	    Freight::kWithdraw, Freight::kVersion, Freight::Withdraw{freightId, m_screen.companyId});
}


std::string ClientModel::FreightShip(const std::string &freightId) const
{
	const auto row = std::ranges::find(m_screen.freight, freightId, &FreightRow::freightId);
	if (row == m_screen.freight.end())
		return {};
	if (!row->shipId.empty())
		return row->shipId;
	return m_screen.ships.empty() ? std::string{} : ChosenShip(m_screen)->shipId;
}


Receipt ClientModel::CollectFreight(const std::string &freightId)
{
	const std::string shipId = FreightShip(freightId);
	if (shipId.empty())
		return Refuse(Result::UnknownTarget);
	return Send(Freight::kCollect, Freight::kVersion, Freight::Collect{freightId, shipId});
}


Receipt ClientModel::DeliverFreight(const std::string &freightId)
{
	const std::string shipId = FreightShip(freightId);
	if (shipId.empty())
		return Refuse(Result::UnknownTarget);
	return Send(Freight::kDeliver, Freight::kVersion, Freight::Deliver{freightId, shipId});
}


Receipt ClientModel::AbandonFreight(const std::string &freightId)
{
	return Send(Freight::kAbandon, Freight::kVersion, Freight::Abandon{freightId});
}


Receipt ClientModel::BoardParty(const std::string &partyId)
{
	if (m_screen.ships.empty())
		return Refuse(Result::UnknownTarget);
	return Send(
	    Manifest::Travel::kBoard, Manifest::Travel::kPassengersVersion,
	    Manifest::Travel::Board{partyId, ChosenShip(m_screen)->shipId});
}


Receipt ClientModel::PutOffParty(const std::string &partyId)
{
	if (m_screen.ships.empty())
		return Refuse(Result::UnknownTarget);
	return Send(
	    Manifest::Travel::kPutOff, Manifest::Travel::kPassengersVersion,
	    Manifest::Travel::PutOff{partyId, ChosenShip(m_screen)->shipId});
}


Receipt ClientModel::ExchangeTank()
{
	if (m_screen.ships.empty())
		return Refuse(Result::UnknownTarget);
	return Send(Company::kExchange, Company::kVersion, Company::Service{ChosenShip(m_screen)->shipId});
}


void ClientModel::AdjustOperationBid(const std::string &venueId, std::int64_t steps)
{
	const auto row = std::ranges::find(m_screen.sites, venueId, &SiteRow::venueId);
	if (row == m_screen.sites.end() || !row->publicPort || row->bidHours == 0)
		return;
	int &draft = m_operationDrafts.try_emplace(venueId, static_cast<int>(row->bidPercent) * kPercentBps)
	                 .first->second;
	draft =
	    std::clamp<int>(draft + static_cast<int>(steps) * kShareStepBps, kShareStepBps, kMostShareBps);
}


Receipt ClientModel::BidOperation(const std::string &venueId)
{
	const auto row = std::ranges::find(m_screen.sites, venueId, &SiteRow::venueId);
	if (row == m_screen.sites.end() || !row->publicPort || m_screen.companyId.empty())
		return Refuse(Result::UnknownTarget);
	const auto draft = m_operationDrafts.find(venueId);
	const int shareBps = draft != m_operationDrafts.end()
	                         ? draft->second
	                         : static_cast<int>(row->bidPercent) * kPercentBps;
	return Send(
	    Company::kBidOperation, Company::kVersion,
	    Company::BidOperation{venueId, m_screen.companyId, shareBps});
}


void ClientModel::SetFastForward(bool enabled)
{
	m_screen.fastForward = enabled;
}


bool ClientModel::UnderWay() const
{
	if (m_pRemote != nullptr)
	{
		const ShipRow *pShip = ChosenShip(m_screen);
		return pShip != nullptr && pShip->underWay;
	}
	const entt::entity ship = ShipEntity();
	const auto *pJourney =
	    ship != entt::null ? m_pWorld->Registry().try_get<const World::Journey>(ship) : nullptr;
	return pJourney != nullptr && !pJourney->Ended();
}


std::uint64_t ClientModel::FastForward(std::chrono::nanoseconds budget)
{
	if (!m_screen.fastForward || m_pWorld == nullptr || AtHelm())
		return 0;
	const auto until = std::chrono::steady_clock::now() + budget;
	const auto most = static_cast<std::uint64_t>(kMostSeconds / m_pWorld->FixedStep());
	std::uint64_t taken = 0;
	while (UnderWay() && std::chrono::steady_clock::now() < until)
		taken += m_pWorld->FastForward(m_pWorld->Clock().Step() + most);
	return taken;
}
} // namespace Manifest::Client
