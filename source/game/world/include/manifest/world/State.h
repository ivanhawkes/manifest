#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <manifest/content/Definitions.h>
#include <manifest/types/Units.h>

namespace Manifest::World
{
// What an entity of the hosted world is. The kind is part of its identity, so a company and a
// region that share a textual ID are two entities, and so are a region's public and household
// accounts, which both carry the region's ID.
enum class Kind
{
	Principal,
	Company,
	Organisation,
	Region,
	CompanyAccount,
	PublicAccount,
	HouseholdAccount,
	Ship,
	// A venue's broker and its account, each by the venue's ID (D-084).
	Broker,
	BrokerAccount,
	// What a venue takes in fees, by the venue's ID: its one credited balance.
	VenueAccount,
	Order,
	// A region's employer and its account, and its households' goods, each by the region's ID (W04):
	// the households' money is the region's HouseholdAccount.
	Employer,
	EmployerAccount,
	Household,
	// A venue's market, by the venue's ID: its Sales (W07).
	Market,
	// A region's public project, by ProjectId: its Project and the inputs delivered to it, its Stock
	// (W12).
	Project,
	// A region's call for goods, by its ID (Procurement::Publish), and the budget it reserves from the
	// region's public account, by the same ID, while it is open (W12).
	Tender,
	TenderAccount,
	// A company's sealed bid on a tender, by BidId (W12).
	Bid,
	// The performance security a tender's winner holds while its contract runs, by the tender's ID;
	// and the margins a forward contract holds (L21) and an auction's leading bid (L24), by its ID.
	BondAccount,
	// A frontier region's exploitation concession's ID (L06), issued with no entity of its own: it is
	// on its region's. A company's extraction project there, by its issued ID, with its Stock while its
	// equipment is delivered.
	Concession,
	Extraction,
	// The world's running clock, one, by kRunningClockId, from its first observation.
	Clock,
	// A company's colony on a frontier region (L87), by its issued ID, with its Stock while its goods
	// are delivered.
	Colony,
	// A company's stargate expedition (L09), by its issued ID, with its Stock while its equipment is
	// delivered; in flight, its carrier.
	Expedition,
	// A company's freight contract (L18), by its issued ID, its fee reserved in a TenderAccount and its
	// carrier's bond in a BondAccount of the same ID.
	Freight,
	// A warehouse receipt (L19), by its issued ID.
	Warrant,
	// A forward contract (L21), by its issued ID, its margins in a BondAccount of the same ID.
	Forward,
	// An auction of seized goods (L24), by its issued ID, its leading bid in a BondAccount of the same
	// ID.
	Auction,
	// A loan against a warehouse receipt (L22), by its issued ID.
	Loan,
	// The cargo insurer's account (L23), kInsurerId, in a scenario with raids alone.
	InsurerAccount,
	// A party of passengers' ID (L121), issued with no entity of its own: it is on the market or the
	// ship it is at (World::Parties).
	Party
};

// Each enumeration's count, raised with each enumerator added: its registration refuses fewer names
// (Reflect's ExpectCount).
inline constexpr std::size_t kKindCount = 33;

// The account of an owner of goods: a Company's, a Broker's, an Employer's or a Household's.
Kind AccountOf(Kind owner);

// Every hosted entity has one, given when it is created and never changed (Identities::Create).
struct Identity
{
	Kind kind{Kind::Principal};
	std::string id;
};

// A player's control identity in the world. Credentials and connections are not world state. An NPC's
// is the world's own (D-097): its jobs act for it, and no client may connect as it.
struct Principal
{
	std::string displayName;
	bool npc{false};
};

struct Company
{
	std::string principalId;
	std::string displayName;
};

struct Organisation
{
	Content::OrganisationKind kind{Content::OrganisationKind::Polity};
	std::string displayName;

	// The player who directs it; empty for one the AI runs.
	std::string principalId;
};

// The one owner of a population. Its money is in its PublicAccount and HouseholdAccount.
struct Region
{
	std::string planetId;
	std::string civilisationId;

	// An Organisation; empty for one no one governs yet.
	std::string governorId;
	double population{0.0};
	double health{0.0};
	double happiness{0.0};

	// The share of its wages withheld for its treasury, in basis points (D-098): 0 to kWholeBps,
	// within the tuning's bounds, posted to every player and set by its governor.
	int wageTaxBps{0};

	// The least any employer there may pay for work begun from now on, in basis points of the normal
	// wage (D-178): kWholeBps, which asks no more than that, to the tuning's
	// economy.minimumWage.mostBps, posted to every player and set by its governor.
	int minimumWageBps{static_cast<int>(Core::kWholeBps)};

	// The rate its employer drives people to work at, in basis points of the normal one (D-142):
	// kWholeBps to the tuning's overwork.maxBps, posted to every player and set by its governor.
	int quotaBps{static_cast<int>(Core::kWholeBps)};

	// How worn down its people are by overwork, 0 to 1 (D-142): it grows the longer they are driven and
	// wears off as they rest.
	double fatigue{0.0};

	// Whether its treasury pays its people a basic income (D-145), and how much: credits for each
	// thousand of them a day, 0 to the tuning's basicIncome.most, posted to every player and set by its
	// governor.
	bool basicIncomeOn{false};
	std::int64_t basicIncome{0};

	// Its government's corruption trait, 0 to 1 (L02): how far an influence payment sways its tenders'
	// awards. Authored, never a player's to set, and kept by whoever governs it.
	double corruption{0.0};

	bool operator==(const Region &) const = default;
};

// A skill a region knows, by Skill node ID, the rank it has developed it to, from 1, and how well that
// is kept up, from 0, none of its upkeep paid of late, to 1 (D-139).
struct SkillRank
{
	std::string skillId;
	int rank{1};
	double kept{1.0};

	bool operator==(const SkillRank &) const = default;
};

// What a region knows, each list sorted and none in it twice: its skills, whose ranks are never lost,
// and the recipes its projects have unlocked there (W12), which outlast the facility that worked them.
struct Knowledge
{
	std::vector<SkillRank> skills;
	std::vector<std::string> recipes;

	bool operator==(const Knowledge &) const = default;
};

// One of a region's facilities, as the scenario seeds it.
struct Facility
{
	std::string facilityId;
	Content::FacilityKind kind{Content::FacilityKind::Workshop};
	bool operational{false};

	bool operator==(const Facility &) const = default;
};

// A region's facilities, by ID, none twice.
struct Facilities
{
	std::vector<Facility> facilities;

	bool operator==(const Facilities &) const = default;
};

// A region's power as its last economic turn left it (L31a), on the region once it has a power plant:
// megawatts its operational plants can make fully fuelled, made and were asked for, and the shares, 0
// to 1, its households, then its industry and then its data centres (L31d) had of what each drew.
struct Grid
{
	double capacity{0.0};
	double made{0.0};
	double drawn{0.0};
	double households{1.0};
	double industry{1.0};
	double dataCentres{1.0};

	bool operator==(const Grid &) const = default;
};

// A region's compute as its last economic turn left it (L31d), on the region once it has a server farm
// or an AI lab: exaflops its operational farms can make, made and its lab wanted, and its AI
// capability, 0 to 1.
struct Compute
{
	double capacity{0.0};
	double made{0.0};
	double wanted{0.0};
	double capability{0.0};

	bool operator==(const Compute &) const = default;
};

enum class ProjectPhase
{
	Tendering,
	Working,
	Paused,
	Done,
	// Behind its region's head in the queue, or taken out of it with what it was delivered (D-110).
	Queued,
	Cancelled
};

inline constexpr std::size_t kProjectPhaseCount = 6;

// An owner's totes of an item on a region's ground and on the way between it and a venue's warehouse
// (L49), by HauledKeyOf where they are listed, none of them empty: a region's employer's, made there
// and going up; or its households', its employer's or a project's (L128), brought down for their use.
// Those under way land at the next hour's round.
struct Hauled
{
	std::string venueId;
	std::string itemId;
	std::uint64_t ground{0};
	std::uint64_t moving{0};

	bool operator==(const Hauled &) const = default;
};

// A region's public project (W12). Tendering, it gathers its inputs in its Stock, at the venues they
// were accepted at, and in its store as they are brought down from there (L128); once every one is
// held, its region knows its skills and has its facility operational, they are consumed once and it is
// Working, a step at a time while that stays operational and Paused while not, worked counting the
// steps; at its last it is Done, its recipe unlocked or its skill taught in its region's Knowledge. A
// region's projects run in its queue's order (D-110), the lowest queued first: one at a time is its
// head, Tendering, Working or Paused, and the rest are Queued behind it or Cancelled.
struct Project
{
	std::string regionId;
	std::string projectId;
	ProjectPhase phase{ProjectPhase::Tendering};
	std::uint64_t worked{0};
	std::uint64_t queued{0};
	std::vector<Hauled> store{};

	bool operator==(const Project &) const = default;
};

// The ID of a region's project, its Kind::Project entity's.
std::string ProjectId(std::string_view regionId, std::string_view projectId);

enum class TenderState
{
	Open,
	// Its contract running, with the company its award went to.
	Awarded,
	// Closed: cancelled by its issuer before its bid close, or closed with no award; or its contract
	// ended, every tote delivered, or in default at its delivery close or abandoned short of them.
	Cancelled,
	Unawarded,
	Fulfilled,
	Defaulted
};

inline constexpr std::size_t kTenderStateCount = 6;

// Why a tender closed its bidding as it did, posted with its award.
enum class Award
{
	// Not yet, or cancelled.
	None,
	// To its lowest bid, or past lower ones whose companies could not fund their bonds.
	Lowest,
	PastUnbonded,
	// Unawarded: no bid, or none whose company could fund its bond.
	NoBids,
	Unbonded
};

inline constexpr std::size_t kAwardCount = 5;

// A region's tender (W12, D-101): its terms, frozen when published and posted to every player. Its
// goods are a project's input or, for a relief tender, an essential need's, for its region's
// households (D-102), accepted at its venue, one serving the region. Its steps, by the clock's count:
// the one it was published at and its bid close, the bid window's days after; its delivery window's
// days run from its award. Open, its budget is reserved in its TenderAccount, and awarded, the total
// less what its deliveries were paid (Owed); closed, it is kept for the record with the step it closed
// at.
struct Tender
{
	std::string regionId;

	// One of the two: the project, or the relief's need.
	std::string projectId;
	std::string needId;
	std::string itemId;
	std::string venueId;
	std::uint64_t totes{0};

	// Whole credits.
	std::int64_t budget{0};
	std::uint64_t published{0};
	std::uint64_t bidClose{0};
	std::uint32_t deliveryDays{0};
	TenderState state{TenderState::Open};
	std::uint64_t closed{0};

	// Posted at its bid close: why, and for an award its company, its total in whole credits, the bond
	// that company holds in the BondAccount, and the step its delivery closes at.
	Award award{Award::None};
	std::string companyId{};
	std::int64_t price{0};
	std::int64_t bond{0};
	std::uint64_t deliveryClose{0};

	// The totes its contract has accepted, all of them once Fulfilled.
	std::uint64_t delivered{0};

	bool operator==(const Tender &) const = default;
};

// The totes of one item in a ship's hold, or its cases for a good kept in them (Core::Container), as
// every count of goods here is; the hold takes them by volume.
struct Lot
{
	std::string itemId;
	std::uint64_t totes{0};

	bool operator==(const Lot &) const = default;
};

// A company's freight contract (L18, D-174): the shipper's goods at an origin venue, carried to a
// destination venue by the company whose bid wins, on a tender's terms (D-101): the goods leave the
// shipper's warehouse as it posts, its most fee reserved in its TenderAccount, and the winner's bond
// held in its BondAccount, then goods are collected into the carrier's ship (collected, the totes the
// ship has taken aboard, which keep their shipper) and delivered into the shipper's warehouse at the
// destination (delivered), each delivery paying its share of the price (Owed). The goods are never in
// the ship's Cargo, but occupy its hold (Chartered). Closed, it is kept for the record with the step
// it closed at.
struct Freight
{
	// The shipper.
	std::string companyId;
	std::string itemId;
	std::string originId;
	std::string destinationId;
	std::uint64_t totes{0};

	// The most fee, in whole credits.
	std::int64_t budget{0};
	std::uint64_t published{0};
	std::uint64_t bidClose{0};
	std::uint32_t deliveryDays{0};
	TenderState state{TenderState::Open};
	std::uint64_t closed{0};

	// Posted at its bid close, as a tender's: why, and for an award its carrier company, the fee in
	// whole credits, the bond in the BondAccount and the step its delivery closes at.
	Award award{Award::None};
	std::string carrierId{};
	std::int64_t price{0};
	std::int64_t bond{0};
	std::uint64_t deliveryClose{0};

	// The carrier's ship, fixed by its first collection; the totes collected and, of them, delivered.
	std::string shipId{};
	std::uint64_t collected{0};
	std::uint64_t delivered{0};

	// Of those collected, the totes raiders (L23) or customs (L120) took from the ship, which come back
	// to no one: the bond pays the shipper for them as for any undelivered.
	std::uint64_t raided{0};

	std::uint64_t Aboard() const
	{
		return collected - delivered - raided;
	}

	bool operator==(const Freight &) const = default;
};

// What a freight's carrier is owed for the totes delivered, as a tender's supplier is.
std::int64_t Owed(const Freight &freight);

// The live freight aboard the ship, collected and not yet delivered: a lot for each item, in item
// order. It weighs on a journey as cargo does (Travel::TonnesAboard), and takes the ship's hold.
std::vector<Lot> FreightAboard(const entt::registry &registry, std::string_view shipId);

// What a contracted tender's supplier is owed for the totes delivered, q of Q: its total T q / Q to
// the nearest credit, a half up (D-101), T once every tote is delivered.
std::int64_t Owed(const Tender &tender);

// A company's sealed bid on an open tender (D-101), seen by its company's principal alone: its total
// in whole credits for all the tender's totes by its delivery close, from 1 to its budget; its
// revision, from 1, the next for each replacement; the step and the global request order it was
// last accepted at, by which the earlier of two equal scores wins; and the whole credits of influence
// its company has paid on it, at least 0 (L02).
struct Bid
{
	std::string tenderId;
	std::string companyId;
	std::int64_t total{0};
	std::uint64_t revision{0};
	std::uint64_t step{0};
	std::uint64_t order{0};
	std::int64_t influence{0};

	bool operator==(const Bid &) const = default;
};

// The ID of a company's bid on a tender, its Kind::Bid entity's.
std::string BidId(std::string_view tenderId, std::string_view companyId);

// The owner is the account entity's Identity: its kind and the owner's ID.
struct Account
{
	// Whole credits.
	std::int64_t balance{0};
};

// A company's ship: its hull, a Manifest.Hull by ID, and the venue it is docked at, empty when it
// is not: set where provisioning parks it, cleared as a journey leaves its pad and set as one docks
// (Journey), and by nothing else.
struct Ship
{
	std::string companyId;
	std::string hullId;
	std::string dockedAt;

	// Its name, its company's to change until an administrator has (nameLocked; D-213): what the
	// screens show rather than its ID, and nothing looks a ship up by.
	std::string displayName;
	bool nameLocked{false};

	bool operator==(const Ship &) const = default;
};

// How far a ship's journey has got (docs/travel.md, "Flying the journey"). Arrived and Failed are where
// it ends; each other leg is waited out on the engine's state.
enum class Leg
{
	// Its pad being let go of, or its place in a queue given up.
	Departing,
	// Flown out of the reach of the station it left, where a cruise does not engage.
	Clearing,
	Cruising,
	// Cleared through a stargate, or waiting to be, then on its lane to another system (L08).
	Transiting,
	// Its pad asked for at the destination: waiting in its queue, or flown in and coming down.
	Arriving,
	Arrived,
	Failed
};

inline constexpr std::size_t kLegCount = 7;

// Why a journey failed, its ship left where it is and its cargo aboard.
enum class Failure
{
	None,
	// The pad would not let the ship go.
	DepartureRefused,
	CruiseRefused,
	// The destination station had no pad the hull fits, or refused the ship.
	PadRefused,
	// The pad given, or the place in the queue, was lost before the ship docked.
	PadLost,
	// A stargate would not clear the ship, or no lanes lead on to its destination.
	GateRefused,
	// The docks let the ship go short of its way out, held back for Dock::kStallSeconds.
	DepartureStalled,
	// A private venue's owner refused its company (World::Terms) and it held no booking there.
	Denied,
	// It waited in a private venue's queue past its booking's queue window (L04).
	QueueTimeout,
	// Its company gave up its clearance or place at a stargate (L38).
	GateLeft
};

inline constexpr std::size_t kFailureCount = 10;

// A ship's fuel (D-107, D-108), in kilograms, apart from its hold: the reaction mass in its tanks
// and the fusion pellets in its drive's magazine, each at most what its hull and the systems fitted
// to it hold (Identities::FuelTanks). Provisioning fills both once.
struct Fuel
{
	double reactionMass{0.0};
	double pellets{0.0};

	bool operator==(const Fuel &) const = default;
};

// The polities licensing a company to buy their venues' licensed goods (W22b; Company::Apply,
// Company::SetLicence), by Organisation ID, in the order granted, each once; on its Company. None for a
// company no polity licenses.
struct Licences
{
	std::vector<std::string> polities;

	bool operator==(const Licences &) const = default;
};

// The scenario's grants a company has claimed (W22b; Company::Claim), by grant ID, in the order
// claimed, each once; on its Company. None for a company that has claimed none.
struct Claims
{
	std::vector<std::string> grants;

	bool operator==(const Claims &) const = default;
};

// The insurer's account's ID (Kind::InsurerAccount): the world has one insurer.
inline constexpr std::string_view kInsurerId = "Insurer";

// When a ship's cargo is insured as it sets out from a venue (Travel::SetInsurance): never, on its next
// journey alone, or on every one, its claims then made as it docks.
enum class Insure
{
	Never,
	Once,
	Always
};

inline constexpr std::size_t kInsureCount = 3;

// The totes of an item a cover is still good for, and what they were worth at the venue left, in whole
// credits.
struct CoveredLot
{
	std::string itemId;
	std::uint64_t totes{0};
	std::int64_t value{0};

	bool operator==(const CoveredLot &) const = default;
};

// A ship's cargo insurance (L23, D-195), on the ship: when it is bought; its latest journey's cover, by
// item, each once, none for one uninsured, and the premium paid for it; and what the insurer owes its
// company for raids and has not paid, the last two in whole credits, at least 0.
struct Insurance
{
	Insure when{Insure::Never};
	std::vector<CoveredLot> cover{};
	std::int64_t premium{0};
	std::int64_t claim{0};

	bool operator==(const Insurance &) const = default;
};

std::optional<std::string> Broken(const Insurance &insurance);

// What a station's customs did as a ship docked with contraband aboard (L120): searched it, taking all
// of it, by item, for a fine in whole credits, paid or owed (Debts); or waved it through.
struct Customs
{
	bool searched{false};
	std::vector<Lot> taken{};
	std::int64_t fine{0};

	bool operator==(const Customs &) const = default;
};

// A ship's journey to a venue, from the Travel command that started it, on the ship's entity. One is
// under way until its leg is Arrived or Failed, which a new journey replaces.
struct Journey
{
	std::string venueId;
	Leg leg{Leg::Departing};
	Failure failure{Failure::None};

	// The clock's step the command ran at the start of.
	std::uint64_t started{0};

	// The fuel its leg burnt as the command admitted it, each at least 0, which the cruise's start
	// settles against the course it then flies (Travel::Travel).
	Fuel paid{};

	// Whether its drive lit within its radius (W22b's override), and what its company was fined for
	// it as it started, paid or owed (Debts), whole credits, at least 0.
	bool override{false};
	std::int64_t fine{0};

	// The destination's docking fee for its ship, as posted when it started, at least 0, and whether
	// its company has paid it: not yet for a ship booked there, whose booking pays its own as it docks.
	std::int64_t docking{0};
	bool dockingPaid{false};

	// The stargate it makes for next, in the system its ship is in (L08); empty once that is its
	// destination's.
	std::string gate{};

	// The gates its route enters by, in order, as it was admitted (L11): planned again at each system
	// over their lanes and links alone, so a pair opened, barred or out of service since neither turns
	// it aside nor takes it through one it has not paid; none within one system.
	std::vector<std::string> route{};

	// What raiders have taken from it on the way (L23), its company's goods and freight alike, by item.
	std::vector<Lot> raided{};

	// What customs did as it docked with contraband aboard (L120); none for a ship with none, or
	// before.
	std::optional<Customs> customs{};

	// What its company pays as it docks for being rescued out of air (D-209), whole credits, above 0
	// for a tow alone: a tug's journey, whose station is the nearest and whose drive is the tug's.
	std::int64_t rescueFee{0};

	// The passengers who have left the ship where it docked (L121), and what they paid, whole credits.
	std::uint32_t alighted{0};
	std::int64_t fares{0};

	bool operator==(const Journey &) const = default;

	bool Ended() const
	{
		return leg == Leg::Arrived || leg == Leg::Failed;
	}

	// Whether a tug has it (D-209).
	bool Towed() const
	{
		return rescueFee > 0 && !Ended();
	}
};

// An owner's goods at one venue's warehouse, in totes (D-087), their total at most kMaxWarehouseTotes.
// Reserved totes back an order and cannot move; the total held is the sum.
struct Holding
{
	std::string venueId;
	std::string itemId;
	std::uint64_t available{0};
	std::uint64_t reserved{0};

	bool operator==(const Holding &) const = default;
};

// What a stock's holdings are in order of: the venue, then the item.
using HoldingKey = std::pair<std::string_view, std::string_view>;

inline HoldingKey KeyOf(const Holding &holding)
{
	return {holding.venueId, holding.itemId};
}

inline HoldingKey HauledKeyOf(const Hauled &hauled)
{
	return {hauled.venueId, hauled.itemId};
}

// A venue's haul (L49), on its Market, as its last hour's round left it: the totes its shuttles can
// carry in one, what set out up to its warehouse and down from it, and what was left waiting for room
// or, a company's, for the credits.
struct Haulage
{
	std::uint64_t capacity{0};
	std::uint64_t up{0};
	std::uint64_t down{0};
	std::uint64_t waiting{0};

	bool operator==(const Haulage &) const = default;
};

// What is left of the totes of an item opened at a venue's warehouse, in the item's unit, above 0 and
// less than a tote: the oxygen of the tanks a company's ships exchanged there (L07). Whole totes of it
// join the owner's Holding.
struct Loose
{
	std::string venueId;
	std::string itemId;
	double quantity{0.0};

	bool operator==(const Loose &) const = default;
};

// Every holding of the owner whose entity carries it, by KeyOf, none of them empty, and its loose
// goods, by venue then item. The owner is the entity's Identity, so equal IDs of two kinds hold apart.
struct Stock
{
	std::vector<Holding> holdings;
	std::vector<Loose> loose{};

	bool operator==(const Stock &) const = default;
};

// What is left of an opened tote, in the item's unit: the households', or a ship's for its life
// support.
struct Opened
{
	std::string itemId;
	double quantity{0.0};

	bool operator==(const Opened &) const = default;
};

// What a ship carries, by item, each lot above 0, and the totes opened for its life support (D-094),
// by item, at most one an item, each still taking its whole tote of the hold until it is used up and
// none sold or unloaded. Its owner's, at no venue.
struct Cargo
{
	std::vector<Lot> lots;
	std::vector<Opened> opened{};

	bool operator==(const Cargo &) const = default;
};

// A tier of a system bought for a ship (W08) or of an upgrade for a station (L115), by its Skill node's
// ID.
struct Fitting
{
	std::string skillId;
	int tier{0};

	bool operator==(const Fitting &) const = default;
};

// The ship systems its company has bought for a ship, by skill ID, each at a tier of at least 1: the
// company's own progression, apart from any civilisation's technology. A ship that has bought none has
// no Systems. On a venue's market, its station's upgrades (L115), which stay with it whoever operates
// it.
struct Systems
{
	std::vector<Fitting> fitted;

	bool operator==(const Systems &) const = default;
};

// A venue's broker (D-084): a trading principal of the venue's operator, its ID the venue's, with
// its money in its BrokerAccount and its goods in its Stock.
struct Broker
{
	std::string operatorId;
};

enum class Side
{
	Buy,
	Sell
};

inline constexpr std::size_t kSideCount = 2;

// An order resting in a venue's book, "Order<n>" by ID. A sell order's totes still to fill are
// reserved in its owner's Holding there; a buy order holds the credits it may still spend in its
// escrow, which goes back to its owner's account when the order leaves the book.
struct Order
{
	// A Company or a Broker, by ID; its Stock is on that entity and its Account is the kind's own.
	Kind ownerKind{Kind::Company};
	std::string ownerId;
	std::string venueId;
	std::string itemId;
	Side side{Side::Buy};

	// The worst price it trades at, a Core::Decimal's raw microcredits per the item's unit.
	std::int64_t limit{0};
	std::uint64_t totes{0};
	std::uint64_t remaining{0};

	// Whole credits, a buy order's alone.
	std::int64_t escrow{0};

	// The venue's listing fee as it was placed, which its escrow was reserved at.
	int feeBps{0};

	// Its place in time priority: the n of its ID.
	std::uint64_t sequence{0};

	// The step from which it no longer matches and leaves the book; 0 for none.
	std::uint64_t expiresStep{0};

	// The sequence of its owner's principal's request that placed it; 0 for a broker's.
	std::uint64_t request{0};

	// A company's sell listed in the venue's warehouse for storage (L16, D-171): it never expires, and
	// its remaining totes pay the storage fee each day. A sell order alone.
	bool consigned{false};

	bool operator==(const Order &) const = default;
};

// A warehouse receipt (L19, D-191), "Warrant<n>" by ID, as a receipt already names a request's reply: a
// company's title to totes of an item stored at a venue's warehouse, apart from every holding. Its
// holder pays their storage each day as a consignment's owner does, may offer the whole to every other
// company at a price, and alone collects the goods into its holding there; it ends with its last tote
// collected. Its totes count in the venue's and the holder's consignment caps.
struct Warrant
{
	// A company.
	std::string holderId;
	std::string venueId;
	std::string itemId;
	std::uint64_t totes{0};

	// What the holder asks for the whole, in whole credits; 0 while it is not offered.
	std::int64_t price{0};

	// The loan it is pledged for (Loan), empty for none: while pledged it is not offered, collected or
	// delivered.
	std::string loanId{};

	bool operator==(const Warrant &) const = default;
};

// A loan against stored goods (L22, D-194), "Loan<n>" by ID: a company pledges a warehouse receipt it
// holds and asks principal for days at an interest fixed as it asks, both in whole credits, and any
// other company lends it. The borrower repays both by the due step, or the receipt is the lender's.
struct Loan
{
	std::string borrowerId;

	// Empty until lent.
	std::string lenderId;
	std::string warrantId;
	std::int64_t principal{0};
	std::int64_t interest{0};

	// The days it runs from the one it is lent on, and the last step of the last, 0 until lent.
	std::uint32_t days{0};
	std::uint64_t dueStep{0};

	bool operator==(const Loan &) const = default;
};

// A forward contract (L21, D-192), "Forward<n>" by ID: one company's promise to deliver totes of an
// item at a venue's warehouse to another by the last step of a day, for a price. Its writer offers it
// as the seller or the buyer, the other side empty, to every other company, which accepts it as the
// other. Each side holds margin, in whole credits, in the contract's BondAccount: the writer's alone
// while it is offered, both once accepted. The seller delivers a warehouse receipt for exactly its
// goods; a side that fails forfeits its margin to the other.
struct Forward
{
	// Companies, one of them empty while it is offered.
	std::string sellerId;
	std::string buyerId;
	std::string venueId;
	std::string itemId;
	std::uint64_t totes{0};

	// What the buyer pays for the whole, and what each side holds, in whole credits.
	std::int64_t price{0};
	std::int64_t margin{0};

	// The last step it may be accepted or delivered in, a day's last.
	std::uint64_t dueStep{0};

	bool operator==(const Forward &) const = default;
};

// An open auction of goods a venue took for a company's debt (L24, D-193), "Auction<n>" by ID: any
// company bids until its last step, each bid at least the least, the leading one held in the auction's
// BondAccount and returned when passed. Closed, the bid pays the debt, the rest is the debtor's, and
// the goods pass by warehouse receipt to the bidder, or back to the debtor if there was none.
struct Auction
{
	std::string debtorId;

	// The docked ship whose arrears the goods were seized for, empty for storage.
	std::string shipId;
	std::string venueId;
	std::string itemId;
	std::uint64_t totes{0};

	// The storage fee unpaid, in whole credits, 0 for a ship's: its arrears are read as it closes.
	std::int64_t owed{0};

	// The leading bidder, empty for none, its bid and the least the next may be, in whole credits.
	std::string bidderId{};
	std::int64_t bid{0};
	std::int64_t least{0};

	// The last step a bid may be made in, a day's last.
	std::uint64_t endStep{0};

	bool operator==(const Auction &) const = default;
};

// A batch of an employer's production (docs/economy.md, "Production"): whole totes of one good made at
// a venue over its duration of work, its gross wage bill reserved from the employer's account as it
// started and paid as the work is done.
struct Batch
{
	std::string venueId;
	std::string itemId;
	std::uint64_t totes{0};

	// Simulation seconds of work at the full rate, and those done, the rate scaled by its region's
	// condition (WorkRate).
	double duration{0.0};
	double progress{0.0};

	// Whole credits: the gross bill, and what of it has been paid. The rest is reserved.
	std::int64_t wages{0};
	std::int64_t paid{0};

	bool operator==(const Batch &) const = default;
};

// A gate's fare, on the gate's entity (Space::Gate), posted to every player: the toll of a ship
// entering there is its lane's times scaleBps, in basis points, above 0 and within the tuning's bounds
// for its kind, which the player directing its operator sets (D-132).
struct GateFare
{
	std::string gateId;

	// An Organisation; empty for a gate no one operates.
	std::string operatorId;
	bool moongate{false};
	int scaleBps{static_cast<int>(Core::kWholeBps)};

	// The company that owns it and takes its tolls, less the regions' tax (D-143); empty for one no
	// player owns.
	std::string companyId{};

	bool operator==(const GateFare &) const = default;
};

// A ship's helm held by its company's player (Jettison::Sim::Helm), and the step manifest.helm leaves
// it at if no Fly comes first (Travel::kHelmLeaseSeconds, D-155).
struct HelmLease
{
	std::uint64_t endsAt{0};

	bool operator==(const HelmLease &) const = default;
};

// What a ship's hull owes for the contacts it has met too hard (D-156), in whole credits above 0, added
// to as manifest.damage reads each step's, and moved into the ship's Arrears at the venue it is docked
// at as soon as it is. None for a hull with nothing owing.
struct Damage
{
	std::int64_t bill{0};

	bool operator==(const Damage &) const = default;
};

// A ship's hard contact as it was billed, for its own company to be told of: the step it was, the speed
// it closed at in metres a second and its repair in whole credits. Contacts in quick succession are one
// (Travel::kOneContactSeconds): the last one's step, the fastest one's speed and the repairs of them
// all. Not state, as the engine's Physics::Thrust is not: nothing in the simulation reads it, and the
// world neither registers, saves nor hashes it, so a world loaded has none until the next.
struct HardContact
{
	std::uint64_t step{0};
	double speed{0.0};
	std::int64_t bill{0};

	bool operator==(const HardContact &) const = default;
};

// An employer's batches under way, at most one a market row it makes, in (venue, item) order; and its
// withholding's carry, the part of a credit withheld toward the next whole one, in 1 / kWholeBps of a
// credit, below kWholeBps, shared by its batches and kept across a change of rate; and what is left of
// the totes it opened for its region's upkeep, by item, each above 0.
struct Production
{
	std::vector<Batch> batches;
	std::int64_t taxCarry{0};
	std::vector<Opened> opened;

	// What its workers have won by striking, in basis points of the normal wage (D-178): it never
	// falls.
	int wageBps{static_cast<int>(Core::kWholeBps)};

	// The first step its workers are back from their last strike; 0 when they have called none.
	std::uint64_t strikeEndsStep{0};

	// Whole credits, halved as each day ends, so the last few days' count: its sales less the inputs it
	// bought, and the gross wages it paid.
	std::int64_t recentGains{0};
	std::int64_t recentWages{0};

	// What it has made and not yet seen into its venues' warehouses (L49).
	std::vector<Hauled> made{};

	// What it keeps for its own use, landed or on its way down (L128): its recipes' next inputs, its
	// ranks' upkeep, its plants' fuel and what its server farms wear out.
	std::vector<Hauled> store{};

	bool operator==(const Production &) const = default;
};

// What an employer pays for a batch it begins, in basis points of the normal wage: what its workers
// have won, or its region's minimum wage when that is more.
inline int PaidBps(const Region &region, const Production &production)
{
	return std::max(region.minimumWageBps, production.wageBps);
}

// What a need has gone without, in the need's unit, over every interval.
struct Unmet
{
	std::string needId;
	double quantity{0.0};

	// Its unmet share smoothed over an hour, 0 to 1 (D-102).
	double pressure{0.0};

	bool operator==(const Unmet &) const = default;
};

// What one of the tuning's classes of a region's people has (L80): its part of the household account's
// credits, as of the last interval; each 0 to 1, how much of the optional goods it would own it does,
// and how much of them it has bought lately; and of its credits what it has set aside for them, unspent
// of its days' allowance.
struct ClassHome
{
	double funds{0.0};
	double possessions{1.0};
	double lately{1.0};
	double saved{0.0};

	bool operator==(const ClassHome &) const = default;
};

// A region's households' goods beyond whole totes, their classes in the tuning's order, and their
// shortages: the opened totes by item, each above 0; each need's unmet total and pressure, from its
// first short interval on; the last interval's severity, 0 to 1; and the intervals a need went short
// in.
struct Pantry
{
	std::vector<Opened> opened;
	std::vector<ClassHome> classes;
	std::vector<Unmet> unmet;
	double severity{0.0};
	std::uint64_t shortIntervals{0};

	// The whole totes brought down to them, which alone they open, and those on their way (L49).
	std::vector<Hauled> store{};

	bool operator==(const Pantry &) const = default;
};

// A ship's own life support (D-045, D-046, D-094): the oxygen left in each tank, in kilograms, and the
// occupant-days left in each installed scrubber cartridge, in its hull's order; the venue whose station
// life support it is connected to, empty while it draws on its own; and the step from which the tank
// exchange under way keeps it docked no longer (L07), 0 for none. Provisioning fills it once; only
// Refill, Replace, Exchange and a rescue (D-209) add to it.
struct LifeSupport
{
	std::vector<double> tanks;
	std::vector<double> cartridges;
	std::string connectedTo;
	std::uint64_t servicedUntil{0};

	bool operator==(const LifeSupport &) const = default;
};

// Whether a journey from a venue refuels the ship first (Travel::Fleet::Refuel), set by its owner's
// Company::SetRefuel; a ship without one does.
struct Refuel
{
	bool enabled{true};

	bool operator==(const Refuel &) const = default;
};

// The totes of an item companies bought and sold as cargo in a venue's book in one step, at least one
// of either: a fill between two companies is in both, and one between a broker, an employer and the
// households in neither.
struct Sold
{
	std::uint64_t step{0};
	std::string itemId;
	std::uint64_t bought{0};
	std::uint64_t sold{0};

	bool operator==(const Sold &) const = default;
};

// An item's latest fill at a venue: the step it settled in and its price, a Core::Decimal's raw
// microcredits per the item's unit.
struct LastSale
{
	std::string itemId;
	std::uint64_t step{0};
	std::int64_t price{0};

	bool operator==(const LastSale &) const = default;
};

// The sales windows in a report's longer count of what ships traded: a day of the hour's.
inline constexpr std::uint64_t kDayWindows = 24;

// What a venue's market has sold (docs/trading.md, "Market observations"), on its Market: the
// companies' trades of at least the last kDayWindows sales windows, by step then item, oldest first,
// and each item's last sale, whoever traded, by item, however long ago.
struct Sales
{
	std::vector<Sold> recent;
	std::vector<LastSale> last;

	bool operator==(const Sales &) const = default;
};

// Where a player's market report is from: a ship of theirs docked there, or the published reports.
enum class Source
{
	Docked,
	Published,

	// One a company bought (BoughtReports).
	Bought
};

inline constexpr std::size_t kSourceCount = 3;

// How corrupt a region's government is, as every player is shown it (L02, D-157): a band of its
// trait, never the trait and never the acts behind it.
enum class CorruptionBand
{
	Clean,
	Low,
	Moderate,
	High,
	Rampant
};

inline constexpr std::size_t kCorruptionBandCount = 5;

// A price a side of a report's book rests at, a Core::Decimal's raw microcredits per the item's unit,
// above 0, and the totes resting at it, at least one.
struct Level
{
	std::int64_t price{0};
	std::uint64_t totes{0};

	bool operator==(const Level &) const = default;
};

// The prices a report keeps of each side of a good's book (D-102): a broker's ladder.
inline constexpr std::size_t kReportLevels = 4;

// One good of a market report: each side's best kReportLevels prices resting, best first, the bids
// highest and the asks lowest; the totes companies bought and sold as cargo over the report's window,
// and over kDayWindows of them; and the good's last sale, its step and price, 0 and 0 for none.
struct Line
{
	std::string itemId;
	std::vector<Level> bids;
	std::vector<Level> asks;
	std::uint64_t bought{0};
	std::uint64_t sold{0};
	std::uint64_t boughtDay{0};
	std::uint64_t soldDay{0};
	std::uint64_t lastStep{0};
	std::int64_t lastPrice{0};

	// A side's best price, 0 for none.
	std::int64_t Bid() const
	{
		return bids.empty() ? 0 : bids.front().price;
	}

	std::int64_t Ask() const
	{
		return asks.empty() ? 0 : asks.front().price;
	}

	bool operator==(const Line &) const = default;
};

// A venue's market as it was (docs/trading.md, "Market observations"): at the completed
// step it was observed at, the clock's step then; its sales window, from the step since to the
// observation, shorter for a market younger than the window; and its goods in the market's order.
struct Report
{
	std::string venueId;
	Source source{Source::Docked};
	std::uint64_t observed{0};
	std::uint64_t since{0};
	std::vector<Line> lines;

	// The venue's star system, its Sim::FrameId.
	std::uint64_t system{0};

	bool operator==(const Report &) const = default;
};

// Every market's report as a player with a ship in its system reads it, by venue ID, on one entity of
// its own: each published market.reportDelaySeconds after it was taken, as the next is, which waits in
// pending till then (Trade::kObserve). Those published before it are in older, by venue ID then newest
// first, as many a venue as make the last market.farReportDelaySeconds late, which is what everyone
// else reads; none where the delays are one. A venue with none published is known to no one. Saved, so
// that a replay's policies choose by the same prices; with the steps its sales windows span.
struct Reports
{
	std::vector<Report> reports;
	std::vector<Report> pending{};
	std::vector<Report> older{};
	std::uint64_t windowSteps{0};

	bool operator==(const Reports &) const = default;
};

// The reports a company has bought (Trade::BuyReport, L20, D-182): at most one of a venue, by venue ID,
// each as a ship docked there would have read it in the step it was bought, with source Bought; on its
// Company, none for a company with none. A principal reads one of them in place of the venue's
// published report while it was observed later (Markets::Find), and it is dropped once every one a
// player may read is as new (Trade::kObserve). Saved, so that standing policies choose by the same
// prices after a replay.
struct BoughtReports
{
	std::vector<Report> reports;

	bool operator==(const BoughtReports &) const = default;
};

// A yearly rate in basis points over a day of it: interest on arrears is owed * rate / kRateYear a day.
inline constexpr std::int64_t kRateYear = 10'000LL * 365;

// A day's interest on what is owed at the yearly rate in basis points, compounded: added to it in whole
// credits, the part of a credit left carried to the next day in units of 1 / kRateYear credits.
void Accrue(std::int64_t &owed, std::int64_t &carry, int rateBps);

// What a venue charges ships of one fee class (Content::FeeClass), in whole credits, each at least 0.
struct ClassFees
{
	// The Dock.BerthClassDefinition, by record name.
	std::string padClass;

	// Paid to the venue as a journey to it starts (Travel::Travel).
	std::int64_t docking{0};

	// Paid by each ship docked at the venue as each simulation hour ends.
	std::int64_t berthPerHour{0};

	bool operator==(const ClassFees &) const = default;
};

// A venue's posted charges (D-097, D-098, D-100), on its Market, in whole credits, each at least 0: its
// operator's to set, each venue's the tuning's charges in the initial state. A change applies to the
// next charge, never to one paid.
struct Fees
{
	// By pad class, in name order, each named once.
	std::vector<ClassFees> classes;

	// Paid with the hour's berth fee for each occupant of a docked ship connected to the venue's life
	// support (D-047).
	std::int64_t berthPerOccupantHour{0};

	// The yearly interest on arrears owed to the venue, in basis points, compounded daily, at most
	// the tuning's usury limit as it is charged.
	int arrearsRateBps{0};

	// The operator's share of a ship's upgrade bought there, of its list price, in basis points, one
	// the tuning allows (Content::ShareAllowed): the less it is, the less the upgrade costs (D-206).
	int upgradeShareBps{0};

	// Its share of a whole ship bought there, of its hull's price, likewise (D-208).
	int shipShareBps{0};

	// Paid by the company whose ship loads goods from the venue's warehouse or unloads them into it, in
	// basis points of what they are worth at base prices (L49), 0 to the tuning's most (PayHandling).
	int handlingBps{0};

	// Paid likewise for the haul between the venue's warehouse and the ground of the regions it serves,
	// by the goods' owner as they set out (PayHaul), from the tuning's crewBps to its most.
	int haulBps{0};

	bool operator==(const Fees &) const = default;
};

// A venue's fees as a share of the tuning's defaults, in basis points, on its Market beside its Fees:
// kDefaultLevelBps in the initial state, moved each day by manifest.pricing while no player directs
// the venue's operator (D-100).
struct Pricing
{
	int levelBps{0};

	bool operator==(const Pricing &) const = default;
};

inline constexpr int kDefaultLevelBps = 10'000;

// A region's fines as the tuning makes them, and how many forgiven fines it remembers.
inline constexpr int kDefaultFineBps = 10'000;
inline constexpr std::size_t kMostPardons = 32;

// What a company could not pay of its fines to one account (D-140), a venue's or a region's public one
// by its kind and ID: whole credits above 0, and the part of a credit of interest as Arrears::carry
// keeps it. The organisation is the venue's operator or the region's governor as it was fined, which
// licenses the company nothing until this is paid; empty for a region with none.
struct Debt
{
	Kind kind{Kind::VenueAccount};
	std::string id;
	std::string organisationId;
	std::int64_t owed{0};
	std::int64_t carry{0};

	bool operator==(const Debt &) const = default;
};

// The fines a company owes, an account each once, in the order first owed; on its Company. Its account
// pays them as each hour ends (Company::kBerthSystem). None for a company that owes none.
struct Debts
{
	std::vector<Debt> debts;

	bool operator==(const Debts &) const = default;
};

// A fine a governor let a company off (D-154), at the step it was forgiven: the whole credits it owed
// the region then, interest included.
struct Pardon
{
	std::string companyId;
	std::int64_t credits{0};
	std::uint64_t step{0};

	bool operator==(const Pardon &) const = default;
};

// What a region's governor has done with its fines (D-154), on the region once a player's governor has
// set or forgiven any, and nowhere else: the rate of its override fine, in basis points of what the
// tuning fines (kDefaultFineBps, 0 to the tuning's fines.overrideMaxBps), applied to the fines made
// after it, never to those already owed; and the last kMostPardons fines forgiven, oldest first.
struct Fines
{
	int overrideBps{kDefaultFineBps};
	std::vector<Pardon> pardons;

	bool operator==(const Fines &) const = default;
};

// The most companies that lend one region, a bound on what a save holds.
inline constexpr std::size_t kMostCreditLines = 16;

// What a company lends a region (L30, D-204) and is owed by it, whole credits: its households and its
// treasury draw on it for essentials their own funds fall short of, up to the limit, and the debt grows
// as each day ends by a day's interest at the yearly rate.
struct CreditLine
{
	std::string companyId;

	// 0 once withdrawn, the line kept until what is owed is repaid.
	std::int64_t limit{0};
	int rateBps{0};
	std::int64_t owed{0};

	// The part of a credit of interest, as Arrears::carry keeps it.
	std::int64_t carry{0};

	// The step the debt began, kept until it is paid in full: a period of credit.graceDays ends every
	// so many days after it.
	std::uint64_t since{0};

	// The most owed as a day ended in the period under way: a debt no smaller as it ends defaults.
	std::int64_t most{0};

	// Until it is paid in full.
	bool defaulted{false};

	bool operator==(const CreditLine &) const = default;
};

// Who lends a region (L30), on the region while a company offers it credit or is owed any: a line a
// company, in the order first offered.
struct Borrowing
{
	std::vector<CreditLine> lines;

	// The part of a credit of the creditors' share of its wage tax, in basis points of one.
	std::int64_t taxCarry{0};

	bool operator==(const Borrowing &) const = default;
};

// What the region owes its creditors in all, at most the ledger's most.
std::int64_t Owed(const Borrowing &borrowing);

// Takes credits, at most what is owed, off the line's debt: paid in full, it is as one never drawn on.
void Repaid(CreditLine &line, std::int64_t credits);

// Drops the region's lines withdrawn with nothing owed, and its Borrowing with the last of them.
void Tidy(entt::registry &registry, entt::entity region);

// What a docked ship's company could not pay of its berth fees, in whole credits above 0, owed to the
// venue the ship is docked at, its interest added to it as each day ends: paid first as the next hour
// ends, and all of it before the ship leaves (Travel::Travel), so a ship that is not docked owes none.
// Past the grace, its cargo is seized for it (Policy::kSeizureSystem).
struct Arrears
{
	std::int64_t owed{0};

	// The part of a credit of interest accrued and not yet added to what is owed, in units of
	// 1 / kRateYear credits, below kRateYear, so a small debt accrues exactly over the days.
	std::int64_t carry{0};

	// The step whose berth fee began them, kept until they are paid in full.
	std::uint64_t since{0};

	bool operator==(const Arrears &) const = default;
};

// A booking's priority class at a private station (L04): what its owner's queue serves first, the
// priority class before the standard, both before a ship that comes unbooked.
enum class PriorityClass
{
	Standard,
	Priority
};

inline constexpr std::size_t kPriorityClassCount = 2;

// Where a booking has got (docs/stations.md, "Private-port bookings"). A quote, the terms a company
// reads, and a pending request, its Book command in flight, are not saved: a booking is Accepted once
// recorded, a Visit from the step its ship asks for a berth in its arrival window, and Closed with its
// outcome.
enum class BookingState
{
	Accepted,
	Visit,
	Closed
};

inline constexpr std::size_t kBookingStateCount = 3;

// Why a booking closed; None while it is open.
enum class BookingOutcome
{
	None,
	// Its service hours charged, or its ship left once docked.
	Served,
	Cancelled,
	// Its ship asked for no berth there in its arrival window.
	Missed,
	// The docks refused its ship for their own reasons, control, frame or fit, or lost its place.
	Refused,
	// Its ship waited past its queue window without a berth.
	TimedOut,
	// The station could not serve it: its life support had no connection free for the ship. All it
	// took is refunded and the breach reported.
	Breached
};

inline constexpr std::size_t kBookingOutcomeCount = 7;

// A ship's booking at a private venue (L04, D-158), on the ship, kept closed until its next: admission,
// a price and a priority class, not a berth or a time. The services are docking, with the venue's
// life support connected in the berth fee where it offers any. Its price was fixed as it was
// accepted, whatever the owner changes after (D-041): the docking fee of the ship's fee class with the
// priority class's premium, taken as it docks, and each service hour's berth fee, perHour, life
// support included, taken as each hour of its stay ends; cap, the most it may take, docking and every
// service hour, was taken from its company's account as it was accepted and is held until it closes,
// when what it has not taken goes back. Its windows: the last step its ship may ask for a berth at
// (arriveBy), the steps it may then wait queued (queueSteps), counted to queueBy as its visit begins,
// and the hours of berth it pays for (hours), of which served are charged. Whole credits, each at
// least 0.
struct Booking
{
	std::string venueId;
	std::string companyId;
	BookingState state{BookingState::Accepted};
	BookingOutcome outcome{BookingOutcome::None};
	PriorityClass priority{PriorityClass::Standard};
	bool lifeSupport{false};

	// The venue's Terms revision it was accepted at, and the step: its place in the owner's queue
	// among the bookings of its class, a tie going to the lower ship ID.
	std::uint32_t revision{0};
	std::uint64_t accepted{0};
	std::uint64_t arriveBy{0};
	std::uint64_t queueSteps{0};
	std::uint64_t queueBy{0};
	std::uint32_t hours{0};
	std::uint32_t served{0};

	// Whether its ship has docked on this visit, its docking fee taken.
	bool docked{false};
	std::int64_t docking{0};
	std::int64_t perHour{0};
	std::int64_t cap{0};
	std::int64_t taken{0};

	bool operator==(const Booking &) const = default;

	bool Open() const
	{
		return state != BookingState::Closed;
	}

	// What is still held of the cap: nothing once closed.
	std::int64_t Held() const
	{
		return Open() ? cap - taken : 0;
	}
};

// A private venue's booking terms (L04), on its Market once its operator's director first sets them;
// a venue with none has revision 0, the tuning's bookings.priorityBps and denies no one. Its owner's to
// set (D-048 keeps a public venue open to all), for the requests after: a booking accepted earlier
// keeps its price and is still admitted (D-041). The premium of a priority booking, in basis points of
// its standard price, at most the tuning's bookings.maxPriorityBps; and the companies it refuses, by
// ID, each once in name order. Every change raises the revision, so a Book quoted at an older one is
// refused StaleRevision.
struct Terms
{
	std::uint32_t revision{0};
	int priorityBps{0};
	std::vector<std::string> denied;

	bool operator==(const Terms &) const = default;
};

enum class PortPhase
{
	// Its goods being delivered, into its market's Stock at the venues they were delivered at.
	Gathering,
	// Its goods consumed, worked from the step begun.
	Working,
	Built
};

inline constexpr std::size_t kPortPhaseCount = 3;

// A port site's construction (L05, D-159), on the site's market from the step a company starts it;
// none while the site is open. Gathering, the market's Stock holds the goods delivered to it; abandoned
// or past its deadline, both are taken off and the site is open again. The company holding the site;
// the step it started at and the step it must be built by; the step its work began, 0 until it is
// Working; and the credits held for it from the company's account, the port's cost less its
// mobilisation charge, of which the share of its work done is spent, and on a generated system its
// colony's working capital and treasury (L90, L33), none of which is till it is built. Built, it is
// kept, holding nothing: the site's one opportunity used, its station made and operated by the
// company's organisation.
struct Construction
{
	std::string companyId;

	// The company's Corporation as it started, which runs the port once built, its director since gone
	// or not.
	std::string operatorId;
	PortPhase phase{PortPhase::Gathering};
	std::uint64_t started{0};
	std::uint64_t deadline{0};
	std::uint64_t begun{0};
	std::int64_t reserved{0};

	bool operator==(const Construction &) const = default;
};

// A company's sealed bid for a public port's operation (L85): the share of the port's takings, in basis
// points, it would pay the port's region, and the step and global request order it was last accepted
// at.
struct OperatingBid
{
	std::string companyId;

	// The company's Corporation as it bid, which runs the port if the bid wins.
	std::string operatorId;
	int shareBps{0};
	std::uint64_t step{0};
	std::uint64_t order{0};

	bool operator==(const OperatingBid &) const = default;
};

// A region's public port (L85, D-164), on its port site's market from the step the region's port
// project builds it: the region's and public (D-048), whoever runs it. With no companyId its region
// runs it, and its venue's takings go to the region's public account as each day ends; while bidClose
// is set, its operation is tendered, the bids one a company in ID order. Otherwise the company whose
// bid won runs it from the step awarded to termEnd, holding security from its account: the takings go
// to its account as each day ends, and due, shareBps of them, is owed the region as the next one does.
struct Operation
{
	std::uint64_t bidClose{0};
	std::vector<OperatingBid> bids;
	std::string companyId;
	int shareBps{0};
	std::int64_t security{0};
	std::uint64_t awarded{0};
	std::uint64_t termEnd{0};
	std::int64_t due{0};

	bool operator==(const Operation &) const = default;
};

// The ID of the world's one Kind::Clock entity.
inline constexpr std::string_view kRunningClockId = "Running";

// The world's server-running clock (L06, D-160): the whole milliseconds the host has observed its world
// running, never the simulation's steps. Only an administrator's observation advances it, a request
// journalled and replayed as it ran, so it never goes back and a replay never reads a machine's clock;
// startup, recovery, stopping and downtime are not running.
struct RunningClock
{
	std::uint64_t milliseconds{0};

	bool operator==(const RunningClock &) const = default;
};

// What a region's ground holds (L06, D-018), on its entity from the scenario: whether it is frontier,
// a classification no rename or governor changes, with the term of running time, in milliseconds, its
// concession is granted for, published from the world's start (concessions.termHours), 0 for a region
// not on the frontier; and its remaining reserves by item, each once in item order, separate from what
// its employer produces. Authored, past exploitation as depleted reserves; extraction takes from them
// and nothing replenishes them. And the kind of world it is (L33), saved as a generated one's content
// is grown from it before a load has the seed it was drawn from.
struct Deposits
{
	bool frontier{false};
	std::uint64_t termMilliseconds{0};
	std::vector<Lot> reserves{};
	Content::WorldKind kind{Content::WorldKind::Developed};

	bool operator==(const Deposits &) const = default;
};

// A frontier region's exploitation concession (L06, D-030, D-160), on the region's entity from the step
// its first port is built: its ID, issued as a Kind::Concession's, the planet and region, the company
// it was granted to,
// which keeps it whoever operates the port, its scope (the region's reserves' items, in item order),
// the term it was granted for and the running clock at the grant, both in milliseconds of running
// time, and the term still to run. Exclusive while any remains: no other company may exploit the
// region. Spent, the region is open to all, for good: nothing renews or extends it. Its revision
// rises with each change.
struct Concession
{
	std::string id;
	std::string planetId;
	std::string regionId;
	std::string companyId;
	std::vector<std::string> scope;
	std::uint64_t termMilliseconds{0};
	std::uint64_t grantedAt{0};
	std::uint64_t remainingMilliseconds{0};
	std::uint32_t revision{0};

	bool operator==(const Concession &) const = default;

	bool Exclusive() const
	{
		return remainingMilliseconds > 0;
	}
};

enum class ExtractionPhase
{
	// Its equipment being delivered, into its Stock at the venues it was delivered at.
	Gathering,
	// Its equipment consumed: extracting each hour, its upkeep paid each day.
	Working,
	// Its region's reserves gone and its last haul received: it does nothing more and costs nothing.
	Exhausted
};

inline constexpr std::size_t kExtractionPhaseCount = 3;

// A company's extraction project in a frontier region (L06, D-160), its own Kind::Extraction entity:
// the company, the region and the venue serving it whose warehouse its haul goes to. Working, each
// hour the haul in transit is received into the company's Stock at that venue, what is on the surface
// goes into transit, as far as the venue's shuttles have room and its company pays them (Haulage), and
// its reserves give up to extraction.totesPerHour to the surface, but not when idle, for a day whose
// upkeep its company could not pay. What it has taken from the reserves and what the venue
// has received, all told, in totes; and the totes of robots installed to stand in for its workers
// (L87).
struct Extraction
{
	std::string companyId;
	std::string regionId;
	std::string venueId;
	ExtractionPhase phase{ExtractionPhase::Gathering};
	bool idle{false};
	std::vector<Lot> surface{};
	std::vector<Lot> transit{};
	std::uint64_t extracted{0};
	std::uint64_t received{0};
	std::uint64_t robots{0};

	bool operator==(const Extraction &) const = default;
};

enum class ColonyPhase
{
	// Its equipment and life support being delivered, into its Stock at the venues it was delivered at.
	Gathering,
	// Its goods consumed, its founders arrived and its puppet government governing its region.
	Founded,
	// Its people gone after colony.failDays short days in a row (L110): its government dissolved and
	// its region empty and ungoverned, free to claim again. Kept as the record of it.
	Failed,
	// Its claim given up unfounded, abandoned or past its deadline (L110), its region free to claim
	// again. Kept as the record of it.
	Lapsed
};

inline constexpr std::size_t kColonyPhaseCount = 4;

// A company's colony on a frontier region (L87), its own Kind::Colony entity: the company, the region
// and the name its puppet government takes. Gathering, its claim (L110): the credits of its deposit
// held from its company's account and the step it must be founded by, or it lapses. Founded, the
// region's household pantry's unmet needs at the last day's end, so what a day went without is told:
// one not short grows its people (Company::kColonySystem); and the short days in a row to the last
// day's end while in an economy, or once colony.portGraceDays of its founded days (portlessDays) passed
// with none, which fail it at colony.failDays, its own people, its founders as they grew, leaving its
// region; and the days of work done terraforming its world, through the stages of
// colony.terraforming in order (Content::StageDone), only on a generated one (L90).
struct Colony
{
	std::string companyId;
	std::string regionId;
	std::string displayName;
	ColonyPhase phase{ColonyPhase::Gathering};
	std::vector<Unmet> unmet{};
	std::uint64_t terraformedDays{0};
	std::int64_t deposit{0};
	std::uint64_t deadline{0};
	std::uint64_t shortDays{0};
	std::uint64_t portlessDays{0};
	double people{0.0};

	bool operator==(const Colony &) const = default;
};

// A puppet government's control link (L87), on its Organisation: the company whose colony it governs.
// Its region's treasury stays public money, never the company's; its principal is the company's, who
// sets its policies, and it is no homeworld (World::GovernedBy counts none).
struct Puppet
{
	std::string companyId;

	bool operator==(const Puppet &) const = default;
};

// The company that last gained control of a region (L87), by founding, buying or a colony, and the
// step it did, on the region's entity: no company may buy another region on the planet until
// company.expansionCooldownDays have passed since it last gained one there.
struct Acquired
{
	std::string companyId;
	std::uint64_t step{0};

	bool operator==(const Acquired &) const = default;
};

// A company's lobby of the government the AI runs (L14, D-173), on the region's entity: the region
// works at quotaBps until the first day's end at or after endsStep, or one where its people's
// happiness is below company.lobby.resistHappiness, when its quota returns to the normal rate; or until
// a day's end finds a player directing it, when the quota stays theirs to set.
struct Lobbied
{
	std::string companyId;
	int quotaBps{0};
	std::uint64_t endsStep{0};

	bool operator==(const Lobbied &) const = default;
};

enum class ExpeditionPhase
{
	// Its equipment being delivered at its origin venue, into its Stock there.
	Preparing,
	// Its equipment consumed, and its origin gate worked expeditions.workDays from the step it began.
	Building,
	// Cancelled before launch by its sponsor (L88): nothing held, its sites free, and what was
	// delivered that its sponsor has no store for held in its Stock.
	Cancelled,
	// Launched: its carrier in no frame until the running clock reaches its arrival.
	InFlight,
	// Arrived at its target's jump point, its remote gate worked expeditions.commissioningHours of
	// running time.
	Commissioning,
	// Commissioned while its pair is out of service (L10): opened as the outage ends.
	Blocked,
	// Both gates ready: its pair joined as a link between its jump points (Jettison::Transit::Link).
	Open
};

inline constexpr std::size_t kExpeditionPhaseCount = 7;

// A ship's protected return through an open pair (L10, D-163), bought with its crossing in: the ship,
// the pair's gate it returns through, in the system it visits, the credits its company paid to hold the
// return's fare, and the totes of crossing supplies taken from the owner's store for it. Its first
// departure from that system closes it: back through the gate at the fare held, whatever the fare or a
// ban then, or another way, the fare and the supplies given back.
struct PairReturn
{
	std::string shipId;
	std::string gateId;
	std::int64_t fee{0};
	std::uint64_t totes{0};

	bool operator==(const PairReturn &) const = default;
};

// A stargate expedition (L09, D-163), its own Kind::Expedition entity, sponsored by a company or by a
// region's government (L88), the other's ID empty: a pair of gates built at its origin, a jump point
// of the system of the venue its equipment is delivered at, one installed there and the other flown to
// a jump point of its target system, and joined as one lane once both are ready. The credits still
// held from its sponsor's account for its services and contingency, and a government's tenders for
// its equipment, released at launch; the step its origin gate's work began; the step its preparation
// pauses at unless launched (L88), until its sponsor extends it; and the terms frozen at
// launch: the light years flown, the FTL multiple and pacing, the convention they were reckoned by
// (kFlightConvention), the running clock at launch and as it arrived, both in milliseconds, and the
// running milliseconds its flight and commissioning take. In flight and commissioning, the entity is
// its carrier, with a Transform and an InFrame: none in flight, the target's once it has arrived,
// until its pair opens.
struct Expedition
{
	std::string companyId;
	std::string regionId;
	std::string venueId;
	std::string jumpPoint;
	std::string targetSystemId;
	std::string targetJumpPoint;
	ExpeditionPhase phase{ExpeditionPhase::Preparing};
	std::int64_t reserved{0};
	std::uint64_t begun{0};
	std::uint64_t deadline{0};
	double lightYears{0.0};
	double ftlMultiple{0.0};
	double pacing{0.0};
	std::uint32_t convention{0};
	std::uint64_t launchedAt{0};
	std::uint64_t flightMilliseconds{0};
	std::uint64_t commissioningMilliseconds{0};
	std::uint64_t arrivedAt{0};

	// Its owner's policy for the pair (L10): the companies refused at both gates, by ID in name order,
	// each once; the running clock's count it is out of service until, 0 for none; and the protected
	// returns its crossings have bought, by ship ID in name order.
	std::vector<std::string> banned{};
	std::uint64_t outageUntil{0};
	std::vector<PairReturn> returns{};

	bool operator==(const Expedition &) const = default;
};

// The convention an expedition's flight is reckoned by: its running milliseconds are its light years
// at the FTL multiple, in hours of the fiction (a light year a Julian year at light speed), over its
// pacing. Raised with any change to that reckoning, so a launch keeps the one it was quoted by.
inline constexpr std::uint32_t kFlightConvention = 1;

// A booking's price at a venue's fees and terms (World::PriceOf).
struct BookingPrice
{
	std::int64_t docking{0};
	std::int64_t perHour{0};
	std::int64_t cap{0};
};

// The price of a booking for a ship of the pad class with so many occupants: the class's docking fee
// and, for each of the hours, its hourly berth fee with each occupant's where the booking includes
// life support; a priority booking adds the premium, rounded up, to its docking fee. None for a class
// the fees post nothing for, or a price past the ledger's credits.
std::optional<BookingPrice> PriceOf(
    const Fees &fees, int priorityBps, std::string_view padClass, std::int64_t occupants,
    bool lifeSupport, std::uint32_t hours, PriorityClass priority);

// A journey's thrust when its engines thrust to the midpoint, in basis points of its cruise's time.
inline constexpr std::uint32_t kFullThrustBps = 10000;

// A ship's standing trade policy (D-097), which its owner sets: whether its job runs, the whole credits
// a trade's estimate must be above and a sale must recover beyond its lot's cost and charges, and the
// whole credits below that the owner allows a lot to sell for, each at least 0; the thrust every
// leg flies (D-107), at most kFullThrustBps, 0 for the job to choose one with each trade; whether
// the job bids on tenders and works the contracts it wins (D-101); the least a trade's estimate
// must make of what its lot costs, in basis points (D-135); and the whole credits of influence it may
// pay on each bid, at least 0, none by default (L02). Whether it is one of the world's own traders, set
// as it is set from whether its owner is the world's (Principal's npc): its job is held back by
// autopilot.world's handicap rather than a player's, autopilot.players' (L76). Whether its job may
// fly to a market it knows little of when it has long found no trade (L46). And the content's script
// that ranks its trades (Content::PolicyScripts, L39), by its name, empty for none.
struct Policy
{
	bool enabled{false};
	std::int64_t targetProfit{0};
	std::int64_t lossAllowance{0};
	std::uint32_t thrustBps{0};
	bool contracts{false};
	std::uint32_t leastMarginBps{0};
	std::int64_t influence{0};
	bool worldTrader{false};
	bool scouting{false};
	std::string script{};

	bool operator==(const Policy &) const = default;
};

// A stop of a standing route: at the venue, a good bought until so many totes of it are aboard, at no
// more than the price, or all of it aboard sold at no less, its totes then 0. The price is a
// Core::Decimal's raw microcredits per the item's unit, above 0.
struct RouteStop
{
	std::string venueId;
	std::string itemId;
	Side side{Side::Buy};
	std::uint64_t totes{0};
	std::int64_t price{0};

	bool operator==(const RouteStop &) const = default;
};

// A route is short enough to be set and read at a glance: four stations, each selling and buying.
inline constexpr std::size_t kMostRouteStops = 8;

// A ship's standing route (L46, docs/policies.md, "Standing routes"), none for a ship without one: the
// stops its job flies round and round, while its policy is enabled, in place of trades of its own; the
// index of the one it makes for or is at; and how many in a row it has traded nothing at.
struct StandingRoute
{
	std::vector<RouteStop> stops;
	std::uint32_t next{0};
	std::uint32_t idle{0};

	bool operator==(const StandingRoute &) const = default;
};

// A market a company's ship set out to scout, and the step it did.
struct ScoutedVenue
{
	std::string venueId;
	std::uint64_t step{0};

	bool operator==(const ScoutedVenue &) const = default;
};

// The markets a company's ships have scouted in the last autopilot.scouting.againDays (L46), on its
// Company, by venue ID, each once: no other of them scouts one till then. None for a company with none.
struct Scouted
{
	std::vector<ScoutedVenue> venues;

	bool operator==(const Scouted &) const = default;
};

// Why a player's region's development policy last left one of its head project's inputs untendered.
enum class DevelopmentWait
{
	None,
	// Its tender would take its live tenders' budgets past the policy's limit.
	SpendingLimit,
	// Its public account cannot fund it.
	InsufficientFunds
};

inline constexpr std::size_t kDevelopmentWaitCount = 3;

// A player's region's standing development policy (D-110), none before its governor's director first
// sets one: whether the AI issuer tenders its head project's inputs as for an AI-run region, while its
// live tenders' budgets together stay within the limit, whole credits at least 0; and why it last
// waited, kept until an input is tendered.
struct Development
{
	bool tender{false};
	std::int64_t limit{0};
	DevelopmentWait wait{DevelopmentWait::None};

	bool operator==(const Development &) const = default;
};

// Where a ship's job has got (docs/policies.md, "The job's phases").
enum class Phase
{
	// Choosing a trade from its owner's reports: a source and a destination, or with a lot aboard a
	// destination for it.
	Choosing,
	ToSource,
	Buying,
	ToDestination,
	Selling,
	Blocked,
	// Flying with no lot to its destination: its standing route's next stop, or a market it scouts
	// (L46).
	ToStop,
	Scouting
};

inline constexpr std::size_t kPhaseCount = 8;

enum class Blockage
{
	None,
	// No known trade estimates above the target, or none for the lot aboard clears its floor.
	NoTrade,
	// A journey of the job's failed, its ship left where it is with its cargo.
	JourneyFailed,
	// A command of the job's was refused: a journey or goods its company could not pay for, or goods it
	// could not move.
	Refused,
	// What stops a ship on a standing route (L46): no way to a station of it, which is gone, has no pad
	// for the ship, refuses it or is past a gate it may not take; something aboard contraband there;
	// and a next leg its fuel, its air or its company's account is short of.
	NoWay,
	Contraband,
	NoFuel,
	NoAir,
	NoFunds,
	// The policy's script (L39) failed on some of the trades it was asked about and chose none of the
	// rest.
	ScriptFailed
};

inline constexpr std::size_t kBlockageCount = 10;

// A ship's standing job, beside its Policy: what it trades, from where to where, and the lot it
// carries, its totes, what they cost (their fills' credits, fees included), the charges attributed to
// them and the allowance the lot has spent, each whole credits, all 0 with no lot. A blocked job keeps
// its lot and reconsiders at its retry step.
struct Job
{
	Phase phase{Phase::Choosing};
	std::string itemId;
	std::string sourceId;
	std::string destinationId;
	std::uint64_t totes{0};
	std::int64_t cost{0};
	std::int64_t charges{0};
	std::int64_t allowanceSpent{0};

	// Stuck with the lot for autopilot.cutLossHours, so it sells for what it will fetch (L76); false
	// with no lot.
	bool cutLosses{false};

	// What its trade was estimated to make after charges when it was chosen, whole credits; 0 before.
	std::int64_t estimate{0};
	Blockage blockage{Blockage::None};

	// The step it first blocked at, of this blockage, and the step it reconsiders at.
	std::uint64_t blockedSince{0};
	std::uint64_t retry{0};

	// What its ship has drawn of its own life support while the lot is aboard and its job has not yet
	// charged to the lot (D-100), each finite and at least 0: oxygen in kilograms, cartridges in
	// occupant-days.
	double oxygenKilograms{0.0};
	double cartridgeDays{0.0};

	// The thrust its trade was chosen at, which its legs fly, above 0 and at most kFullThrustBps; and
	// the fuel its ship's journeys have burned while the lot is aboard and its job has not yet charged
	// to the lot (W21), in kilograms, each finite and at least 0.
	std::uint32_t thrustBps{kFullThrustBps};
	double reactionMassKilograms{0.0};
	double pelletKilograms{0.0};

	// A contract's tender (W12): bid on, or awarded to its company, its totes bought at the source and
	// delivered at the destination, its venue; empty for a trade.
	std::string tenderId{};

	// The step before which it decides nothing, as a player stops to think after docking and before
	// choosing again (L76, D-129).
	std::uint64_t waitUntil{0};

	bool operator==(const Job &) const = default;
};

// The part of a whole for n of all t, rounded up; the whole for all of them.
std::int64_t Share(std::int64_t whole, std::uint64_t n, std::uint64_t t);

// The share of the one at that index of a whole split evenly among count, the remainder to the first;
// 0 for no one.
std::int64_t ShareOf(std::int64_t whole, std::size_t count, std::size_t at);

// Totes of the item leaving the job's lot other than by a sale, seized or opened for its ship's
// magazine, as a sale's do, with their shares of its cost and charges; a job left with no lot
// chooses again. None for a job whose lot is of another item.
void LeaveLot(Job &job, std::string_view itemId, std::uint64_t totes);

// The job's lot cut to the sealed totes of its item the cargo holds, those gone leaving it as LeaveLot
// has them, the hold's spare totes of the item, beyond the lot, the first to go: what an unload by
// hand, a delivery or a tote opened for the ship's own use took. Between a job's decisions, since a
// sale or seizure loads back what it does not sell before its job is read again.
void ReconcileLot(Job &job, const Cargo &cargo);

// The last price a company paid for an item, a Core::Decimal's raw microcredits per the item's unit,
// above 0.
struct PaidPrice
{
	std::string itemId;
	std::int64_t price{0};

	bool operator==(const PaidPrice &) const = default;
};

// A company's, on its Company, by item in name order, each once: set as its buys fill, the price the
// life support its ships draw in transit is charged to a lot at (D-100). An item it never bought has
// none.
struct Paid
{
	std::vector<PaidPrice> prices;

	bool operator==(const Paid &) const = default;
};

// Why a Stock or a Cargo breaks the rules above, for a load to refuse: none when it keeps them.
std::optional<std::string> Broken(const Stock &stock);

// The holding of the item at the venue among holdings in KeyOf order, a stock's or a snapshot's, or
// null for none.
const Holding *Find(
    std::span<const Holding> holdings, std::string_view venueId, std::string_view itemId);

std::optional<std::string> Broken(const Cargo &cargo);

// How much of the item is aboard, in its unit: its opened tote's, and its whole totes' of perTote each.
double Aboard(const Cargo &cargo, std::string_view itemId, double perTote);

std::optional<std::string> Broken(const Order &order);

std::optional<std::string> Broken(const Systems &systems);

std::optional<std::string> Broken(const Region &region);

std::optional<std::string> Broken(const GateFare &fare);

std::optional<std::string> Broken(const Damage &damage);

std::optional<std::string> Broken(const Production &production);

std::optional<std::string> Broken(const Pantry &pantry);

std::optional<std::string> Broken(const LifeSupport &lifeSupport);

std::optional<std::string> Broken(const Fuel &fuel);

std::optional<std::string> Broken(const Journey &journey);

std::optional<std::string> Broken(const Sales &sales);

std::optional<std::string> Broken(const Reports &reports);

// Bought reports out of venue order or held twice, one that is not of source Bought or breaks what a
// report must. Whether a venue is held, and the step one was bought at, are checked where they are
// known.
std::optional<std::string> Broken(const BoughtReports &bought);

std::optional<std::string> Broken(const Fees &fees);

// The venue's fees for the fee class; null for a class it posts none for.
const ClassFees *Find(const Fees &fees, std::string_view padClass);

std::optional<std::string> Broken(const Arrears &arrears);

std::optional<std::string> Broken(const Booking &booking);

std::optional<std::string> Broken(const Terms &terms);

std::optional<std::string> Broken(const Construction &construction);

std::optional<std::string> Broken(const Operation &operation);

std::optional<std::string> Broken(const Deposits &deposits);

std::optional<std::string> Broken(const Concession &concession);

std::optional<std::string> Broken(const Extraction &extraction);

std::optional<std::string> Broken(const Colony &colony);

std::optional<std::string> Broken(const Expedition &expedition);

std::optional<std::string> Broken(const Debts &debts);

std::optional<std::string> Broken(const Fines &fines);

std::optional<std::string> Broken(const Borrowing &borrowing);

std::optional<std::string> Broken(const Paid &paid);

std::optional<std::string> Broken(const Development &development);

// The company's last price for the item, or null for an item it never bought.
const PaidPrice *Find(const Paid &paid, std::string_view itemId);

std::optional<std::string> Broken(const Policy &policy);

std::optional<std::string> Broken(const StandingRoute &route);

std::optional<std::string> Broken(const Scouted &scouted);

std::optional<std::string> Broken(const Knowledge &knowledge);

// The region's rank of the skill, null for one it does not know.
const SkillRank *Find(const Knowledge &knowledge, std::string_view skillId);

// The rank the region knows the skill at, 0 for one it does not know.
int RankOf(const Knowledge &knowledge, std::string_view skillId);

std::optional<std::string> Broken(const Facilities &facilities);

// Whether a facility of the kind is there and operational.
bool Operational(const Facilities &facilities, Content::FacilityKind kind);

std::optional<std::string> Broken(const Grid &grid);
std::optional<std::string> Broken(const Compute &compute);

std::optional<std::string> Broken(const Project &project);

std::optional<std::string> Broken(const Tender &tender);

std::optional<std::string> Broken(const Freight &freight);
std::optional<std::string> Broken(const Warrant &warrant);
std::optional<std::string> Broken(const Forward &forward);
std::optional<std::string> Broken(const Auction &auction);
std::optional<std::string> Broken(const Loan &loan);

std::optional<std::string> Broken(const Bid &bid);

std::optional<std::string> Broken(const Job &job);

// Raised (SimWorld::Events) as a company's account is credited or charged, and as its ship docks,
// undocks or fails a journey, for the server's activity log (docs/persistence.md, "The activity log",
// which lists what each `what` is). Not state.
struct Activity
{
	std::string_view what;
	std::string companyId;

	// None for what is the company's and no ship's.
	std::string shipId{};

	// Where it happened, and where it leads for a journey or a lane.
	std::string placeId{};
	std::string toId{};
	std::string itemId{};
	std::uint64_t totes{0};

	// What the company's account gained, below 0 for what it paid.
	std::int64_t credits{0};
	double seconds{0.0};
};

// Raised (SimWorld::Events) as whole totes leave the world: a household's opened into its pantry, a
// project's inputs as its work starts, a hold's opened totes used up for its ship's life support or
// magazine, a hold's taken by raiders, and reaction mass bought straight into a ship's tanks.
// Presentation's, and a ledger's that counts the world's goods; not state.
struct Consumed
{
	std::string itemId;
	std::uint64_t totes{0};

	// The venue they were used at; none for a ship's hold.
	std::string venueId{};
};

// The components and their service's record, with Reflect. Safe to call again.
void RegisterTypes();
} // namespace Manifest::World
