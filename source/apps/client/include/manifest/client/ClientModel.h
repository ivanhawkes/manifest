#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <jettison/physics/Flight.h>
#include <jettison/sim/SimWorld.h>

#include <manifest/client/HelmReadout.h>
#include <manifest/client/Prediction.h>
#include <manifest/client/SkillTree.h>
#include <manifest/command/Requests.h>
#include <manifest/host/Start.h>
#include <manifest/query/Query.h>
#include <manifest/remote/Client.h>
#include <manifest/trade/Trade.h>
#include <manifest/travel/Travel.h>

namespace Manifest::Client
{
struct FleetScreen;
struct GalaxyMap;

// One good of the market where the ship is docked, as the market screen shows it: its best bid and
// ask in credits, which the screen writes in the language's form, and as the raw prices an order is
// placed at, 0 for a side with none; each side's mean over every market the company has a report of,
// this one included, and how far this market's is above it in percent, below 0 for under; the totes
// resting at each; the totes ships bought and sold there over the report's window and its day; and the
// totes of it the company holds there and the ship has aboard.
struct GoodRow
{
	std::string itemId;
	// Its counts are of cases, not of totes.
	bool cased{false};
	double bid{0.0};
	std::int64_t bidRaw{0};
	double ask{0.0};
	std::int64_t askRaw{0};
	double averageBid{0.0};
	double averageAsk{0.0};
	int bidOver{0};
	int askOver{0};
	std::uint64_t bought{0};
	std::uint64_t boughtDay{0};
	std::uint64_t sold{0};
	std::uint64_t soldDay{0};
	std::uint64_t held{0};
	std::uint64_t aboard{0};

	bool operator==(const GoodRow &) const = default;
};

struct LotRow
{
	std::string itemId;
	std::uint64_t totes{0};

	bool operator==(const LotRow &) const = default;
};

// A stop of a ship's standing route (L46) as the autopilot screen shows it: its price in credits, its
// totes 0 for a sale, and whether the ship makes for it or is at it.
struct StopRow
{
	std::string venueId;
	std::string itemId;
	bool buys{false};
	std::uint64_t totes{0};
	double price{0.0};
	bool next{false};

	bool operator==(const StopRow &) const = default;
};

// A party who want a ride (L121), waiting or aboard: from where, to where, how many they are and the
// totes of room they take; what they would pay now, in whole credits; the hours they wait yet, rounded
// up, 0 for those aboard; and the day and minute they are due, whether that is close (soon) or past.
struct PassengerRow
{
	std::string partyId;
	std::string originId;
	std::string destinationId;
	std::uint32_t people{0};
	std::uint64_t totes{0};
	std::int64_t fare{0};
	std::int64_t hoursLeft{0};
	std::uint64_t dueDay{0};
	std::int64_t dueMinutes{0};
	bool soon{false};
	bool late{false};

	bool operator==(const PassengerRow &) const = default;
};

// A ship as the company and flight screens show it: by its name, not its ID (D-123); where it is
// docked, empty under way; its journey's destination and leg (Manifest.World.Leg's name), empty before
// its first; its hold; its fuel and its tanks' in kilograms, whole; and its life support's oxygen in
// kilograms and scrubbers in occupant-days, the venue it is connected to, and whether it refuels as it
// docks.
struct ShipRow
{
	std::string shipId;
	std::string displayName;

	// The one the player is with (ClientModel::ChooseShip).
	bool chosen{false};
	std::string hullId;
	std::string dockedAt;
	std::string destination;
	std::string leg;
	bool underWay{false};

	// Whether an administrator has named it, so that the player cannot (D-213).
	bool nameLocked{false};
	std::vector<LotRow> cargo;
	std::uint64_t aboard{0};
	std::uint64_t hold{0};
	std::int64_t reactionMass{0};
	std::int64_t reactionMassMost{0};
	std::int64_t pellets{0};
	std::int64_t pelletsMost{0};
	std::int64_t oxygen{0};
	std::int64_t scrubbers{0};
	std::string connectedTo;

	// Its open booking at a private venue (L04), empty for none: the venue, whether it is priority, and
	// its cap, the most it takes, in whole credits.
	std::string bookedAt;
	bool bookedPriority{false};
	std::int64_t bookingCap{0};

	// Its cargo insurance (L23): when it is bought, Manifest.World.Insure's name, and what the insurer
	// owes for its raids, in whole credits; and what raiders took on its latest journey.
	std::string insure;
	std::int64_t claim{0};
	std::vector<LotRow> raided;

	// What customs did as it last docked with contraband (L120): Searched, with what was taken and the
	// fine in whole credits, or Passed; empty for neither.
	std::string customs;
	std::vector<LotRow> seized;
	std::int64_t customsFine{0};

	// Its passengers (L121), and how many left it on its latest journey, with what they paid.
	std::vector<PassengerRow> passengers;
	std::uint32_t alighted{0};
	std::int64_t fares{0};

	// Its standing trade policy as the autopilot screen shows it, the player's changes to it not yet
	// applied among it when edited: its least margin and its thrust in percent, 0 for a thrust chosen
	// with each trade, and the script that ranks its trades, empty for none.
	bool autopilot{false};
	bool contracts{false};
	std::int64_t marginPercent{0};
	std::int64_t targetProfit{0};
	std::int64_t lossAllowance{0};
	std::int64_t autopilotThrust{0};
	bool scouting{false};
	std::string script;
	bool edited{false};

	// Its standing route, the player's changes to it not yet applied among it when edited; and what
	// holds its job, Manifest.World.Blockage's name, empty for nothing or while its policy is off.
	std::vector<StopRow> stops;
	std::string heldBy;

	// The goods that route may sell at no more than it pays for them, by its stops' limits.
	std::vector<std::string> soldUnderCost;

	bool operator==(const ShipRow &) const = default;
};

struct HoldingRow
{
	std::string venueId;
	std::string itemId;
	std::uint64_t available{0};
	std::uint64_t reserved{0};

	bool operator==(const HoldingRow &) const = default;
};

// A resting order: its side, Manifest.World.Side's name, its limit in credits, and whether it is a
// consignment (D-171).
struct OrderRow
{
	std::string orderId;
	std::string venueId;
	std::string itemId;
	std::string side;
	double price{0.0};
	std::uint64_t remaining{0};
	std::uint64_t totes{0};
	bool consigned{false};

	bool operator==(const OrderRow &) const = default;
};

// An open tender at the venue where the ship is docked, its budget in whole credits: the hours left to
// bid, rounded up, and the days its delivery has from its award. The company's bid on it (D-101), none
// placed (bidPlaced) until it is: its total, the revision a replacement names, the influence paid with
// it so far (L02) and what the next press would add; the player's changes not yet sent among the total
// and the influence when edited.
struct TenderRow
{
	std::string tenderId;
	std::string itemId;
	std::uint64_t totes{0};
	std::int64_t budget{0};
	std::int64_t hoursLeft{0};
	std::uint32_t deliveryDays{0};
	bool bidPlaced{false};
	std::int64_t bidTotal{0};
	std::uint64_t bidRevision{0};
	std::int64_t influencePaid{0};
	std::int64_t bidInfluence{0};
	bool bidEdited{false};

	bool operator==(const TenderRow &) const = default;
};

// A freight contract (L18, D-174, L92) the freight screen shows, its fee in whole credits: one open for
// bids at the venue where the ship is docked, one the company shipped or carries, or one it has bid on.
// Its state is Manifest.World.TenderState's name; the hours left to bid, rounded up, while it is open,
// and the day its delivery closes once awarded. The company is its shipper or its carrier (shipper,
// carrier), whose ship and totes collected and delivered it shows with the award's price and bond. The
// company's sealed bid, none placed (bidPlaced) until it is: its fee, the revision a replacement names,
// and the player's change to it not yet sent when edited.
struct FreightRow
{
	std::string freightId;
	std::string itemId;
	std::uint64_t totes{0};
	std::string originId;
	std::string destinationId;
	std::int64_t mostFee{0};
	std::int64_t hoursLeft{0};
	std::uint32_t deliveryDays{0};
	std::string state;
	bool shipper{false};
	bool carrier{false};
	std::string carrierId;
	std::int64_t price{0};
	std::int64_t bond{0};
	std::uint64_t deliveryCloseDay{0};
	std::string shipId;
	std::uint64_t collected{0};
	std::uint64_t delivered{0};
	bool bidPlaced{false};
	std::int64_t bidFee{0};
	std::uint64_t bidRevision{0};
	bool bidEdited{false};

	// Whose freight it is, empty for the player's own.
	std::string shipperId;

	bool operator==(const FreightRow &) const = default;
};

// A warehouse receipt (L19, D-191) at the venue where the ship is docked, its prices in whole credits:
// the company's own (own), offered or not (price 0), and each other company's offered there. Its value
// is its goods' cost at the best ask there, none with no ask: the price the company's own is offered
// at. One pledged for a loan is neither offered nor collected.
struct ReceiptRow
{
	std::string receiptId;
	std::string itemId;
	std::uint64_t totes{0};
	std::int64_t price{0};
	bool own{false};
	std::int64_t value{0};
	bool pledged{false};

	// The company that offers it, empty for the player's own.
	std::string otherId;

	bool operator==(const ReceiptRow &) const = default;
};

// A forward contract (L21, D-192) at the venue where the ship is docked: the company's own (own,
// selling when it is the side to deliver), offered or accepted, and each other company's offered there,
// whose writer sells or buys (offersSale). Whole credits; dueDay is the day it is due by the end of,
// and receiptId the company's receipt there it can be delivered with, empty for none.
struct ForwardRow
{
	std::string forwardId;
	std::string itemId;
	std::uint64_t totes{0};
	std::int64_t price{0};
	std::int64_t margin{0};
	std::uint64_t dueDay{0};
	bool own{false};
	bool selling{false};
	bool accepted{false};
	bool offersSale{false};
	std::string receiptId;

	// The company on its other side, empty while there is none.
	std::string otherId;

	bool operator==(const ForwardRow &) const = default;
};

// An auction of seized goods (L24, D-193) at the venue where the ship is docked: its leading bid, 0 for
// none, and whether it is the company's (leading), the least the next may be, in whole credits, the
// day it closes at the end of, and whether the goods were the company's (own).
struct AuctionRow
{
	std::string auctionId;
	std::string itemId;
	std::uint64_t totes{0};
	std::int64_t bid{0};
	std::int64_t least{0};
	std::uint64_t endDay{0};
	bool leading{false};
	bool own{false};

	// The company leading, empty while none or the player's own does.
	std::string otherId;

	bool operator==(const AuctionRow &) const = default;
};

// A loan against a warehouse receipt (L22, D-194) for goods at the venue where the ship is docked: the
// receipt's goods and their value at the best ask, 0 for none, what is borrowed and its interest, in
// whole credits, and the days it runs for, or, once lent, the day it is due by the end of; own when the
// company asked for it.
struct LoanRow
{
	std::string loanId;
	std::string itemId;
	std::uint64_t totes{0};
	std::int64_t value{0};
	std::int64_t principal{0};
	std::int64_t interest{0};
	std::uint64_t days{0};
	std::uint64_t dueDay{0};
	bool own{false};
	bool lent{false};

	// The borrower, or to the borrower the lender, empty while there is none.
	std::string otherId;

	bool operator==(const LoanRow &) const = default;
};

// The market report of a venue the ship is not docked at that the player may buy a fresher one of (L20,
// D-182), the market screen's: the report the player reads now, its age in whole simulation minutes,
// and whether it is one the company bought.
struct ReportRow
{
	std::string venueId;
	std::uint64_t ageMinutes{0};
	bool bought{false};

	bool operator==(const ReportRow &) const = default;
};

// A station whose reserve of a drive's pellets is down (L132), as its latest published report shows it,
// and that bids over what another asks: what it pays for the next tote, the station asking the least
// about its own planet, or else anywhere, and what it asks a tote, both in whole credits; how long the
// chosen ship's trip to it lasts, in hours, 0 where the trips are not known or none is needed; and the
// report's age, in whole simulation minutes.
struct FuelWantedRow
{
	std::string venueId;
	std::string itemId;
	std::int64_t pays{0};
	std::string sellerId;
	std::int64_t costs{0};
	double hours{0.0};
	std::uint64_t ageMinutes{0};

	bool operator==(const FuelWantedRow &) const = default;
};

// A fine owed to a region or forgiven by it, of the company, in whole credits.
struct FineRow
{
	std::string companyId;
	std::int64_t credits{0};

	bool operator==(const FineRow &) const = default;
};

// What a company lends a region (L30), in whole credits, its rate in percent a year; the day its debt
// is next judged by, in default if no smaller, 0 while nothing is owed; and whether it is the player's
// company's, and in default.
struct CreditRow
{
	std::string companyId;
	std::int64_t owed{0};
	std::int64_t limit{0};
	std::int64_t percent{0};
	std::uint64_t judgedDay{0};
	bool own{false};
	bool defaulted{false};

	bool operator==(const CreditRow &) const = default;
};

// A region as the regions screen shows it: its health and happiness in whole points, its corruption
// band, and its basic
// income in credits a person a day. Run by the AI, it has its price to the player (D-147). Governed by
// the player, it has its treasury, and the player's changes not yet applied among it when edited.
struct RegionRow
{
	std::string regionId;
	std::string governorId;
	std::int64_t health{0};
	std::int64_t happiness{0};

	// Its power, once it has a plant (L31b): whole megawatts made, drawn and the most its plants can
	// make, and what its people and its industry have of what each draws, in percent.
	bool powered{false};
	std::int64_t powerMade{0};
	std::int64_t powerDrawn{0};
	std::int64_t powerMost{0};
	std::int64_t peoplePowerPercent{0};
	std::int64_t industryPowerPercent{0};

	// Its AI capability, once it has a server farm or an AI lab (L31d), what its farms make of the
	// compute its lab wants, and what its data centres have of the power they draw, in percent.
	bool computing{false};
	std::int64_t capabilityPercent{0};
	std::int64_t computePercent{0};
	std::int64_t computePowerPercent{0};

	// How corrupt its government is, Manifest.World.CorruptionBand's name (D-157).
	std::string corruption;
	bool basicIncomeOn{false};
	double basicIncome{0.0};
	bool forSale{false};
	std::int64_t price{0};
	bool governed{false};
	std::int64_t treasury{0};

	// What it fines an override, in percent of the tuning's (D-154), and, as a governor's, what each
	// company owes it of its fines, and the last it forgave; the governor's draft among the percent.
	std::int64_t finePercent{0};

	// The goods its governor bans (L120).
	std::vector<std::string> bans;

	// Its wage tax in percent (D-098), the governor's draft among it.
	std::int64_t taxPercent{0};

	// What its employer pays, in percent of the normal wage, and the least its law allows, the
	// governor's draft among the latter; and the day its workers return from the strike they are on, 0
	// for none (D-178).
	std::int64_t wagePercent{0};
	std::int64_t minimumWagePercent{0};
	std::uint64_t strikeEndsDay{0};
	std::vector<FineRow> owed;
	std::vector<FineRow> forgiven;

	// What companies lend it, the player's own among them.
	std::vector<CreditRow> credit;
	bool edited{false};

	bool operator==(const RegionRow &) const = default;
};

// What a venue charges ships of one fee class, in whole credits (World::ClassFees).
struct FeeRow
{
	std::string padClass;
	std::int64_t docking{0};
	std::int64_t berthPerHour{0};

	bool operator==(const FeeRow &) const = default;
};

// An open booking at a venue the player's organisation operates, any company's (L04): its ship and
// company, whether it is priority, its state (Manifest.World.BookingState's name), the most it takes
// and what it has taken, in whole credits, and the day its ship must arrive by.
struct BookingRow
{
	std::string shipId;
	std::string companyId;
	bool priority{false};
	std::string state;
	std::int64_t cap{0};
	std::int64_t taken{0};
	std::uint64_t arriveByDay{0};

	bool operator==(const BookingRow &) const = default;
};

// A venue the player's organisation operates, as the stations screen shows it: its posted fees, the
// interest on arrears in percent a year, what it takes of the worth of goods to handle and to haul
// them, with its haul's last hour (L49), and the shares of ships' upgrades and of ships, and, at a
// private one (bookable), its booking terms (L04): the priority premium in percent and the companies it
// denies; the owner's changes not yet applied among them when edited. The open bookings there are of
// every company, the owner's to see.
struct VenueRow
{
	std::string venueId;
	std::vector<FeeRow> fees;
	std::int64_t berthPerOccupantHour{0};
	std::int64_t arrearsPercent{0};
	int handlingBps{0};
	int haulBps{0};
	World::Haulage haulage{};
	ShareRow share{};
	ShareRow shipShare{};
	bool bookable{false};
	std::int64_t priorityPercent{0};
	std::vector<std::string> denied;
	std::string denyId;
	std::vector<BookingRow> bookings;
	bool edited{false};

	bool operator==(const VenueRow &) const = default;
};

// A gate whose fare the player sets (D-132), in percent of its lane's toll, likewise.
struct GateRow
{
	std::string gateId;
	std::int64_t farePercent{0};
	bool edited{false};

	bool operator==(const GateRow &) const = default;
};

// A port site (L05) as the ports screen shows it: the region whose it is, and the company holding it,
// empty for an open one, with its construction's phase (Manifest.World.PortPhase's name), the day it
// must be built by, whether it is the player's own, and the totes delivered of those it needs. A public
// port (publicPort, L85, D-164) is held by none and has its operation: the hours of bidding left while
// it is tendered, else 0; the company running it, none while its region does, its share of the takings
// in percent and the day its term ends; and the company's sealed bid, none placed until it is
// (bidPlaced), with the player's change to it, not yet sent, among bidPercent when edited.
struct SiteRow
{
	std::string venueId;
	std::string regionId;
	std::string companyId;
	std::string phase;
	std::uint64_t deadlineDay{0};
	bool own{false};
	std::uint64_t delivered{0};
	std::uint64_t needed{0};
	bool publicPort{false};
	std::int64_t bidHours{0};
	std::string operatorId;
	std::int64_t sharePercent{0};
	std::uint64_t termEndDay{0};
	bool bidPlaced{false};
	std::int64_t bidPercent{0};
	bool bidEdited{false};

	bool operator==(const SiteRow &) const = default;
};

// A private venue's booking for the ship chosen as the travel screen quotes it
// (World::PriceOf): its terms' revision and the most each class would take, in whole credits, 0 where
// it is past the ledger; and whether the venue denies the company.
struct QuoteRow
{
	std::string venueId;
	std::uint32_t revision{0};
	std::int64_t standard{0};
	std::int64_t priority{0};
	bool denied{false};

	bool operator==(const QuoteRow &) const = default;
};

// A region's ground as the frontier screen shows it (L06): its kind of world (Manifest.WorldKind's
// name, L33), its reserves left in totes, and, on the
// frontier, its concession: the company it is granted to, empty before a first port gives it one,
// whether it is exclusive still and the hours of its term left; before one, the hours it will be
// granted. A frontier region no one governs and no colony is on can be colonised (L87).
struct DepositRow
{
	std::string regionId;
	std::string kind;
	std::uint64_t reserves{0};
	bool frontier{false};
	std::string concessionCompanyId;
	bool exclusive{false};
	std::int64_t hoursLeft{0};
	bool colonisable{false};

	bool operator==(const DepositRow &) const = default;
};

// A venue an extraction project in the region may haul to: one serving the region that the player's
// company's haul may go to without leave, a public one or one their organisation operates.
struct HaulRow
{
	std::string regionId;
	std::string venueId;

	bool operator==(const HaulRow &) const = default;
};

// A company's extraction project (L06): its region and the venue its haul goes to, its phase
// (Manifest.World.ExtractionPhase's name), whether it is the player's own, the totes extracted and
// received, the robots installed and whether it stands idle; and the totes of its equipment delivered
// of those it needs.
struct ExtractionRow
{
	std::string extractionId;
	std::string regionId;
	std::string venueId;
	std::string companyId;
	std::string phase;
	bool own{false};
	bool idle{false};
	std::uint64_t extracted{0};
	std::uint64_t received{0};
	std::uint64_t robots{0};
	std::uint64_t delivered{0};
	std::uint64_t needed{0};

	bool operator==(const ExtractionRow &) const = default;
};

// A company's colony (L87), likewise: its display name, phase (Manifest.World.ColonyPhase's name) and
// the totes of its goods delivered of those it needs; how much of its world's terraforming is done, in
// percent (L90); whether it takes deliveries: while it gathers its goods, and after on a generated
// world, whose people live on them; and its claim's deposit and the day it lapses on while it gathers,
// and its short days in a row once founded (L110).
struct ColonyRow
{
	std::string colonyId;
	std::string displayName;
	std::string regionId;
	std::string companyId;
	std::string phase;
	bool own{false};
	std::uint64_t delivered{0};
	std::uint64_t needed{0};
	std::uint64_t terraformedPercent{0};
	bool takesGoods{false};
	std::int64_t deposit{0};
	std::uint64_t deadlineDay{0};
	std::uint64_t shortDays{0};

	bool operator==(const ColonyRow &) const = default;
};

// A stargate expedition (L09) as the expeditions screen shows it: its sponsor, a company or, for a
// government's, a region; the venue it is built at and its two jump points, with the target system;
// its phase (Manifest.World.ExpeditionPhase's name); whether it is the player's own; the totes of its
// equipment delivered of those it needs; the credits held for it; the day its preparation pauses at
// unless launched, 0 once it is launched or cancelled; and the day its origin gate is worked by, 0
// before it is being built.
struct ExpeditionRow
{
	std::string expeditionId;
	std::string sponsorId;
	std::string venueId;
	std::string jumpPoint;
	std::string targetSystemId;
	std::string targetJumpPoint;
	std::string phase;
	bool own{false};
	std::uint64_t delivered{0};
	std::uint64_t needed{0};
	std::int64_t reserved{0};
	std::uint64_t deadlineDay{0};
	std::uint64_t readyDay{0};

	bool operator==(const ExpeditionRow &) const = default;
};

// A system an expedition from the ship's venue may go to: at least the tuning's least distance away, in
// light years.
struct SystemRow
{
	std::string systemId;
	double lightYears{0.0};

	// Its jump points, which a pair's far gate may stand at.
	std::vector<std::string> jumpPoints{};

	bool operator==(const SystemRow &) const = default;
};

// The company's loose goods at a venue (L07): the oxygen of the tanks its ships exchanged there, in
// kilograms, less than a tote.
struct LooseRow
{
	std::string venueId;
	std::string itemId;
	double quantity{0.0};

	bool operator==(const LooseRow &) const = default;
};

// A player's account as the admin panel shows it (D-148): its role a word, player or moderator.
struct AccountRow
{
	std::string id;
	std::string email;
	std::string role;
	bool locked{false};
	bool token{false};

	bool operator==(const AccountRow &) const = default;
};

// A venue as the travel screen shows it (Travel::Trip): why the ship cannot travel there at the burn
// set, Manifest.Command.Result's name and in the client's words, which the client fills in, both empty
// where it can; what is paid as it sets out, in whole credits, but for its fuel; the fuel it burns, in
// percent of the tanks', of the fuel it burns the greater share of; and how long its cruises and lanes
// last, in hours.
struct RouteRow
{
	std::string venueId;
	std::string refusal;
	std::string reason;
	std::int64_t charges{0};
	std::int64_t fuelPercent{0};
	double hours{0.0};

	// Whether that is longer than the ship's air lasts, so that it is rescued on the way (D-209).
	bool airShort{false};

	// Whether it would land with fuel to be called for (Travel::FuelCallOf) where no report shows any
	// of its pellets on sale (L132).
	bool fuelShort{false};

	// The gates it enters by, in order (Travel::Trip::gates).
	std::vector<std::string> gates;

	// The chance raiders take cargo on the way, in percent; what insuring it costs, in whole credits;
	// and whether it will be insured, as the ship is set and the company can pay.
	double raidPercent{0.0};
	std::int64_t premium{0};
	bool insured{false};

	// The goods banned there (L120); the cargo that would be contraband, the chance of a search in
	// percent, and the fine if there is one, in whole credits.
	std::vector<std::string> banned;
	std::vector<LotRow> contraband;
	std::int64_t searchPercent{0};
	std::int64_t searchFine{0};

	// How many aboard the ship want to go there (L121).
	std::uint32_t passengers{0};

	bool operator==(const RouteRow &) const = default;
};

// The venues about one planet, or in one star system's open space, its planet then empty: both by name,
// or by ID for content the client does not hold; how far off it is, Manifest.Travel.Reach's name; the
// fewest lanes to any of them; and its venues, by ID.
struct RouteGroup
{
	std::string system;
	std::string planet;
	std::string reach;
	std::uint32_t jumps{0};
	std::vector<RouteRow> venues;

	bool operator==(const RouteGroup &) const = default;
};

// A mark on the company's social score (L122): what it was for (Manifest.World.Conduct's name), the
// points it moved, with their sign, the day, from 1, and the ID of the other party or place. The reason
// is the client's words for it, which ClientGame fills in.
struct MarkRow
{
	std::string conduct;
	std::string points;
	std::uint64_t day{0};
	std::string otherId;
	std::string reason;

	bool operator==(const MarkRow &) const = default;
};

// What the client's screens show (docs/client.md, "Screens"), made from the player's snapshot alone.
// The screens act on the ship the player is with (ChosenShip). The travel settings are
// the next journey's, its thrust in percent of the cruise and its acceleration in tenths of g (D-107).
// The tenders are known once a snapshot holds the docked venue's, the market watched (WatchMarket).
// The routes are known once a snapshot holds its trips, the routes watched (WatchRoutes).
// The day is the world's, from 1, with its time of day in minutes since midnight; status is the
// client's words for the last request's answer, which the client fills in. Connected, the world is a
// server's, which steps it itself.
struct Screen
{
	std::string principal;
	std::string companyName;
	bool provisioned{false};
	std::string companyId;
	std::int64_t credits{0};
	std::vector<ShipRow> ships;

	// The ship the player is naming anew (AskName), and the name it has; empty for none.
	std::string namingId;
	std::string namingFrom;
	std::vector<HoldingRow> holdings;
	std::vector<OrderRow> orders;
	std::string venueId;
	std::vector<GoodRow> goods;
	bool tendersKnown{false};
	std::vector<TenderRow> tenders;

	// Where the ship could travel at those settings: the planets, the one it is at first, then its star
	// system's others, then those of other systems by the lanes to them.
	std::vector<RouteGroup> routes;

	// How many days the ship's air lasts, known with the routes; 0 for a hull with no one aboard.
	double airDays{0.0};

	// Whether raiders, and an insurer, are in this world (Content::ScenarioDefinition::raids).
	bool raiders{false};

	// The goods banned at the docked venue (L120), and those a government may ban.
	std::vector<std::string> banned;
	std::vector<std::string> bannable;

	// Whether the player governs a region.
	bool governs{false};

	// Where and of what a standing route's stops may be: every market known, and the goods they trade
	// but those under licence, with every stop's own, by their IDs, so that a list drawn again in
	// another language still has its choice; the most stops, and the percent of what a station offers
	// one buys at most.
	std::vector<std::string> stopVenues;
	std::vector<std::string> stopGoods;
	std::uint64_t mostStops{World::kMostRouteStops};
	std::int64_t stopSharePercent{0};

	// Whether the content has a script for a standing policy to rank its trades by.
	bool policyScripts{false};

	// The reports of the other venues, and the price of buying one in credits (market.reportPrice).
	std::vector<ReportRow> reports;
	std::int64_t reportPrice{0};

	// The stations wanting pellets, the dearest bid first; and what bringing the ship fuel where it is
	// docked costs (Travel::FuelCallOf), in whole credits, 0 for none to bring.
	std::vector<FuelWantedRow> fuelWanted;
	std::int64_t fuelCall{0};

	// The venue whose report the player reads (ReadReport), none for none, and its goods.
	std::string readId;
	std::vector<GoodRow> readGoods;

	// The freight contracts the snapshot holds, by issue order: the open ones are those at the docked
	// venue while the freight screen is shown (WatchMarket).
	std::vector<FreightRow> freight;

	// Whether anyone in this world wants a ride (Content::ScenarioDefinition::passengers), and those
	// waiting at the docked venue, known as the open freight contracts are.
	bool rides{false};
	std::vector<PassengerRow> waiting;

	// The private destinations' bookings quoted.
	std::vector<QuoteRow> quotes;

	// What the player owns: the venues and gates whose charges they set, and the port sites with what
	// a port costs, in whole credits.
	std::vector<VenueRow> venues;
	std::vector<GateRow> gates;
	std::vector<SiteRow> sites;
	std::int64_t portCost{0};

	// The frontier (L06, L87): the running clock in whole hours, each region's ground, the venues an
	// extraction may haul to, every company's extraction projects and colonies.
	std::int64_t runningHours{0};
	std::vector<DepositRow> deposits;
	std::vector<HaulRow> hauls;
	std::vector<ExtractionRow> extractions;
	std::vector<ColonyRow> colonies;

	// Expeditions (L09): every one, what its services cost in whole credits, and, for a new one from
	// the venue the ship is docked at, that venue's system's jump points and the systems far
	// enough away, the nearest first.
	std::vector<ExpeditionRow> expeditions;
	std::int64_t expeditionServices{0};

	// What a consigned tote pays the venue a day, in credits (D-171), as a receipt's does (D-191).
	std::int64_t consignmentFee{0};
	std::vector<ReceiptRow> receipts;

	// The forward contracts there, and the share of the price each side holds as margin, in percent.
	std::vector<ForwardRow> forwards;
	std::int64_t forwardMarginPercent{0};
	std::uint32_t forwardMostDays{0};
	std::vector<AuctionRow> auctions;

	// The loans there, and the most one may ask: its rate, in percent a year, and its days.
	std::vector<LoanRow> loans;
	std::int64_t loanMostPercent{0};
	std::uint32_t loanMostDays{0};

	// How a region repays its creditors (Content::CreditTuning): the percent of its wage tax, and in
	// default, and the days its debt is judged over.
	std::int64_t creditRepayPercent{0};
	std::int64_t creditDefaultPercent{0};
	std::int64_t creditGraceDays{0};
	std::vector<std::string> jumpPoints;
	std::vector<SystemRow> systems;

	// The jump points of the system the funding form has chosen, which ClientGame fills in.
	std::vector<std::string> targetJumpPoints;

	// Every other company, which a venue's owner may deny a booking.
	std::vector<std::string> companies;

	// The company's social score, on a scale from 0 to socialMost with everyone's start at socialStart,
	// and its marks, the latest first (L122).
	int socialScore{0};
	int socialMost{0};
	int socialStart{0};
	std::vector<MarkRow> marks;

	// The scores written after the names shown (ScoreBeside): here so that one's change shows.
	std::vector<Query::NameView> scored;

	// The company's loose goods (L07), and the venues' open bookings it operates are in their rows.
	std::vector<LooseRow> loose;

	// The player's own first.
	std::vector<RegionRow> regions;
	std::int64_t thrustPercent{0};
	std::int64_t accelerationTenths{0};
	bool fastForward{true};
	std::uint64_t day{1};
	std::int64_t minutes{0};
	std::string status;
	bool connected{false};

	// An admin's, over a server (D-148): every player's account as the server last answered, the token
	// it last issued, for the admin to hand over, until it is dismissed, why the last account command
	// was refused, empty when it was done, whether one awaits its answer, and whether the last one's
	// was lost with its connection.
	bool admin{false};
	std::vector<AccountRow> accounts;
	std::string issuedToken;
	std::string accountStatus;
	bool accountBusy{false};
	bool accountUnanswered{false};

	bool operator==(const Screen &) const = default;
};

// The row of the ship the player is with, one of a company's that has any; null for none.
const ShipRow *ChosenShip(const Screen &screen);

// The client's own part of a save, which the world does not hold: the player, and the next journey's
// settings. The shell's saves carry it as the section kSaveSection, a binary archive at kSaveVersion.
struct ClientState
{
	std::string principal;
	std::int64_t thrustPercent{0};
	std::int64_t accelerationTenths{0};
	bool fastForward{true};

	bool operator==(const ClientState &) const = default;
};

// How often a pilot's controls are sent (ClientModel::Pilot): a change no oftener than twenty a second,
// which a server's receiving them can bear and a hand cannot outrun, and a keepalive once a second,
// whatever they are, of the lease's five (Travel::kHelmLeaseSeconds), so four may be lost on the way.
inline constexpr double kFlyLeastSeconds = 0.05;
inline constexpr double kFlyKeepAliveSeconds = 1.0;
static_assert(kFlyKeepAliveSeconds < Manifest::Travel::kHelmLeaseSeconds);

// How long the server's Flights may stop before a connected client takes the helm as left: a second's,
// twenty of them, which a few lost on the way never reach.
inline constexpr double kFlightLapseSeconds = 1.0;

inline constexpr std::string_view kSaveSection = "Manifest.Client";
inline constexpr std::uint32_t kSaveVersion = 1;

std::vector<std::byte> WriteState(const ClientState &state);

// Throws Jettison::Serialise::FormatError for bytes that are not a ClientState of this version.
ClientState ReadState(std::span<const std::byte> bytes);

// Registers the screen's types, the server picker's (ServerScreen) and ClientState with Reflect, for
// the client's data model and its saves, and what it sends a server and hears from one; safe to call
// again.
void RegisterTypes();

// The player's side of a world (docs/client.md, "The model"), with nothing of the UI in it: what the
// screens show, made from the player's snapshot, and their actions sent as the console sends them.
// Over a local world the snapshot is Query::Observe as the player's actor and each action goes through
// Command::Requests::Admit with the player's next sequence, called between steps on the thread that
// steps the world. Over a server's connection (Remote::Client) the snapshot is the newest the server
// sent and each action is submitted to it, as the welcome's actor: a receipt Queued then means sent,
// its order still to come, and an action before the welcome or after the closing is refused
// NotAuthorised before it is sent. Each is kept (Remote::Outbox) until it is heard complete or refused;
// a connection lost after a welcome (Remote::Redials) is dialled again, and once welcomed the model
// sends what it kept, oldest first, under the sequences it first sent them with, which the server's
// ledger answers as the requests they named, so none runs twice (D-125). An action while reconnecting
// is kept so.
class ClientModel
{
  public:
	// A new connection to the same server with the same token, its world content held. Throws when it
	// cannot be made, and the model then stops reconnecting.
	using Dial = std::function<std::unique_ptr<Remote::Client>()>;

	// The content set of the scenario the server names (Remote::Welcome::scenario), over the content
	// the client holds, which a flight is predicted in.
	using Contents = std::function<Content::ContentSet(std::string_view scenario)>;

	// The world's services are those of the world given, and both outlive the model.
	ClientModel(Jettison::Sim::SimWorld &world, const Host::Services &services);

	// Over a connection, which outlives the model and which it polls; with no dial, a lost connection
	// is not made again, and with no contents a ship flown on the server is not predicted.
	explicit ClientModel(Remote::Client &remote, Dial dial = {}, Contents contents = {});

	// The connection played over: the one given, or the last dialled after it was lost; none over a
	// local world.
	Remote::Client *Connection() const
	{
		return m_pRemote;
	}

	// Whether a lost connection is being made again, until its welcome.
	bool Reconnecting() const
	{
		return m_reconnecting;
	}

	// The sequences of the requests sent or kept to send and not yet heard complete or refused,
	// oldest first.
	std::vector<std::uint64_t> Kept() const;

	// Why the connection ended, once it has, a server's message the client cannot read included
	// (BadMessage); none over a local world.
	std::optional<Jettison::Net::Reason> Closed() const;

	// Why the server's welcome was refused, its world content not the client's; none over a local
	// world.
	std::optional<std::string> Refused() const;

	// The player, once Provision has named them or a save has.
	const std::string &Principal() const
	{
		return m_screen.principal;
	}

	void SetPrincipal(std::string principal);

	// What a save keeps of the model, and the model as a save left it.
	ClientState State() const;

	void Restore(const ClientState &state);

	// Whether the market or freight screen is shown: the snapshots then hold the tenders and the open
	// freight contracts at the venue where the ship is docked, and only then, so that no other view
	// carries them (L75).
	void WatchMarket(bool shown)
	{
		m_marketShown = shown;
	}

	// Whether the travel screen is shown: the snapshots then hold the trips at the burn set, and only
	// then, since each is reckoned as a journey is.
	void WatchRoutes(bool shown)
	{
		m_routesShown = shown;
	}

	// The galaxy panel's map, as the player knows the galaxy: the content's systems and lanes, the
	// pairs open to all, and the stations among the routes, with the ship's own (docs/client.md, "The
	// galaxy panel"). None before the content is there; with no ship, the systems and the lanes alone.
	// The routes are watched for it.
	GalaxyMap Map();

	// Whether the regions screen is up, which lists the goods a government may ban.
	void WatchRegions(bool shown)
	{
		m_regionsShown = shown;
	}

	// Whether the skill trees' window is shown: its screen is made then, and only then.
	void WatchTrees(bool shown)
	{
		m_treesShown = shown;
	}

	// The skill trees' window: the tree of the ship chosen, and the node chosen in detail.
	const TreeScreen &Trees() const
	{
		return m_trees;
	}

	// The trees shown, kShipTrees until others are asked for, kRegionTrees: a region's, the first the
	// player governs until one is chosen, or kStationTrees: a station's, the first they operate, or
	// else have a ship docked at.
	void ShowTreesOf(std::string kind)
	{
		m_treeKind = std::move(kind);
	}

	// The ship, which the player is then with, the region or the station of the trees shown.
	void ChooseTree(std::string id)
	{
		m_saleAsked.clear();
		if (m_treeKind == kStationTrees)
			m_treeStation = std::move(id);
		else if (m_treeKind == kRegionTrees)
			m_treeRegion = std::move(id);
		else
			ChooseShip(std::move(id));
	}

	void ChooseNode(std::string nodeId)
	{
		m_treeNode = std::move(nodeId);
		m_saleAsked.clear();
	}

	// The next tier of the skill bought for the ship chosen, by the offer that sells it
	// (Company::Upgrade): UnknownTarget for a skill none sells.
	Command::Receipt FitSystem(std::string_view skillId);

	// The next tier of the skill bought for the station chosen (Company::UpgradeStation).
	Command::Receipt FitStation(std::string_view skillId);

	// A ship of the hull bought at the dry dock of the station chosen, at the price its window shows
	// (Company::BuyShip) and named as given; one of the company's docked there asked to be sold, which
	// the window has the player press again for, and sold (Company::SellShip).
	Command::Receipt BuyShip(const std::string &hullId, std::string name = {});
	void AskSale(std::string shipId)
	{
		m_saleAsked = std::move(shipId);
	}
	Command::Receipt SellShip(const std::string &shipId);

	// A ship of the company's the player is to name anew, empty for none, until it has another name or
	// an administrator's; and that ship named so (Company::RenameShip).
	void AskName(std::string shipId);
	Command::Receipt RenameShip(std::string name);

	// The project put at the back of the queue of the region chosen, or taken out of it
	// (Procurement::Queue and CancelProject).
	Command::Receipt QueueProject(const std::string &projectId);
	Command::Receipt CancelProject(const std::string &projectId);

	// The goods its queue needs tendered for, or no longer, up to the spending limit its window shows
	// (Procurement::SetDevelopment): its policy's, or a default where none has been set. Steps
	// move the limit on the screen alone until it is sent.
	Command::Receipt SetDevelopment(bool tender);
	void AdjustSpendingLimit(std::int64_t steps);

	// The snapshot and the screen made from it again, and the last request's answer taken if it has
	// come.
	void Refresh();

	const Query::Snapshot &Snapshot() const
	{
		return m_snapshot;
	}

	// How the lists that hold content by ID are ordered: by what the player reads for each ID (L65), as
	// this gives it. In ID order with none.
	using SortKey = std::function<const std::string &(const std::string &id)>;

	void SortBy(SortKey sortKey)
	{
		m_sortKey = std::move(sortKey);
	}

	// What the company, ship or organisation was named by its player, as the snapshot has it; empty for
	// an ID it has no name of.
	std::string_view GivenName(std::string_view id) const;

	const std::vector<Query::NameView> &GivenNames() const
	{
		return m_snapshot.names;
	}

	// The social score shown beside the name (L122): of any company but the player's own, and of an
	// organisation another player directs. None for any other ID.
	std::optional<int> ScoreBeside(std::string_view id) const;

	const Screen &View() const
	{
		return m_screen;
	}

	// The ship the player is with (D-216), which every action and screen of one ship is of: the
	// company's first until one is chosen, and again while it has not the one that was. Another chosen,
	// a helm held is left first, and what the ship was doing goes on: a journey, a landing the docks
	// have, its standing policy. One the company no longer has is not chosen; before its ships are
	// known, any is.
	void ChooseShip(std::string shipId);

	// As it was last chosen, whether the company has it or not; empty for never.
	const std::string &ShipId() const
	{
		return m_shipId;
	}

	// Every ship of the company as the fleet screen shows it.
	FleetScreen Ships();

	// The last request sent: none before the first; Succeeded or why not once it has run or been
	// refused, and none while it waits for its step.
	bool Waiting() const
	{
		return !m_waiting.empty();
	}

	std::optional<Command::Result> LastResult() const
	{
		return m_last;
	}

	// The player's company provisioned, as the host does for a new player: the principal named and
	// given the company and its ship, named as given (D-123). Refused for a principal the model has
	// already. Over a connection the principal is the welcome's, whatever is given (D-122).
	Command::Receipt Provision(std::string principal, std::string companyName, std::string shipName);

	// An order for a tote of the good at the venue where the ship is docked, at its best ask or bid;
	// and an order withdrawn.
	Command::Receipt Buy(std::string_view itemId);

	Command::Receipt Sell(std::string_view itemId);

	// Every tote of the good the company holds where the ship is docked, consigned (D-171): listed at
	// the best ask until it sells, or the order is withdrawn.
	Command::Receipt Consign(std::string_view itemId);

	Command::Receipt Cancel(std::string orderId);

	// A warehouse receipt (D-191) for every tote of the good the company holds where the ship is
	// docked; the company's receipt there offered at its value or withdrawn; another's offered there
	// bought at its price; and the company's own collected whole into its warehouse there.
	Command::Receipt IssueReceipt(std::string_view itemId);

	Command::Receipt OfferReceipt(const std::string &receiptId);

	Command::Receipt WithdrawReceipt(const std::string &receiptId);

	Command::Receipt BuyReceipt(const std::string &receiptId);

	Command::Receipt CollectReceipt(const std::string &receiptId);

	// A forward contract (D-192) offered where the ship is docked, to deliver (sell) or to take and pay
	// for; another's accepted as it is shown; the company's own withdrawn, or delivered with the
	// receipt its row names.
	Command::Receipt OfferForward(
	    std::string itemId, std::uint64_t totes, std::int64_t price, std::uint32_t days, bool sell);

	Command::Receipt AcceptForward(const std::string &forwardId);

	Command::Receipt WithdrawForward(const std::string &forwardId);

	Command::Receipt DeliverForward(const std::string &forwardId);

	// A loan (D-194) asked for against the company's receipt, at a rate in percent a year; another's
	// lent as it is shown; the company's own repaid, or withdrawn before it is lent.
	Command::Receipt AskLoan(
	    const std::string &receiptId, std::int64_t principal, int percent, std::uint32_t days);

	Command::Receipt GrantLoan(const std::string &loanId);

	Command::Receipt EndLoan(const std::string &loanId);

	// The least an auction there takes next, bid (D-193).
	Command::Receipt BidAuction(const std::string &auctionId);

	// All the company holds of the good there moved aboard, or all the ship has of it ashore.
	Command::Receipt Load(std::string_view itemId);

	Command::Receipt Unload(std::string_view itemId);

	// The next journey's settings, kept within what Travel takes, and the journey begun to a venue.
	void SetThrust(std::int64_t percent);

	void SetAcceleration(std::int64_t tenths);

	Command::Receipt Travel(std::string venueId);

	// When a ship's cargo is insured, by Manifest.World.Insure's name, InvalidQuantity for no
	// such one; and what the insurer owes for it claimed (Travel::SetInsurance,
	// Travel::ClaimInsurance).
	Command::Receipt SetInsurance(std::string_view when, std::string shipId);

	Command::Receipt ClaimInsurance(std::string shipId);

	// Has fuel brought to the ship the player is with (Travel::CallFuel).
	Command::Receipt CallFuel();

	// The ship's helm taken or left (Travel::Helm); the pilot's controls, the ship's ID filled in
	// (Travel::Fly), which a client at the helm sends at least once a second to keep its lease
	// (Travel::kHelmLeaseSeconds); and the ship let go of its pad for its pilot to fly
	// (Travel::Undock). A Fly is not the request the screens wait on, so it leaves their status line
	// to the request before it.
	Command::Receipt Helm(bool take);

	Command::Receipt Fly(Manifest::Travel::Fly controls);

	Command::Receipt Undock();

	// The ship's landing gear put out or drawn up by its pilot (Travel::Gear).
	Command::Receipt Gear(bool out);

	// The ship docked by the docks (docs/client.md, "The helm"): from the helm, Travel to the reference
	// venue, unless the ship is coming in to it already, and the helm left, which the docks fly a
	// ship holding a berth in from (D-155). Refused NotAuthorised away from the helm, UnknownTarget
	// with no reference venue and AlreadyThere docked; and as Travel or Helm refuse, the pilot then
	// keeping the helm, which is left only once the journey has started. TakeBack takes the helm again,
	// the berth kept, refused NotAuthorised with no auto-dock under way. An auto-dock ends once the
	// ship has docked or the helm is the pilot's again.
	Command::Receipt AutoDock();

	Command::Receipt TakeBack();

	bool AutoDocking() const
	{
		return m_autoDocking;
	}

	// The pilot's controls, quantised (Quantise) and sent as a Fly against the reference station when
	// they change, no oftener than kFlyLeastSeconds of simulated time, and every kFlyKeepAliveSeconds
	// whatever they are, which keeps the lease; none when nothing is due. Called once a frame while the
	// player is at the helm. Over a connection the time is the predicted world's, and none is sent
	// before it is made.
	std::optional<Command::Receipt> Pilot(const Jettison::Physics::FlightControls &controls);

	// Whether the player's company is at the chosen ship's helm, as the world has it: a ship flown by
	// hand is flown in real time, so the client passes over nothing while it is (D-155). Over a
	// connection, while the server's Flights come, none missing for kFlightLapseSeconds, and say this
	// session steers: one that says another does ends it at once.
	bool AtHelm() const;

	// The ship chosen and the station of the venue it flies by (the one it last docked at, or
	// is arriving at), in the local world or the predicted one: null for none.
	entt::entity ShipEntity() const;

	entt::entity StationEntity() const;

	// The ship flown on the server, predicted ahead of it (Prediction): none locally, before the
	// first Flight or the content to predict it in, or in a frame no station is. Its world is stepped
	// by whoever shows it (Prediction::Seconds and Step); the model takes the Flights into it.
	const Prediction *Predicted() const
	{
		return m_pPrediction.get();
	}

	// The same, shared with a shell that shows and steps its world, which holds it until it lets go
	// of it, though the model has dropped it.
	const std::shared_ptr<Prediction> &Predicting() const
	{
		return m_pPrediction;
	}

	// The fleet of the world ShipEntity and StationEntity are in: the local world's, or the predicted
	// one's; none over a connection with nothing predicted.
	const Manifest::Travel::Fleet *Fleet() const;

	// What the helm's HUD shows, made again by each Refresh; none while the player is not at a helm or
	// auto-docking.
	const HelmReadout &Readout() const
	{
		return m_readout;
	}

	// The ship's life support resupplied where it is docked: its tanks refilled, its scrubbers
	// replaced; and whether it, or the ship named, refuels as it docks.
	Command::Receipt Refill();

	Command::Receipt Replace();

	Command::Receipt SetRefuel(bool enabled, std::string shipId = {});

	// The ship's standing trade policy on or off, as the world's own traders have it: no target or
	// allowance, a thrust chosen with each trade, and contracts bid on (Policy::ProvisionTraders); and
	// the least a trade may make of its cost, in basis points.
	Command::Receipt SetAutopilot(bool enabled, std::uint32_t leastMarginBps = 0);

	// A setting of a ship's standing trade policy changed on the screen alone, by steps up or down:
	// `margin`, `target`, `allowance` and `thrust`, each kept within what Policy::Set takes; `enabled`,
	// `contracts` and `scouting` turned over; `script`, the content's next, or none. The changes are
	// sent together by ApplyAutopilot, so that none is lost to a press before the last was answered,
	// and kept until the ship's policy is as they say.
	void AdjustAutopilot(const std::string &shipId, std::string_view setting, std::int64_t steps);

	Command::Receipt ApplyAutopilot(const std::string &shipId);

	// A ship's standing route changed on the screen alone, until ApplyAutopilot sends it: a stop added
	// at its end, at another station than the last and selling what that bought, or taken away; a
	// stop's station (`venue`) or good (`item`) chosen, its price then PriceOffered's; and its
	// totes or its price moved by steps, a tote or a percent each, or its `side` turned over.
	void AddStop(const std::string &shipId);

	void DropStop(const std::string &shipId, std::size_t at);

	void ChooseStop(
	    const std::string &shipId, std::size_t at, std::string_view what, const std::string &id);

	void AdjustStop(
	    const std::string &shipId, std::size_t at, std::string_view what, std::int64_t steps);

	// The basic income of a region the player governs, turned on or off, or its amount moved by steps,
	// on the screen alone until ApplyRegion sends both, kept as AdjustAutopilot's changes are.
	void TurnBasicIncome(const std::string &regionId);

	void AdjustBasicIncome(const std::string &regionId, std::int64_t steps);

	// What of the region's basic income and fines the player has changed, sent together; refused with
	// UnknownTarget when nothing has been.
	Command::Receipt ApplyRegion(const std::string &regionId);

	// The region's fine for an override moved by steps on the screen alone, kept with the basic
	// income's until ApplyRegion; its fines put back to the tuning's, and a company's fines to it
	// forgiven, are sent at once.
	void AdjustFines(const std::string &regionId, std::int64_t steps);

	Command::Receipt ResetFines(const std::string &regionId);

	// The good banned, or allowed again, by the government of the region the player governs (L120), at
	// once.
	Command::Receipt Ban(const std::string &regionId, const std::string &itemId, bool banned);

	Command::Receipt Forgive(const std::string &regionId, const std::string &companyId);

	// An admin's account command sent to the server (Remote::AccountRequest, D-148): list, or lock,
	// unlock, revoke, delete or ban (delete and ban) the player named, or issue a player's account of
	// the email; the answer comes to the screen's accounts. Nothing over a local world, for a player
	// not an admin or while the one before awaits its answer.
	void Accounts(std::string verb, std::string accountId = {}, std::string email = {});

	// Takes the issued token off the screen, the server never giving it again.
	void DismissToken();

	// The region bought by the player's company at its price, offering a percent more than the screen
	// shows (Company::Buy, D-147), refused with no money paid if it has risen past that since;
	// UnknownTarget for a region not for sale.
	Command::Receipt BuyRegion(const std::string &regionId);

	// The company's credit offered to a region, at most the limit owed at a percent a year, and
	// withdrawn, what is owed staying owed (Trade::OfferCredit, L30).
	Command::Receipt OfferCredit(const std::string &regionId, std::int64_t limit, int percent);
	Command::Receipt WithdrawCredit(const std::string &regionId);

	// The wage tax of a region the player governs moved by steps of a percent, kept with its basic
	// income until ApplyRegion (Trade::SetWageTax).
	void AdjustTax(const std::string &regionId, std::int64_t steps);

	// Its minimum wage likewise, by steps of five percent of the normal wage (Trade::SetMinimumWage).
	void AdjustWage(const std::string &regionId, std::int64_t steps);

	// A setting of a venue the player's organisation operates changed on the screen alone, by steps:
	// `docking-<pad class>` and `berth-<pad class>` by a tenth of the fee, at least a credit,
	// `occupant` by a credit, `arrears` and `priority` by a percent and ten, `handling` and `haul` by
	// half a percent within the tuning's bounds, `share` and `shipShare` by
	// the tuning's step of a station's share of ships' upgrades and of ships; and a company denied or
	// allowed again. ApplyVenue sends what changed, its fees (Company::SetFees) and its terms
	// (Travel::SetTerms), each kept as AdjustAutopilot's changes are; UnknownTarget when nothing has.
	void AdjustVenue(const std::string &venueId, std::string_view setting, std::int64_t steps);

	// Its `share` or `shipShare` likewise, so many of the tuning's steps above the least, within its
	// bounds.
	void SetShare(const std::string &venueId, std::string_view setting, std::int64_t step);

	void Deny(const std::string &venueId, const std::string &companyId, bool denied);

	Command::Receipt ApplyVenue(const std::string &venueId);

	// A gate's fare moved by steps of ten percent, and sent (Travel::SetFareScale).
	void AdjustFare(const std::string &gateId, std::int64_t steps);

	Command::Receipt ApplyFare(const std::string &gateId);

	// A port started on the site by the player's company, the ship's goods for it delivered, or
	// the port abandoned (Company::StartPort, DeliverPort, AbandonPort).
	Command::Receipt StartPort(const std::string &venueId);

	Command::Receipt DeliverPort(const std::string &venueId);

	Command::Receipt AbandonPort(const std::string &venueId);

	// The ship booked at a private venue at the price quoted (Travel::Book), its terms' revision
	// and the quote's cap the most it pays; UnknownTarget for a venue not quoted. And its open booking
	// cancelled.
	Command::Receipt Book(const std::string &venueId, bool priority);

	Command::Receipt CancelBooking();

	// An extraction project started by the player's company in a frontier region, its haul received at
	// the venue; its equipment, and once it works its robots, delivered from the ship; and a
	// colony started in a region, its puppet government named, its goods delivered likewise, and its
	// claim abandoned before it is founded (Company::StartExtraction, DeliverExtraction, StartColony,
	// DeliverColony, AbandonColony).
	Command::Receipt StartExtraction(const std::string &regionId, const std::string &venueId);

	Command::Receipt DeliverExtraction(const std::string &extractionId);

	Command::Receipt StartColony(const std::string &regionId, std::string displayName);

	Command::Receipt DeliverColony(const std::string &colonyId);

	Command::Receipt AbandonColony(const std::string &colonyId);

	// An expedition funded by the player's company from the venue the ship is docked at, from a
	// jump point there to the target system's, an empty one for a gate site of its own; its equipment
	// delivered from the ship, and its launch (Company::FundExpedition, DeliverExpedition,
	// LaunchExpedition).
	Command::Receipt FundExpedition(
	    std::string jumpPoint, std::string targetSystemId, std::string targetJumpPoint);

	Command::Receipt DeliverExpedition(const std::string &expeditionId);

	Command::Receipt LaunchExpedition(const std::string &expeditionId);

	// A tender's bid changed on the screen alone, by steps of a percent of its budget, at least a
	// credit: `total` within 1 to the budget, and `influence`, the credits paid with the bid, at least
	// 0. PlaceBid sends the bid as it stands, a new one or the replacement of the company's, with its
	// influence (Procurement::Bid); UnknownTarget for a tender not shown.
	void AdjustBid(const std::string &tenderId, std::string_view setting, std::int64_t steps);

	Command::Receipt PlaceBid(const std::string &tenderId);

	// A freight contract of the company's, sent as the console's freight verbs are (Freight::Post and
	// the rest): totes of an item from the venue the ship is docked at to a destination, for the
	// most fee, its bids open and its delivery given the days (UnknownTarget with no ship docked);
	// cancelled while open; and, by the carrier's ship chosen or the contract's, collected, delivered
	// or abandoned. The fee of a bid moves by steps of a hundredth of the most fee, at least a credit,
	// from 1 to the most, on the screen alone until BidFreight sends it, the company's bid or its
	// replacement at the revision shown; WithdrawFreight takes it back.
	Command::Receipt PostFreight(
	    std::string itemId, std::string destinationId, std::uint64_t totes, std::int64_t fee,
	    std::uint32_t bidDays, std::uint32_t deliveryDays);

	Command::Receipt CancelFreight(const std::string &freightId);

	void AdjustFreightBid(const std::string &freightId, std::int64_t steps);

	Command::Receipt BidFreight(const std::string &freightId);

	Command::Receipt WithdrawFreight(const std::string &freightId);

	Command::Receipt CollectFreight(const std::string &freightId);

	Command::Receipt DeliverFreight(const std::string &freightId);

	Command::Receipt AbandonFreight(const std::string &freightId);

	// A party waiting where the ship is docked taken aboard it, and one aboard put off there
	// (Travel::Board and PutOff); UnknownTarget with no ship.
	Command::Receipt BoardParty(const std::string &partyId);

	Command::Receipt PutOffParty(const std::string &partyId);

	// A venue's report bought for the company (Trade::BuyReport), at the price the screen shows.
	Command::Receipt BuyReport(const std::string &venueId);

	// Shows the goods of the report the player has of another venue, as a purchase of one does.
	void ReadReport(std::string venueId)
	{
		m_readId = std::move(venueId);
	}

	// The ship's emptiest oxygen tank exchanged for a full one where it is docked (Company::Exchange).
	Command::Receipt ExchangeTank();

	// A public port's operation bid moved by steps of a percent of its takings on the screen alone, and
	// sent as the company's sealed bid (Company::BidOperation); UnknownTarget for a site not a public
	// port.
	void AdjustOperationBid(const std::string &venueId, std::int64_t steps);

	Command::Receipt BidOperation(const std::string &venueId);

	// Whether the client passes over a journey's steps, and whether the ship chosen is under way: of a
	// server's world, as its newest snapshot shows it.
	void SetFastForward(bool enabled);

	bool UnderWay() const;

	// The world stepped on while a journey is under way, its quiet steps passed over
	// (Jettison::Sim::SimWorld::FastForward), for at most the budget and to no further than the step
	// the journey ends at: the steps taken. A frame calls it once; nothing is taken with fast-forward
	// off, no journey under way, a helm the player holds, whose ship is flown in real time, or over a
	// connection, whose server steps its own world.
	std::uint64_t FastForward(std::chrono::nanoseconds budget);

  private:
	// What the screens do with a request's answer: nothing; wait for it and show it; or wait for it
	// with those sent before it by the same press, whose first refusal they show once all have
	// answered.
	enum class Answer : std::uint8_t
	{
		Ignored,
		Awaited,
		Joined
	};

	// The helm's handover to the docks and back (AutoDock, TakeBack): the request each step waits on.
	enum class Handover : std::uint8_t
	{
		Approach,
		Leave,
		Take
	};

	// A request sent as the player's own.
	template <typename T>
	Command::Receipt Send(
	    std::string_view command, std::uint32_t version, const T &payload,
	    Answer answer = Answer::Awaited);

	// A refusal made here, before anything is sent, answered as the world's are.
	Command::Receipt Refuse(Command::Result result);

	// The replies the connection has, the answer waited on taken from them; a new welcome taken, and
	// a lost connection dialled again.
	void Receive();

	void TakeAccounts();

	// What was kept sent again on a new connection, under its own sequences.
	void TakeWelcome();

	// The server's Flights taken: the predicted world made at the first, corrected to each, and dropped
	// once they stop.
	void Follow();

	// A new connection made for the one closed, at most once each kRedialInterval, unless the closing
	// was a refusal.
	void Redial();

	Command::Receipt Admit(
	    const Command::Actor &actor, std::string_view command, std::uint32_t version,
	    std::span<const std::byte> payload, Answer answer = Answer::Awaited);

	// An awaited request's answer, shown once no other of its press is waited for.
	void Conclude(Command::Result result);

	// A request of this sequence answered.
	void Hear(std::uint64_t sequence, Command::Result result);

	// The helm left or taken as a step of the handover, and the step answered.
	Command::Receipt HandHelm(Handover step, Answer answer);

	void HandOver(Handover step, Command::Result result);

	// The ship chosen, null for a company with none.
	const Query::ShipView *Ship() const;

	// The ship's helm, held or asked for, left, with all that was of the pilot's at it.
	void LetGo(const std::string &shipId);

	// The standing route as the player has changed it, begun from the ship's own; null for no such
	// ship, and with an index for no such stop.
	std::vector<World::RouteStop> *RouteDraft(const std::string &shipId, std::size_t at = 0);

	// The best ask, or for a sale the best bid, for the stop's good at its station by the player's
	// report, a credit with none.
	std::int64_t PriceReported(const World::RouteStop &stop) const;

	// The price a stop is first given: the one reported, but for a sale of a good the route buys no
	// less than a step over the most it pays.
	std::int64_t PriceOffered(
	    const std::vector<World::RouteStop> &stops, const World::RouteStop &stop) const;

	// Where and of what the stops of a route may be.
	void MakeStopChoices();

	// All that is shown, made from the snapshot.
	void MakeViews();

	void MakeScreen();

	// The goods banned where the ship is docked, and those a government may ban (L120).
	void ListBans(Screen &screen);

	// The screen's social score and marks, a step lasting the seconds given (L122).
	void ApplySocial(Screen &screen, const Query::CompanyView &company, double fixedStep);

	// The screen's lists in the order of m_sortKey, the regions the player governs first still.
	void SortLists();

	// The screen's rows of what the player owns, of the port sites and of the private destinations'
	// quotes, a step lasting the seconds given.
	void MakeOwned(double step);

	// The skill trees' window, while it is shown.
	void MakeTrees();
	void MakeShipTrees(const Content::ContentSet &content);
	void MakeRegionTrees(const Content::ContentSet &content);

	void MakeStationTrees(const Content::ContentSet &content);

	// The stations the player operates, then the others their ships are docked at, the one shown
	// chosen.
	std::vector<TreeSubject> TreeStations(const Content::ContentSet &content) const;

	// The region whose tree is shown, null for no regions.
	const Query::RegionView *TreeRegion() const;

	// The spending limit shown for the region.
	std::int64_t SpendingLimit(const Query::RegionView &region) const;

	// The routes, made from the snapshot's trips.
	void MakeRoutes();
	void MakeFuelWanted(double step);

	// The freight rows, made from the snapshot at its step; and the ship that collects or delivers a
	// contract, the one the first collection fixed, else the one chosen, empty for no contract or ship.
	void MakeFreight(double step);

	std::string FreightShip(const std::string &freightId) const;

	// The ships' passengers and those waiting, likewise.
	void MakePassengers(double step);

	// Its rows of the frontier and the expeditions, likewise.
	void MakeFrontier(double step);

	// The reference venue followed, and the helm's readout made from the world.
	void MakeReadout();

	// One of the world and its services, or the connection: the one given, or the last dialled,
	// which the model owns.
	Jettison::Sim::SimWorld *m_pWorld{nullptr};
	std::optional<Host::Services> m_services;

	// The ships' standing trade policies as the player has changed them and not yet had them so.
	std::map<std::string, World::Policy> m_drafts;
	std::map<std::string, std::vector<World::RouteStop>> m_routeDrafts;

	// The basic incomes, by region, likewise.
	std::map<std::string, Trade::SetBasicIncome> m_incomeDrafts;

	// The development policies' spending limits, by region, likewise.
	std::map<std::string, std::int64_t> m_limitDrafts;

	// And their fines, likewise; the region's draft, made from what it fines now.
	std::map<std::string, Manifest::Travel::SetFines> m_fineDrafts;

	Manifest::Travel::SetFines *FineDraft(const std::string &regionId);

	// The wage taxes and minimum wages, the venues' fees and terms, and the gates' fares, likewise.
	std::map<std::string, Trade::SetWageTax> m_taxDrafts;

	// The venue whose report the market screen lists the goods of; none for none.
	std::string m_readId;
	std::map<std::string, Trade::SetMinimumWage> m_wageDrafts;
	std::map<std::string, std::pair<World::Fees, World::Terms>> m_venueDrafts;
	std::map<std::string, int> m_fareDrafts;

	// The tenders' bids, by tender: the total and the influence to pay with it; and the public ports'
	// operation bids, by venue, in basis points; likewise.
	std::map<std::string, std::pair<std::int64_t, std::int64_t>> m_bidDrafts;
	std::map<std::string, int> m_operationDrafts;

	// The freight contracts' bids, by contract: the fee; likewise.
	std::map<std::string, std::int64_t> m_freightDrafts;

	// The venue's draft, made from what it posts now; none for a venue the player does not operate.
	std::pair<World::Fees, World::Terms> *VenueDraft(const std::string &venueId);

	// A venue's booking terms as posted, the tuning's where its owner has set none.
	World::Terms Posted(const Query::MarketView &market);

	// The content the world is made of: the local world's, or the server's scenario's, loaded at the
	// first need; none over a connection given no contents or before its welcome.
	const Content::ContentSet *Loaded();

	// The litres each count of the item fills (Content::LitresPerTote), a tote's with no content.
	std::uint64_t LitresPerTote(std::string_view itemId);

	// The region's draft, made from what it pays now; none for a region the player does not govern.
	Trade::SetBasicIncome *IncomeDraft(const std::string &regionId);
	Remote::Client *m_pRemote{nullptr};
	std::unique_ptr<Remote::Client> m_pRedialled;
	Dial m_dial;

	// What is sent and not yet heard; whether this connection's welcome is taken; and whether a lost
	// one is being made again, dialled again no sooner than m_redialAt.
	Remote::Outbox m_outbox;
	bool m_welcomed{false};

	// The account command sent on this connection and not yet answered.
	std::optional<std::uint64_t> m_accountAsked;
	bool m_reconnecting{false};
	std::chrono::steady_clock::time_point m_redialAt{};

	// The server sent what the client cannot read, so nothing more of it is.
	bool m_unreadable{false};

	// The scenario's content, loaded by m_contents at the first Flight; the flight predicted; and when
	// the last Flight came.
	Contents m_contents;
	std::optional<Content::ContentSet> m_content;
	std::shared_ptr<Prediction> m_pPrediction;
	std::chrono::steady_clock::time_point m_flightAt{};
	bool m_marketShown{false};
	bool m_routesShown{false};
	bool m_regionsShown{false};

	// The skill trees' window: whether it is shown, the subjects and the node the player chose, the
	// ships' tree and the regions', by whether one can be restored, each placed once from the content,
	// and what it shows.
	bool m_treesShown{false};
	std::string m_treeKind{kShipTrees};
	std::string m_treeRegion;
	std::string m_treeStation;

	// The ship asked to be sold and not yet confirmed (AskSale), empty for none.
	std::string m_saleAsked;

	// The ship being named anew and the name it had as it was asked (AskName).
	std::string m_namingId;
	std::string m_namingFrom;
	std::string m_treeNode;
	std::optional<SystemTree> m_shipTree;
	std::optional<SystemTree> m_stationTree;
	std::map<bool, RegionTree> m_regionTrees;
	TreeScreen m_trees;
	Query::TripQuotes m_quotes;
	Query::Snapshot m_snapshot;

	// The ship the player is with (ChooseShip); and the station each ship, by ID, was last seen docked
	// at, which its journey's record does not have: where the galaxy's map draws the journey from.
	std::string m_shipId;
	std::map<std::string, std::string> m_lastDocked;
	SortKey m_sortKey;
	Screen m_screen;

	// The requests of the last press whose answers are still to come, the first it was refused with,
	// and the last press's answer; and the sequence last sent.
	std::vector<std::pair<Command::Actor, std::uint64_t>> m_waiting;
	std::optional<Command::Result> m_refused;
	std::optional<Command::Result> m_last;
	std::uint64_t m_sent{0};

	// The helm: the venue the ship flies by, which it last docked at or is arriving at, and which ship
	// that is; whether the player last asked for the helm rather than left it; the Fly last sent and
	// the step it was, once one has been since the helm was taken; and what the HUD shows.
	std::string m_reference;
	std::string m_referenceOf;
	bool m_helmAsked{false};
	Manifest::Travel::Fly m_flown;
	std::uint64_t m_flownAt{0};
	bool m_flying{false};
	HelmReadout m_readout;

	// The helm left for the docks to fly the ship in (AutoDock), until it docks or is taken back; and
	// the step of a handover still to be answered, with its request's sequence.
	bool m_autoDocking{false};
	std::optional<std::pair<Handover, std::uint64_t>> m_handover;
};
} // namespace Manifest::Client
