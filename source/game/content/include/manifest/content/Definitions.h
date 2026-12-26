#pragma once

#include <entt/entt.hpp>
#include <glm/vec3.hpp>

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <jettison/serialise/Migration.h>
#include <jettison/transit/Profile.h>
#include <manifest/space/Cruise.h>

#include <manifest/config/SimulationConfig.h>
#include <manifest/effects/EffectTypes.h>

namespace Jettison::Sim
{
class DefinitionRegistry;
}

namespace Manifest::Content
{
// The definitions Manifest loads through Jettison's DefinitionRegistry, one versioned file each,
// the schema docs/content.md describes. Ages, categories, items and skills are the configuration
// records themselves (manifest/config/SimulationConfig.h); the types below are those only content has.
// Each field is read under its authored YAML key, so a key is the one a file and a patch name.

struct NamePoolDefinition
{
	std::string pool;

	// In draw order.
	std::vector<std::string> names;
};

// Selections are mappings, not bare IDs, so that a patch can merge into them by ID
// (!merge=itemId).
struct AgeSelection
{
	std::string ageId;
};

struct ItemSelection
{
	std::string itemId;
};

struct SkillSelection
{
	std::string skillId;
};

// A skill at a rank: what a region knows, or a project requires of it.
struct SkillRank
{
	std::string skillId;
	int rank{1};
};

struct HullSelection
{
	std::string hullId;
};

struct DriveSelection
{
	std::string driveId;
};

// A drive's emergency override (W22b; docs/ships-plan.md, "The emergency override"): the fine for a
// journey, in whole credits, shared by the spheres either end lies in and raised where health is low
// (HealthFine), and the health and happiness each region on a body whose sphere it is loses. One fine
// whatever the ship, so it is small change to a great one's owner.
struct OverrideDefinition
{
	std::int64_t fineCredits{0};
	double health{0.0};
	double happiness{0.0};
};

// A cruise limited by acceleration (D-090): the profile of a hull that carries people, its occupants
// given or left out, and of one whose occupants are 0.
struct CruiseModel
{
	Jettison::Transit::MotionProfile manned;
	Jettison::Transit::MotionProfile unmanned;
};

// A game mode has no ID field: it is named by its file. Each list is in the order the game uses,
// which the registry's sorted names would not give. A mode with no cruise keeps each hull's drive as
// authored, the time-compressed power law (D-088); one with a cruise gives each drive its profile.
// Its hulls and drives are the ones a game of it shows a player, every other one kept out of its
// lists; a selected hull's drive is selected too.
struct GameModeDefinition
{
	std::vector<AgeSelection> ages;
	std::vector<ItemSelection> items;
	std::vector<SkillSelection> skills;
	std::vector<HullSelection> hulls;
	std::vector<DriveSelection> drives;
	std::optional<CruiseModel> cruise;
};

// Whole totes of an item (D-087), the least of it that moves.
struct ItemTotes
{
	std::string itemId;
	std::uint64_t totes{0};
};

// A region's wage tax (D-098, D-120), in basis points of the wages paid: every region's rate as the
// world starts, the bounds its governor sets it within, minBps to initialBps to maxBps, at most
// 10,000, and how an AI governor steers its own as each day ends: up by stepBps while its treasury
// holds less than its commitments, reservePerPerson credits for each of its people, and down by it
// while the treasury holds more than surplusBps of them, at least 10,000.
struct WageTaxTuning
{
	int initialBps{0};
	int minBps{0};
	int maxBps{0};
	int stepBps{0};
	double reservePerPerson{0.0};
	int surplusBps{0};
};

// A region's basic income (D-145), in credits for each thousand of its people a day: the most its
// governor may pay, and how an AI governor steers its own as each day ends: up by step while its people
// work at less than needBelow of their full rate, down by it while at more than enoughAbove, and never
// more than its treasury could pay for reserveDays.
struct BasicIncomeTuning
{
	std::int64_t most{0};
	std::int64_t step{0};
	double needBelow{0.0};
	double enoughAbove{0.0};
	double reserveDays{0.0};
};

// A region's minimum wage (D-178), in basis points of the normal one: the most any governor may set,
// and how one no player directs steers its own as each day ends: up by stepBps while its people's
// happiness is below happinessBelow and their employer's gains of late (World::Production) are at
// least raiseGainsBps of the wages it paid, down by it while they are at most lowerGainsBps.
struct MinimumWageTuning
{
	int mostBps{0};
	int stepBps{0};
	double happinessBelow{0.0};
	int raiseGainsBps{0};
	int lowerGainsBps{0};
};

// When a region's workers strike (D-178), judged as each day ends: their employer's gains of late, its
// sales less its inputs (World::Production), at least gainsBps of the wages it paid, and their
// happiness below happinessBelow. They stop work, unpaid, for days, win raiseBps more of the normal
// wage, to mostBps at most, and call no other for restDays after, nor in a world's first restDays.
struct StrikeTuning
{
	int gainsBps{0};
	double happinessBelow{0.0};
	std::uint64_t days{0};
	std::uint64_t restDays{0};
	int raiseBps{0};
	int mostBps{0};
};

// The balance inputs (data/tuning/balance.yaml), named by its file, held to their ranges
// (docs/content.md, "Tuning").
struct EconomyTuning
{
	double intervalSeconds{0.0};
	WageTaxTuning wageTax;
	BasicIncomeTuning basicIncome;
	MinimumWageTuning minimumWage;
	StrikeTuning strikes;
};

struct NeedDefinition
{
	std::string needId;
	double weight{0.0};

	// The points of health a region goes without while it has none of it (D-141).
	double healthLost{0.0};
	double perThousandPerDay{0.0};
	std::optional<Core::TradeUnit> unit;

	// Each in the need's unit; none while the need's item is open.
	std::vector<ItemSelection> items;
};

struct CategorySelection
{
	std::string categoryId;
};

// The optional goods of some categories (D-102): bought at up to premium over their native price,
// demandShare of their authored demand.
struct DemandBucket
{
	std::string bucketId;
	double premium{0.0};
	double demandShare{0.0};
	std::vector<CategorySelection> categories;
};

struct ConditionTuning
{
	double initial{0.0};

	// The share of the way to the level its supplies keep it at (Trade::Updated) each moves in an hour,
	// for health, and its happiness for happiness.
	double healthPerHour{0.0};
	double happinessPerHour{0.0};

	// The share of its full rate a region works at with its health at 0, and with its happiness at 0.
	double healthWorkFloor{0.0};
	double happinessWorkFloor{0.0};
};

// A class of every region's people by income (L80): its shares of the people, of the wages and of the
// households' starting funds, each class list's summing to 1.
struct PopulationClass
{
	std::string classId;
	double people{0.0};
	double income{0.0};
	double wealth{0.0};
};

// What makes a region's people happy (L80), in points of 100, with the ranks' happinessPerRank.
struct HappinessTuning
{
	// The share of its funds a class will spend on optional goods in a day, and the days of it it saves
	// at most toward a tote dearer than a day's; the days what it owns of them wears out over, and
	// those a new thing pleases for.
	double spendPerDay{0.0};
	double saveDays{0.0};
	double wearDays{0.0};
	double newDays{0.0};

	// For owning all it would, for having bought all it would lately, and for every item of the
	// variety's need on sale.
	double possessions{0.0};
	double somethingNew{0.0};
	double variety{0.0};
	std::string varietyNeedId;
};

// A region's employer's production (W04): each market row it makes is worked in batches of whole totes,
// each about batchSeconds of the row's rate, whose gross wage bill is wageShare of the output's value
// at its base price, reserved as the batch starts.
struct ProductionTuning
{
	double batchSeconds{0.0};
	double wageShare{0.0};

	// Its share for a batch of a recipe, of the value it adds to its inputs (L50).
	double recipeWageShare{0.0};

	// The batches of a good an employer may hold unsold before it makes no more of it (D-144).
	std::uint64_t unsoldBatches{0};
};

struct LifeSupportTuning
{
	double oxygenKilogramsPerOccupantDay{0.0};
	double cartridgeOccupantDays{0.0};

	// The goods a ship's tanks are refilled with, by the kilogram, and its scrubber's cartridges, by
	// the piece (D-094).
	std::string oxygenItemId;
	std::string cartridgeItemId;

	// A tank exchange (L07): the seconds it keeps the ship docked, and its fee in whole credits, paid
	// to the venue.
	double exchangeSeconds{0.0};
	std::int64_t exchangeFee{0};

	// The share of a ship's oxygen and scrubbing its algae recycler supplies, at each tier from the
	// first (D-202).
	std::vector<double> recyclerShares;
};

// What every drive's fuel shares (D-108): the mass of its tanks for each tonne of reaction mass they
// hold, and of each occupant with their effects, in kilograms.
struct FuelTuning
{
	double tankTonnesPerTonne{0.0};
	double occupantKilograms{0.0};

	// The reaction mass a ship refuels with, by the kilogram; its pellets are its drive's.
	std::string reactionMassItemId{};

	// The thrusts a policy choosing its burn prices each trade at, in basis points, each above 0 and at
	// most full; and the seconds it allows each leg beside its cruise, for leaving and docking.
	std::vector<std::uint32_t> thrustSharesBps{};
	double legAllowanceSeconds{0.0};

	// The share of its magazine below which a refuel fills it to the brim, opening a tote for the last
	// of it; above it only whole totes that fit are bought. In [0, 1].
	double magazineFillShare{0.0};
};

// How a ship on a standing policy is held back where a player would stop to think (D-129): what its job
// waits, in hours, each at least 0, after its ship docks, after it sells or delivers before it chooses
// again, and from a tender's publication before it bids on it; and the share of the totes a trade would
// make the most with that it buys, above 0 and at most 1, rounded up.
struct HandicapTuning
{
	double dockedHours{0.0};
	double choosingHours{0.0};
	double biddingHours{0.0};
	double lotShare{0.0};
};

// When a ship whose policy scouts flies to a market it knows little of (L46), each above 0: the hours
// its job has found no trade; the age in hours its owner's report of a market is old at; the most days
// away one may be; the days, more than that, a market a company has scouted is left alone; and the most
// the trip there and back may cost, a share of the company's account and at most 1.
struct ScoutingTuning
{
	double idleHours{0.0};
	double oldReportHours{0.0};
	double mostDays{0.0};
	double againDays{0.0};
	double costShare{0.0};
};

// How a ship on a standing policy falls short of a diligent player (L76, D-129).
struct AutopilotTuning
{
	// The share of the best trade's earnings an hour that is good enough, above 0 and at most 1: it
	// takes any such trade, and at 1 only the best.
	double goodTradeShare{0.0};

	// The most ships on policies making for one good at one venue at once, above 0, where the venue
	// does not set its own.
	std::uint32_t haulersPerGood{0};

	// The hours a job stays blocked with a lot before it sells for what the lot will fetch, above 0.
	double cutLossHours{0.0};

	// How much of what ships lately bought it expects to reach the venues wanting it before its own lot
	// does, at least 0: at 1 all of it, at 0 none.
	double volumeWeight{0.0};

	// What a trade is wanted to make as a share of what its lot costs, each above 0, the best first: it
	// takes one making the first, else the next, else any the policy's own least margin allows.
	std::vector<double> margins{};

	// The handicap of a player's ship on a standing policy, and the lighter one of the world's own
	// traders (World::Policy's worldTrader), which keep the world fed (L76).
	HandicapTuning players{};
	HandicapTuning world{};

	// The hours a ship on a standing route waits after a round of it with nothing traded, above 0.
	double routeIdleHours{0.0};
	ScoutingTuning scouting{};
};

// A hull's oxygen bank as designed: its tanks' type (data/ships/oxygen-tanks.yaml) and its endurance,
// the days of oxygen it carries for its occupants.
struct OxygenBank
{
	std::string tankId;
	double endurance{0.0};
};


// A class of hull, as data/ships/hulls.yaml defines it: the stats every ship of it starts with,
// the systems it has a slot for, and its life support.
//
// The base is the hull that has bought none of the tree: what a long-haul trader is
// worth before the player spends a single tier on it. The ship systems of
// data/skill-tree/spaceship.yaml then improve these numbers a tier at a time, and the
// catalogue says by how much.
struct ShipClassSpec
{
	std::string hullId; // "HullTraderLongHaul", the id a ship's hullId names
	std::string className;
	std::string description;

	std::map<Core::EffectStat, double> baseStats;

	// The effects the hull has a slot for, by effect id. A hull with no slot for an
	// effect refuses the system: a salvage rig cannot be fitted to a hull that has no
	// rig frame, and the shipyard tree is where the hulls with more slots come from.
	std::vector<std::string> fitableEffects;

	// Empty where the design has not selected the value (data/ships/hulls.yaml).
	std::optional<int> occupants;

	// The operating oxygen bank it is built with (D-050, L07), by its tank type and the days of oxygen
	// it carries for its occupants; and the bank as installed, each tank's capacity in kilograms, which
	// content makes from it (Content::TanksOf), not authored.
	std::optional<OxygenBank> oxygenBank;
	std::optional<std::vector<double>> oxygenTanks;

	// One of those tanks' dry mass, content's from its type; a tank Life Support adds weighs it, the
	// hull's own being in its mass.
	double oxygenTankMass{0.0};
	std::optional<int> scrubberCartridges;

	// The pellets its drive's magazine holds, in kilograms (D-108), apart from the hold.
	std::optional<double> pelletMagazine;

	// The Manifest.Drive it flies, by driveId (D-108).
	std::string driveId;

	// In kilograms, as it flies: a ship of a hull with none cannot be spawned.
	std::optional<double> mass;

	// Its list price in whole credits (D-208), what a station with a dry dock sells it for at the
	// tuning's own share (Company::HullPrice). A hull with none is not for sale.
	std::optional<std::int64_t> price;
};

// A type of oxygen tank, which a hull's bank names (D-050, L07; data/ships/oxygen-tanks.yaml): the
// oxygen it holds full and its dry mass, in kilograms, and its packed volume, in cubic metres, outside
// the trade hold. The hulls built with it count its dry mass in their own.
struct OxygenTankDefinition
{
	std::string tankId;
	double oxygen{0.0};
	double dryMass{0.0};
	double packedVolume{0.0};
};

// A drive class, which a hull names (D-108; docs/ships-plan.md, "Drives past the torch"): its reaction
// mass by the rocket equation to first order at its exhaust speed, in km/s, none for a drive with no
// exhaust speed, whose pellets are their own reaction mass (the pulse drive's); its pellets, an item
// traded by the kilogram or by the unit, in milligrams for each tonne aboard and each km/s of speed
// change, times the acceleration in g to the curve's power above 1 g; the metres from a station within
// which it may not thrust, and the height above a populated body's surface, where it has one (the
// pulse drive's; docs/ships-plan.md, "The radius about populated bodies"); and its own cruise in a mode
// that has one, in place of the mode's.
struct DriveDefinition
{
	std::string driveId;
	std::optional<double> exhaustKms;
	std::string pelletItemId;
	double pelletMilligramsPerTonneKms{0.0};
	int curveExponent{0};
	double exclusionRadius{0.0};
	std::optional<CruiseModel> cruise;
	std::optional<double> bodyExclusionRadius;

	// What lighting it within its radius costs; a drive with none may not.
	std::optional<OverrideDefinition> override;
};

// What an offer is bought for: a company's own ship, or a station by whoever operates it.
enum class OfferTarget
{
	Ship,
	Station
};

// Each enumeration's count, raised with each enumerator added: its registration refuses fewer names
// (Reflect's ExpectCount).
inline constexpr std::size_t kOfferTargetCount = 2;

// What a company may buy (docs/companies.md, "Upgrades"; docs/stations.md, "Station upgrades"), named
// by its offerId: a tier at a time of a Skill node fitted to its target, up to its maxTier, the skill's
// at most. A ship's is paid for in credits, a share to the station's operator (StationTuning) and the
// rest leaving the economy, and a station's in goods, used up.
struct OfferDefinition
{
	std::string offerId;
	std::string skillId;
	std::optional<OfferTarget> target;

	// A tier's price: whole credits for a ship's, goods for a station's.
	std::int64_t cost{0};
	std::vector<ItemTotes> goods{};
	int maxTier{0};
};

// What an AI-run region's decision rights cost (L03, D-147): credits for each of its people for each
// rank its skills have reached on average; the share of that taken off as its happiness falls from 100
// to 0; and what each region a buyer governs already multiplies it by.
struct RegionPriceTuning
{
	double creditsPerPersonRank{0.0};
	double mostUnhappyDiscount{0.0};
	double portfolioGrowth{1.0};

	bool operator==(const RegionPriceTuning &) const = default;
};

// Where a government's corruption trait, 0 to 1, passes into the next band players see (L02, D-157):
// below cleanBelow it is Clean, below lowBelow Low, below moderateBelow Moderate, below highBelow
// High, and from there Rampant; ascending, within [0, 1].
struct CorruptionBandTuning
{
	double cleanBelow{0.0};
	double lowBelow{0.0};
	double moderateBelow{0.0};
	double highBelow{0.0};

	bool operator==(const CorruptionBandTuning &) const = default;
};

// A company's lobby of a government the AI runs to drive its people at a quota (L14, D-173): the
// credits it pays the region's treasury for each person for each day of its term at the most push,
// overwork.maxBps, a lesser push paying its share; the term in whole simulation days; and the
// happiness below which the region's people resist and the lobby ends early.
struct LobbyTuning
{
	double perPersonDay{0.0};
	std::uint32_t termDays{0};
	double resistHappiness{0.0};
};

// A player's trading company as provisioning creates it.
struct CompanyTuning
{
	// Whole credits, in its account.
	std::int64_t startingCredits{0};

	// Whole credits a company pays into a region's public account to found its homeworld there
	// (D-110).
	std::int64_t foundingPrice{0};

	// How far a new player starts from the starter venue's planet as it fills: each stargate away
	// counts as this share of a planet's pads already busy, 0 to 1 (Company::Provision).
	double starterGateShare{0.0};

	RegionPriceTuning regionPrice{};

	// The times a region's price an NPC company holds before it buys one (D-147).
	std::int64_t npcReserveTimes{0};

	// The whole simulation days after a company gains control of a region before it may buy another
	// on the planet (L87).
	std::uint32_t expansionCooldownDays{0};

	// The most ships a company may buy its fleet up to (D-208): one granted counts, and is never
	// refused.
	std::uint32_t mostShips{0};

	LobbyTuning lobby{};
};

// A polity's licence to buy its venues' licensed goods (W22b): what an AI polity grants it for, in
// whole credits.
struct LicenceTuning
{
	std::int64_t feeCredits{0};
};

// The hosted order book (D-083, D-085).
struct MarketTuning
{
	// What a venue takes from each side of a fill, in basis points of its gross, fixed on an order
	// as it is placed.
	int listingFeeBps{0};

	// A resting order's life, in simulation seconds, a whole number of fixed steps; 0 is none.
	double orderLifeSeconds{0.0};

	// The span a market report's volumes are over, in simulation seconds, a whole number of fixed
	// steps above 0 (docs/trading.md, "Market observations").
	double salesWindowSeconds{0.0};

	// How long after it is taken a player with a ship in its star system sees a market's report, and
	// how often one is taken, in simulation seconds, a whole number of fixed steps above 0; and how
	// long after everyone else does, a whole number of those.
	double reportDelaySeconds{0.0};
	double farReportDelaySeconds{0.0};

	// Consignment storage (L16, D-171): a market's warehouse lists at most consignmentMarketTotes of
	// goods in all, at most consignmentCompanyTotes of them one company's, each tote taking
	// consignmentFeePerToteDay whole credits from its owner on each simulation day's last step. A tier
	// of the station's warehousing adds both again (L115).
	std::int64_t consignmentFeePerToteDay{0};
	std::uint64_t consignmentMarketTotes{0};
	std::uint64_t consignmentCompanyTotes{0};

	// A paid price report (L20, D-182): what a company pays the venue for its market as a docked ship
	// reads it, in whole credits, at least 0.
	std::int64_t reportPrice{0};

	// Forward contracts (L21, D-192): each side's margin, in basis points of the price rounded up, 1 to
	// Core::kWholeBps, and the most days ahead one is due, at least 1.
	int forwardMarginBps{0};
	std::uint32_t forwardMostDays{0};

	// Auctions of seized goods (L24, D-193): the whole days one is open past the day it begins, at
	// least 1; the least first bid, in basis points of the goods' base price, 1 to Core::kWholeBps; and
	// how far each bid must pass the last, in basis points of it, 1 to Core::kWholeBps.
	std::uint32_t auctionDays{0};
	int auctionReserveBps{0};
	int auctionRaiseBps{0};

	// The most days a loan against a warehouse receipt runs (L22, D-194), at least 1; its rate is at
	// most charges.maxArrearsRateBps.
	std::uint32_t loanMostDays{0};
};

// What each venue charges ships of one fee class, the smallest pad class a hull fits (FeeClass), as
// the initial state opens it, in whole credits, each at least 0.
struct ClassChargesTuning
{
	// The Dock.BerthClassDefinition, by record name.
	std::string padClass;

	// Paid to the destination as a journey to it starts.
	std::int64_t dockingFee{0};

	// Paid by each ship docked at the venue as each simulation hour ends.
	std::int64_t berthFeePerHour{0};
};

// How an AI operator moves its fees with its station's occupancy, the share of its pads not free
// (D-100), once a day: its level, in basis points of the defaults (10,000 is the defaults), rises by
// stepBps above raiseAboveBps of its pads taken and falls by it below lowerBelowBps, within minLevelBps
// to maxLevelBps.
struct PricingTuning
{
	int raiseAboveBps{0};
	int lowerBelowBps{0};
	int stepBps{0};
	int minLevelBps{0};
	int maxLevelBps{0};
};

// What each venue charges as the initial state opens it (D-097, D-098, D-100), in whole credits, each
// at least 0: its operator's to change.
struct ChargesTuning
{
	// One for each pad class the content defines.
	std::vector<ClassChargesTuning> padClasses;

	// Paid with the hour's berth fee for each occupant of a docked ship connected to the venue's life
	// support (D-047).
	std::int64_t berthFeePerOccupantHour{0};

	// The yearly interest on a ship's arrears to the venue, in basis points, compounded daily.
	int arrearsRateBps{0};

	// The most any venue may charge, the game's usury limit, at most 1,000,000: arrearsRateBps is at
	// most this.
	int maxArrearsRateBps{0};

	// Whole days, at most 36,500, a ship's arrears stand before its venue seizes its cargo for them.
	int seizureGraceDays{0};
	PricingTuning pricing;
};

// What a region repays of the credit companies lend it (L30, D-204).
struct CreditTuning
{
	// The share of its wage tax that goes to its creditors, and while any debt is in default, in basis
	// points: each at most a whole, the second at least the first.
	int repayShareBps{0};
	int defaultShareBps{0};

	// Whole days in 1 to 36,500: a debt no smaller as so many end than it was within them defaults.
	int graceDays{0};

	// What a region owes in all, in credits for each of its people, that gives its largest creditor
	// first claim on its concession, at least 0.
	double claimPerPerson{0.0};

	// How much of what its account holds an NPC company offers its region, in basis points in 0 to a
	// whole.
	int npcShareBps{0};
};

// Each venue's broker (D-084): what its account starts with, and how far apart it quotes.
struct BrokerTuning
{
	// Whole credits.
	std::int64_t treasury{0};

	// Between its bid and its ask, in basis points of the native price, half on each side.
	int spreadBps{0};
};

struct ConcessionTuning
{
	double termHours{0.0};
};

// A frontier extraction project (L06, D-160): the equipment delivered to start it, consumed when all is
// in, the credits its company pays each simulation day it works, and the totes it takes from its
// region's reserves each simulation hour.
struct ExtractionTuning
{
	std::vector<ItemTotes> inputs;
	std::int64_t upkeep{0};
	std::uint64_t totesPerHour{0};

	// Its labour (L87): the workers an hour of it takes from its region's people, each paid
	// wagePerWorkerHour credits for the hour, and the robots, an item, delivered once it works, a tote
	// of which stands in for workersPerRobot of them, unpaid.
	std::uint64_t workers{0};
	std::int64_t wagePerWorkerHour{0};
	std::string robotItem;
	std::uint64_t workersPerRobot{0};
};

// What a station charges for the goods that pass through it (L49, D-220), in basis points of their
// worth at base prices, until its operator posts another rate: handlingBps, from 0 to mostHandlingBps,
// to the ships that load from its warehouse and unload into it; and haulBps, from crewBps to
// mostHaulBps, for the haul between it and the ground it serves, of which crewBps are its crew's wages.
// Its shuttles carry headroom times the totes an hour its market is laid out for, and leastTotesPerHour
// at the least. A region's people and its employer keep pantryHours of each good they use, delivered or
// on its way to them.
struct HaulageTuning
{
	int handlingBps{0};
	int mostHandlingBps{0};
	int crewBps{0};
	int haulBps{0};
	int mostHaulBps{0};
	double headroom{0.0};
	std::uint64_t leastTotesPerHour{0};
	std::uint32_t pantryHours{0};
};

// How much less of a need a person is to have delivered once a stage of terraforming is done, 0 to 1.
struct NeedRelief
{
	std::string needId;
	double share{0.0};
};

// A stage of terraforming a generated world (L90, D-183), worked after those before it: the days of
// work it takes, what each uses, and what the world gives by the share of the stage done: the needs it
// meets itself, and the share more its colony's people grow by.
struct TerraformStage
{
	std::string stageId;
	std::uint64_t days{0};
	std::vector<ItemTotes> inputsPerDay;
	std::vector<NeedRelief> relief;
	double growth{0.0};
};

// What a world can feed its people from (L33, D-105): a developed one near its need in a grain and a
// legume, an undeveloped one short and growing into it by its ranks, a ruined one short for good, some
// of it won back by remediation, and a resource one, a mine or the like, importing its food.
enum class WorldKind
{
	Developed,
	Undeveloped,
	Ruined,
	Resource
};

inline constexpr std::size_t kWorldKindCount = 4;

struct MarketEntry
{
	std::string itemId;

	// One of the venue's regions: its employer makes the production, and its households want the demand
	// of a good no need names as an optional good. Empty for a row that only sets the native price.
	std::string regionId;
	double production{0.0};
	double demand{0.0};

	// The recipe its production works (L50), one making this item alone, its inputs traded at the
	// venue; empty for one made from the land.
	std::string recipeId;

	// Totes (D-087), at most kMaxWarehouseTotes: its broker's at the start.
	std::uint64_t stock{0};
};

// The working capital a company puts into its colony's market as its port is built (L90, D-184), in
// whole credits: its region's employer's, for wages, its households', shared among the classes as a
// region's opening funds are, and the market's broker's.
struct CapitalTuning
{
	std::int64_t employer{0};
	std::int64_t households{0};
	std::int64_t broker{0};

	std::int64_t Total() const
	{
		return employer + households + broker;
	}
};

// A kind of world the frontier generates (L33), any but a developed one: how often, by its weight among
// the others'; the credits a company puts up for its region's treasury beside colony.capital, for the
// public works that raise what it grows; and its market once its port is built (L90): each row as a
// venue's, its region the colony's, so its employer makes the production and its households buy their
// needs there.
struct ColonyWorld
{
	std::optional<WorldKind> kind;
	double weight{0.0};
	std::int64_t treasury{0};
	std::vector<MarketEntry> market;
};

// A company's colony on a frontier region (L87): its equipment, life support and settlers, delivered
// to found it; the people who arrive as it is founded, carried among its inputs as settlerItem (L13);
// the share its people grow by each day their needs are met; and the people a region keeps as its
// employer makes settlerItem for sale (L90): a batch of them that would leave it fewer is not started.
// The stages its world is terraformed by, in order; its market's working capital, and the kinds of
// world it may stand on, each with its market (L33). Its claim (L110): the credits held from its
// company as it starts, returned as it is founded and, less chargeBps of them, as it lapses at
// deadlineDays unfounded or is abandoned; the short days in a row a founded colony fails at, a day
// being short that went without more than shortShare of any one need of it; and the days after its
// founding from which they count with no port built (portGraceDays).
struct ColonyTuning
{
	std::vector<ItemTotes> inputs;
	double founders{0.0};
	std::string settlerItem;
	double growthPerDay{0.0};
	double emigrationFloor{0.0};
	std::vector<TerraformStage> terraforming;
	CapitalTuning capital;
	std::vector<ColonyWorld> worlds;
	std::int64_t deposit{0};
	int chargeBps{0};
	std::uint32_t deadlineDays{0};
	std::uint32_t failDays{0};
	double shortShare{0.0};
	std::uint32_t portGraceDays{0};
};

// A stargate expedition (L09, D-163): the price of its services, of which mobilisationBps is charged
// as it is funded and never refunded, the rest held with contingencyBps of it more until launch; its
// equipment, delivered at its origin, both gates' kits and the carrier; the days its origin gate is
// worked once that is in; its flight, at ftlMultiple times light speed in the fiction, each hour of
// which takes 1 / pacing running hours, to a target at least leastLightYears away; the running hours
// its remote gate is commissioned for; the seconds a ship takes to cross each light year of the pair
// it opens; what each crossing of it consumes (L10), the crossing's totes for each crossingLightYears
// of the pair, rounded up, at least once; and its preparation's terms (L88): the days from funding,
// and from each extension, a preparation not launched pauses at, the premium a government's
// tenders for its equipment are priced at (Trade::Budget), and the credits a government's funding holds
// for its equipment, so it seldom raises its cap.
struct ExpeditionTuning
{
	std::int64_t services{0};
	int mobilisationBps{0};
	int contingencyBps{0};
	std::vector<ItemTotes> inputs;
	std::uint32_t workDays{0};
	double ftlMultiple{0.0};
	double pacing{0.0};
	double leastLightYears{0.0};
	double commissioningHours{0.0};
	double laneSecondsPerLightYear{0.0};
	ItemTotes crossing;
	double crossingLightYears{0.0};
	std::uint32_t deadlineDays{0};
	double priorityPremium{0.0};
	std::int64_t publicEquipment{0};
};

// A moongate pair hauled out to a planet with none (L35, D-169): the credits its company pays for the
// haul, at the dock, and the kit the hauler carries, consumed.
struct MoongateTuning
{
	std::int64_t services{0};
	std::vector<ItemTotes> inputs;
};

// A frontier generated while the world runs (L12, D-167): at the end of every intervalDays, while the
// world has fewer people than peoplePerShip for each ship, a star system is generated edgeLightYears
// beyond the farthest from the galaxy's middle, of one to mostPlanets planets (at most
// kMostFrontierPlanets, lettered b to z), each with a gate site and a frontier region no one lives in,
// whose deposits are each of these, of half its totes to all of them, and whose kind of world is one of
// colony.worlds'. A scenario with an OpenShare has more generated to keep it (L42), mostSystems at most
// (up to kMostFrontierSystems) in one interval, a crowded world's among them.
inline constexpr std::uint32_t kMostFrontierPlanets = 25;
inline constexpr std::uint32_t kMostFrontierSystems = 100;

struct FrontierTuning
{
	double peoplePerShip{0.0};
	std::uint32_t intervalDays{0};
	double edgeLightYears{0.0};
	std::uint32_t mostPlanets{0};
	std::uint32_t mostSystems{0};
	std::vector<ItemTotes> deposits;
};

// Tenders' terms and bounds (D-101). Windows are whole simulation days: those an issuer may set, and
// those an AI issuer sets.
struct ProcurementTuning
{
	double performanceSecurityRate{0.0};
	std::uint32_t minBidDays{0};
	std::uint32_t maxBidDays{0};
	std::uint32_t minDeliveryDays{0};
	std::uint32_t maxDeliveryDays{0};
	std::uint32_t aiBidDays{0};
	std::uint32_t aiDeliveryDays{0};

	// A region's tenders not yet closed, a tender's bids, and the closed tenders a region keeps.
	std::uint32_t maxOpenTenders{0};
	std::uint32_t maxBids{0};
	std::uint32_t keptClosed{0};

	// Days from its close a tender no company was awarded is kept.
	std::uint32_t untakenDays{0};

	// The most a player's tender may offer, in times what the AI issuer would for the same goods
	// (D-147), so a governor cannot empty a treasury into a tender their own company wins.
	std::int64_t mostBudgetTimes{0};

	// A government's corruption trait where its region's scenario gives none, and the most of a bid's
	// total its influence can take off its scored price, both in [0, 1] (L02).
	double corruption{0.0};
	double maxInfluenceShare{0.0};

	// The bands the trait is shown to players in, never the trait itself.
	CorruptionBandTuning corruptionBands{};
};

enum class FacilityKind
{
	Workshop,
	// Power plants, each a power.plants entry (L31a).
	CoalPlant,
	GasPlant,
	SolarFarm,

	// Industry's own, each what some recipe is worked in (L31c).
	Smelter,
	SteelMill,
	ChemicalPlant,
	Refinery,
	PolysiliconPlant,
	ChipFab,
	ElectronicsFactory,
	BatteryFactory,
	TurbineWorks,
	RobotFactory,

	// Compute's own (L31d): what makes it, and what turns it into AI capability.
	ServerFarm,
	AiLab,

	// The later power plants (L31e).
	NuclearPlant,
	WindFarm,
	GridBattery,
	FusionPlant,

	// What restores a ruined world's soil and water (L33).
	Remediation
};

inline constexpr std::size_t kFacilityKindCount = 21;

// A region's public project: its inputs, consumed once when every one is held, then its simulation
// days of work, unlocking its recipe, teaching its skill, building the region's public port on its
// port site (L85) or building it a facility (L31a, L31c), one of the four (D-110).
struct ProjectDefinition
{
	std::string projectId;
	std::vector<SkillRank> requiredSkills;

	// What its region must have operational to work it; none for one worked on the land.
	std::optional<FacilityKind> facility;

	// The least AI capability, 0 to 1, its region must have to work it (L31d).
	double capability{0.0};
	std::vector<ItemTotes> inputs;
	std::uint32_t workDays{0};

	// The urgency its tenders' budgets are priced at by need (D-102): their goods at the venue's price
	// times one and this.
	double priorityPremium{0.0};
	std::string unlocksRecipe;
	std::string teachesSkill;
	bool buildsPort{false};

	// The kind of facility it builds: a power plant or a server farm, another each time it is worked,
	// or any other, once.
	std::optional<FacilityKind> builds;

	// The rank it raises its skill to, from the one below (L79).
	int rank{1};

	// The most budget the AI tenders at once for an input, the rest tendered beside it in as many lots
	// as it takes, so that several small ships can fill it; 0 for one tender for the whole.
	std::int64_t lotCredits{0};
};

struct FacilitySelection
{
	std::optional<FacilityKind> kind;
};

// What a region's rank of a skill gives (L79): the items' production, and what its facilities of the
// kinds make (L31f), a power plant's megawatts or a server farm's compute, rise by outputPerRank of
// what they would be at rank 0 a rank, and the happiness its supplies keep it at by happinessPerRank.
// A project that teaches a skill with facilities and names none is worked at any of them.
struct RankedSkill
{
	std::string skillId;
	std::vector<ItemSelection> items;
	double outputPerRank{0.0};
	double happinessPerRank{0.0};
	std::vector<FacilitySelection> facilities{};
};

// The ranks' upkeep (D-139): each uses its project's inputs again over upkeepDays, less what is
// recycled.
struct RanksTuning
{
	double upkeepDays{0.0};

	// How many days of upkeep how well a rank is kept up is smoothed over; the share of what it gives
	// left with none paid; and how well it must be kept up, 0 to 1, for the next to be built.
	double keptDays{0.0};
	double upkeepFloor{0.0};
	double climbKept{0.0};

	// What an employer pays for upkeep at most, over the ask its broker posts at its target stock.
	double upkeepMarkup{0.0};

	// The share of the recycled items' upkeep got back at each rank of the recycling skill, from 1.
	std::string recyclingSkill;
	std::vector<ItemSelection> recycledItems;
	std::vector<double> recycled;
	std::vector<RankedSkill> skills;
};

// What a ruined region's remediation wins back (L33): the items it makes that much more of, as a share
// of what it made without, once its FacilityKind::Remediation stands.
struct RemediationTuning
{
	double output{0.0};
	std::vector<ItemSelection> items;
};

struct RecipeDefinition
{
	std::string recipeId;
	std::vector<ItemTotes> inputs;
	std::vector<ItemTotes> outputs;

	// What its region must have operational to work it (L31c), none for one worked anywhere; and the
	// power it draws, in times what other industry paying its wages does.
	std::optional<FacilityKind> facility{};
	double drawTimes{1.0};

	// A skill its region must know to work it (L31d), empty for none.
	std::string skillId{};
};

// A step of what a sick planet fines an override (D-136): with its sickest region's health below
// belowHealth, the fine's share there at fineBps, in basis points.
struct HealthFine
{
	double belowHealth{0.0};
	std::int64_t fineBps{0};
};

// What a region's governor may set its fines to (D-154), in basis points of what the tuning fines: from
// nothing to overrideMaxBps, at least the 10,000 every region starts at.
struct FinesTuning
{
	int overrideMaxBps{0};
};

// What a gate's operator may scale its fare to (D-132), in basis points of the lane's toll: from minBps
// to its kind's most, each range holding the 10,000 every gate starts at.
struct GateFareTuning
{
	int minBps{0};
	int stargateMaxBps{0};
	int moongateMaxBps{0};

	// What the regions below a company's gate take of its tolls (D-143), in basis points.
	int tollTaxBps{0};
};

// Raiders (L23, D-195), who may take cargo from a ship on each cruise of a journey: the chance with
// little aboard, raised by a basis point for each creditsPerBps the cargo is worth at base prices, to
// the most; and the least and most share of its totes they take, all in basis points.
struct RaidTuning
{
	int chanceBps{0};
	std::int64_t creditsPerBps{0};
	int mostChanceBps{0};
	int leastShareBps{0};
	int mostShareBps{0};
};

// Cargo insurance (L23, D-195): the share of a loss paid, in basis points; the premium, in basis points
// of the loss to be expected, with the insurer's account at its reserve or above and with it empty, in
// proportion between; and that reserve, in whole credits, which the account starts with.
struct InsuranceTuning
{
	int coverBps{0};
	int loadingBps{0};
	int mostLoadingBps{0};
	std::int64_t reserve{0};
};

// A private venue's bookings (L04, D-158): the windows every booking is given, the hours after its
// acceptance its ship may come in, the hours it may then wait queued and the hours of berth it pays
// for; the premium of a priority booking, in basis points of its standard price, where the venue's
// owner has set none, and the most an owner may set.
struct BookingsTuning
{
	double arrivalHours{0.0};
	double queueHours{0.0};
	std::uint32_t serviceHours{0};
	int priorityBps{0};
	int maxPriorityBps{0};
};

// A public port's operating contract (L85, D-164): the days its operation's tender takes bids, the days
// a winner runs it before it is tendered again, and the performance security the winner holds for it,
// in whole credits.
struct PortOperationTuning
{
	std::uint32_t bidDays{0};
	std::uint32_t termDays{0};
	std::int64_t security{0};
};

// A company's orbital port (L05, D-159): its cost in whole credits, mobilisationBps of it charged as a
// company starts building one, never refunded, the rest held until it is built; the days from that
// start it must be built within; the days it is then worked once its goods are all delivered; and the
// goods, consumed at once as a project's are; and a public port's operation (L85).
struct PortTuning
{
	std::int64_t cost{0};
	int mobilisationBps{0};
	std::uint32_t deadlineDays{0};
	std::uint32_t workDays{0};
	std::vector<ItemTotes> inputs;

	// The days from the world's start an AI-run region leaves its open site to the companies' race
	// before it starts its own public port there (L85).
	std::uint32_t publicAfterDays{0};
	PortOperationTuning operation;
};

// A ship's upgrade bought at a station (L115, D-206): one with refit docks sells it refitDiscountBps
// cheaper, and its operator's share (World::Fees::upgradeShareBps) is of what is left, operatorShareBps
// until they post another: from leastShareBps to mostShareBps, in steps of shareStepBps. One with a dry
// dock sells whole ships by a share of their own (shipShareBps), so bounded and defaulted, and buys one
// back for resaleBps of the list price of its hull and of each tier fitted (D-208), which content holds
// below the least a buyer can have paid.
struct StationTuning
{
	int operatorShareBps{0};
	int leastShareBps{0};
	int mostShareBps{0};
	int shareStepBps{0};
	int refitDiscountBps{0};
	int resaleBps{0};
};

// What a hull's contact costs its owner (D-156): one that closed at safeSpeed metres a second or more
// bills its hull, in credits, creditsPerTonneSpeedSquared for each tonne it weighs and each square
// metre a second its closing speed passes safeSpeed by.
struct DamageTuning
{
	double safeSpeed{0.0};
	std::int64_t creditsPerTonneSpeedSquared{0};
};

// A ship out of air towed to the nearest station (D-209): its fee, that many of its fee class's own
// docking fees as the charges author them; the tug's acceleration, in thousandths of standard gravity;
// and the days of air its fee leaves the ship with. And the share of its magazine and of its tanks that
// fuel brought to a ship docked with less than that in its magazine fills them to (Travel::CallFuel).
struct RescueTuning
{
	std::int64_t dockingFees{0};
	std::uint32_t accelerationMilliG{0};
	double airDays{0.0};
	double fuelShare{0.0};
};

// Customs (L120, D-214): the chance a ship docking with contraband aboard is searched, in basis points,
// hullBps for each doubling of its hull's box past hullCubicMetres and contrabandBps for each of the
// totes of contraband, at most mostBps; the fine, in basis points of what the contraband is worth at
// base prices; and the most a region's people pay for a good banned there, times the going price.
struct CustomsTuning
{
	double hullCubicMetres{0.0};
	int hullBps{0};
	int contrabandBps{0};
	int mostBps{0};
	int fineBps{0};
	double wantedMarkup{0.0};
};

// The companies' social scores (L122, D-215): the one every company starts at, on a scale from 0 to
// most; the share of its way back to the start a score drifts each day, in basis points; the least
// worth of a deal a good mark is made for, in whole credits, and the days between two of a kind; and
// each kind of conduct's points, below 0 for a bad mark.
struct SocialTuning
{
	int start{0};
	int most{0};
	int driftBps{0};
	std::int64_t leastCredits{0};
	std::uint32_t restDays{0};
	int smuggling{0};
	int freightFailed{0};
	int freightDelivered{0};
	int tenderFailed{0};
	int tenderDelivered{0};
	int loanDefaulted{0};
	int loanRepaid{0};
	int override{0};
	int passengersFailed{0};
	int passengersBrought{0};
};

// Passengers who pay a fare (L121, D-218), in a scenario with them. A station has at most mostWaiting
// parties, another coming every hoursBetween hours on average, each waiting waitHours for a ship: of
// one person, two and so on as likely as the weights of sizes, and for a station about the same planet,
// in the same star system or past a gate as likely as the three weights. A person pays farePerPerson
// and farePerHour for each hour the way takes at one g, in whole credits, and nobody goes whose fare is
// past householdBps of their region's households' money. They want to be there dueHours and dueTimes
// the way's own hours after they would have given up waiting, and pay less the later they are, nothing
// lateHours after that. A ship takes no one its air would not last airSpareDays past the way.
struct PassengerTuning
{
	std::uint32_t mostWaiting{0};
	std::uint32_t hoursBetween{0};
	std::uint32_t waitHours{0};
	std::vector<int> sizes;
	int planetWeight{0};
	int systemWeight{0};
	int beyondWeight{0};
	std::int64_t farePerPerson{0};
	std::int64_t farePerHour{0};
	int householdBps{0};
	double dueHours{0.0};
	double dueTimes{0.0};
	std::uint32_t lateHours{0};
	double airSpareDays{0.0};
};

// What driving people past the normal rate does (D-142). A governor's quota goes up to maxBps of it,
// which takes the points of happiness given, and a lower one its share of them. The rest it takes by
// how long it lasts: after wearyDays people are as worn down as their quota wears them, which at maxBps
// takes the points of health given and workLost, a share, of their work; and restDays rest them.
struct OverworkTuning
{
	int maxBps{0};
	double happiness{0.0};
	double health{0.0};
	double workLost{0.0};
	double wearyDays{0.0};
	double restDays{0.0};
};

// What one plant of a kind makes at the most, and the fuel it burns to: none for one that needs none.
struct PowerPlant
{
	std::optional<FacilityKind> kind;
	double megawatts{0.0};
	std::string fuelItem;
	double fuelTotesPerMegawattDay{0.0};

	// Storage (L31e), which makes nothing of its own: what the plants before it, which burn no fuel,
	// make while it is not wanted, up to as much again as they make.
	bool stores{false};
};

// A region's power (D-103, L31a). One with a plant draws watts for each of its people and for each
// credit of a day's normal wages its batches under way pay, and its plants run in this order until that
// is met.
struct PowerTuning
{
	std::vector<PowerPlant> plants;
	double householdWatts{0.0};
	double industryWattsPerCredit{0.0};

	// Its industry's rate of a region's without power, with all it draws and with none of it.
	double poweredWork{1.0};
	double unpoweredWork{1.0};

	// The points of happiness its people lose with none of theirs.
	double happiness{0.0};

	// The share of what its plants can make that it draws from which its governor builds another, and
	// how many days of a plant's fuel count with its goods in which it builds.
	double buildAt{1.0};
	double fuelDays{0.0};
};

// A region's compute (D-103, L31d), made by its server farms, each up to farmCompute exaflops, for its
// AI lab, which wants computePerThousand for each thousand of its people. At work a farm draws
// farmMegawatts and wears the goods out over wearDays; the lab draws labMegawatts.
struct ComputeTuning
{
	double farmCompute{0.0};
	double farmMegawatts{0.0};
	double labMegawatts{0.0};
	double computePerThousand{0.0};
	std::vector<ItemTotes> worn;
	double wearDays{0.0};

	// The days its AI capability, 0 to 1, takes to move most of the way to the share of what its lab
	// wants that it has; and what all of it adds: to the rate its industry works at, and to the work
	// done in a day on a project that teaches a skill, each a share of it without.
	double capabilityDays{0.0};
	double automation{0.0};
	double research{0.0};
};

struct TuningDefinition
{
	EconomyTuning economy;
	std::vector<NeedDefinition> needs;

	// A category is in at most one.
	std::vector<DemandBucket> optionalGoods;
	ConditionTuning condition;
	std::vector<PopulationClass> classes;
	HappinessTuning happiness;
	OverworkTuning overwork;
	PowerTuning power;
	ComputeTuning compute;
	ProductionTuning production;
	LifeSupportTuning lifeSupport;
	FuelTuning fuel;
	AutopilotTuning autopilot;
	CompanyTuning company;
	LicenceTuning licence;

	// Their belowHealth falling and fineBps rising; the last that holds applies.
	std::vector<HealthFine> healthFines;
	FinesTuning fines;
	GateFareTuning gateFares;
	DamageTuning damage;
	RescueTuning rescue;
	SocialTuning social;
	CustomsTuning customs;
	PassengerTuning passengers;
	MarketTuning market;
	ChargesTuning charges;
	CreditTuning credit;
	BookingsTuning bookings;
	RaidTuning raids;
	InsuranceTuning insurance;
	PortTuning ports;
	StationTuning stations;
	BrokerTuning brokers;
	ConcessionTuning concessions;
	ExtractionTuning extraction;
	HaulageTuning haulage;
	ColonyTuning colony;
	ExpeditionTuning expeditions;
	FrontierTuning frontier;
	MoongateTuning moongates;
	ProcurementTuning procurement;
	std::vector<ProjectDefinition> projects;
	RanksTuning ranks;
	RemediationTuning remediation;
	std::vector<RecipeDefinition> recipes;
};

// A scenario: the world a game starts from, named by its file (docs/content.md, "Scenarios"). Every
// list is keyed by its own ID, so a patch merges by it (!merge=regionId); an ID is unique within its
// list and, being save identity, stable. Positions are metres in the system's frame, quantities in the
// item's unit, rates per simulation day.
enum class OrganisationKind
{
	Polity,
	Corporation
};

inline constexpr std::size_t kOrganisationKindCount = 2;

// A star system: a Jettison frame, Sim::FrameId(systemId), its bodies in the Space.StarSystem of that
// name (defs/systems).
struct SystemDefinition
{
	std::string systemId;
	std::string displayName;

	// Where it is in the galaxy, in light years, which its lanes' tolls are reckoned by.
	glm::dvec3 position{0.0};
};

// A pair of gates and the lane between them (L08), travelled both ways: each gate a jump point of that
// name over its planet, no two of a scenario's gates of one name. Stargates join planets of different
// systems; moongates (L35) two of one system, with no transit time of their own
// (ScenarioDefinition::moongateSecondsPerAu).
struct LaneDefinition
{
	std::string laneId;
	std::string fromPlanetId;
	std::string fromGate;
	std::string toPlanetId;
	std::string toGate;
	double transitSeconds{0.0};
};

// A physical body, with no population or account of its own: its regions hold those. Its system's
// body of that name says where it is.
struct PlanetDefinition
{
	std::string planetId;
	std::string systemId;
	std::string displayName;

	// The organisation running its main station, which operates its gates (D-132); none for one with no
	// station.
	std::string gateOperatorId{};
};

// Cultural and technology identity only.
struct CivilisationDefinition
{
	std::string civilisationId;
	std::string displayName;
	std::string ageId;
};

struct OrganisationDefinition
{
	std::string organisationId;
	std::optional<OrganisationKind> kind;
	std::string displayName;

	// The goods a polity bans from the start (L120), each one Bannable.
	std::vector<ItemSelection> bans{};
};

// Seeded explicitly, so that using one never needs the technology it serves.
struct FacilityDefinition
{
	std::string facilityId;
	std::optional<FacilityKind> kind;
	bool operational{false};
};

struct ProjectSelection
{
	std::string projectId;
};

// The one owner of a population and its accounts.
struct RegionDefinition
{
	std::string regionId;
	std::string planetId;
	WorldKind kind{WorldKind::Developed};
	std::string civilisationId;

	// An organisation; empty for one no one governs yet.
	std::string governorId;
	double population{0.0};

	// Whole credits.
	std::int64_t householdFunds{0};
	std::int64_t publicFunds{0};

	// What its employer starts with, to fund its batches' wages.
	std::int64_t employerFunds{0};
	double health{0.0};
	double happiness{0.0};

	// What the region knows.
	std::vector<SkillRank> skills;
	std::vector<FacilityDefinition> facilities;

	// Its public projects, each a tuning project.
	std::vector<ProjectSelection> projects;

	// Its government's corruption trait in [0, 1] (L02); procurement.corruption where none is given.
	std::optional<double> corruption;

	// Whether it is on the frontier (L06, D-018): its port's company is granted a concession over its
	// deposits. Its deposits: the reserves left in its ground by item, each once, separate from what
	// its employer produces; past exploitation is authored as a depleted reserve.
	bool frontier{false};
	std::vector<ItemTotes> deposits;
};

struct RegionSelection
{
	std::string regionId;
};

// A station or port, delivering physically to the regions it serves: its system's Station body of
// that name, orbiting its planet when it names one.
struct VenueDefinition
{
	std::string venueId;
	std::string systemId;

	// The planet it serves from; empty for one in open space.
	std::string planetId;
	std::string operatorId;

	// The region whose port site it is (L05): no operator and no station until a company builds one
	// there, which operates it; empty for a venue the scenario opens.
	std::string site;

	// Open to every company on equal terms, as the scenario's starter venue must be.
	bool isPublic{false};
	bool operational{false};

	// The Dock.PlatformLayout it is built to, by record name: its pads are the hulls it docks.
	std::string layout;

	// Ships it can keep connected to working life support at once.
	int lifeSupportCapacity{0};

	// Its own AutopilotTuning::haulersPerGood, above 0; none for the tuning's.
	std::optional<std::uint32_t> haulersPerGood{};

	// The shipyards' skills its station starts with (L115); none at a port site.
	std::vector<SkillRank> upgrades{};
	std::vector<RegionSelection> regions;
	std::vector<MarketEntry> market;
};

// An NPC trader the scenario starts with (D-097): provisioned in the initial state at the starter venue
// as a player is, its principal the world's own, its ship's standing policy enabled.
struct TraderDefinition
{
	std::string principalId;
	std::string displayName;
	std::string companyName;
};

// A hull the scenario grants a company once, at its venue, for its price in whole credits, paid to no
// one (W22b; docs/ships-plan.md, "A scenario's hull grants"): the scenario chooses the hull and the
// venue, a player only whether and when to claim it (Company::Claim).
struct GrantDefinition
{
	std::string grantId;
	std::string hullId;
	std::string venueId;
	std::int64_t price{0};
};

struct VenueSelection
{
	std::string venueId;
};

// The range, of 0 to 1, a world keeps the share of its regions no one governs in, those a player may
// found a homeworld in (L42, D-076): below least, systems are generated until it is reached
// (FrontierTuning), and a launch stops short at most or over it (Company::LaunchRegions). A crowded map
// grows whatever the share (L12).
struct OpenShare
{
	double least{0.0};
	double most{0.0};
};

struct ScenarioDefinition
{
	std::string gameMode;

	// The hull a new player starts in, parked at the starter venue, a neutral public spaceport the
	// scenario's venues name (D-089).
	std::string starterHull;
	std::string starterVenue;

	// The other venues a new player may start at, as the starter venue's planet fills, each held to
	// what the starter venue is.
	std::vector<VenueSelection> starterVenues{};

	// A subset of the mode's items, in its order.
	std::vector<ItemSelection> items;
	std::vector<SystemDefinition> systems;
	std::vector<PlanetDefinition> planets;
	std::vector<LaneDefinition> lanes{};

	// Whole credits a light year of a lane's length costs a ship to take it.
	std::int64_t tollPerLightYear{0};

	// What a moongate takes, in simulation seconds, and costs, in whole credits, for each astronomical
	// unit between its two planets as a ship enters.
	double moongateSecondsPerAu{0.0};
	std::int64_t moongateTollPerAu{0};

	// Whether raiders prey on its journeys, and an insurer covers cargo against them (L23).
	bool raids{false};

	// Whether people wait at its stations for a ride they pay for (L121).
	bool passengers{false};

	// Whether its NPC companies lend its regions credit (L30).
	bool lending{false};

	// Its own BrokerTuning::treasury, at least 0; none for the tuning's.
	std::optional<std::int64_t> brokerTreasury{};

	// None leaves the map to grow by its crowding alone (L12).
	std::optional<OpenShare> openShare{};
	std::vector<CivilisationDefinition> civilisations;
	std::vector<OrganisationDefinition> organisations;
	std::vector<RegionDefinition> regions;
	std::vector<VenueDefinition> venues;
	std::vector<TraderDefinition> traders;
	std::vector<GrantDefinition> grants;
};

// A type the registry loads, in the order the content manifest lists the types.
struct DefinitionType
{
	// Named by the type's reflected name, and at its current version. A type that has never
	// changed has no steps.
	Jettison::Serialise::YamlMigrations migrations;
	std::string_view directory;
	entt::meta_type type;

	// The record's authored ID, or null for a type named by its file alone.
	std::string_view (*id)(const entt::meta_any &definition);
};

// Registers the definition types with Reflect, once however often it is called; every other call here
// calls it first.
void RegisterTypes();

std::span<const DefinitionType> DefinitionTypes();

// The record name of an authored ID: lower case, with a hyphen before a capital that follows a
// lower-case letter or a digit, and before the last capital of a run followed by a lower-case
// letter, so ItemCopper is item-copper and ItemLPG is item-lpg. data/build.sh names the files by
// the same rule.
std::string RegistryName(std::string_view id);

// Loads every type from its directory through its migrations, each record's ID checked against
// its name, so a record under another name is refused rather than found by its filename. Throws
// Jettison::Serialise::FormatError naming the file, and leaves the registry partly loaded, to be
// discarded.
void LoadDefinitions(
    Jettison::Sim::DefinitionRegistry &registry,
    std::span<const DefinitionType> types = DefinitionTypes());
} // namespace Manifest::Content
