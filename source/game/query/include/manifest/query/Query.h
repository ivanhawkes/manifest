#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <jettison/sim/SimWorld.h>

#include <manifest/command/Request.h>
#include <manifest/travel/Travel.h>
#include <manifest/world/Identities.h>
#include <manifest/world/Passengers.h>
#include <manifest/world/Social.h>
#include <manifest/world/State.h>

namespace Manifest::Query
{
struct ShipView
{
	std::string shipId;
	std::string displayName;
	std::string hullId;

	// Empty when it is not docked.
	std::string dockedAt;
	std::vector<World::Lot> cargo;

	// Its latest journey, under way or ended; none before its first.
	std::optional<World::Journey> journey{};

	// The totes opened for its life support, and its tanks, cartridges and connection (D-094).
	std::vector<World::Opened> opened{};
	World::LifeSupport lifeSupport{};

	// The totes its hold carries, its hull's with its systems' (Company::Upgrade), and the systems
	// its company has bought for it.
	std::uint64_t hold{0};
	std::vector<World::Fitting> systems{};

	// Its standing policy and its job (D-097), none before its owner first sets one.
	std::optional<World::Policy> policy{};
	std::optional<World::Job> job{};

	// Its fuel and the most it holds, its hull's with its systems' (D-107, D-108).
	World::Fuel fuel{};
	World::Fuel fuelTanks{};

	// Its latest booking at a private venue, open or closed (L04); none before its first.
	std::optional<World::Booking> booking{};

	// What it owes, in whole credits: the repairs it carries to its next dock (World::Damage), and what
	// it must pay the venue it is docked at to leave, those repairs then among it (World::Arrears); and
	// its last hard contact, none before one since the world was loaded.
	std::int64_t repairs{0};
	std::int64_t owed{0};
	std::optional<World::HardContact> contact{};

	// Its cargo insurance (L23); none before its owner first sets it.
	std::optional<World::Insurance> insurance{};

	// Whether an administrator has named it, so that its company cannot (Company::RenameShip).
	bool nameLocked{false};

	// The clock's step its cruise or its lane ends at; 0 on neither.
	std::uint64_t legEnds{0};

	// Its standing route (L46); none for a ship without one.
	std::optional<World::StandingRoute> route{};

	// The passengers aboard (L121), in the order they came.
	std::vector<World::Party> passengers{};

	bool operator==(const ShipView &) const = default;
};

struct OrderView
{
	std::string orderId;
	World::Order order;

	bool operator==(const OrderView &) const = default;
};

struct BidView
{
	std::string bidId;
	World::Bid bid;

	bool operator==(const BidView &) const = default;
};

struct CompanyView
{
	std::string companyId;
	std::string displayName;
	std::int64_t credits{0};

	// Its goods at every venue, by (venue, item).
	std::vector<World::Holding> holdings;

	// In the order they were made, by the number of their ID: Ship9 before Ship61.
	std::vector<ShipView> ships;

	// Its resting orders, oldest first.
	std::vector<OrderView> orders{};

	// Its sealed bids, by ID, which no other player sees.
	std::vector<BidView> bids{};

	// The polities licensing it to buy their venues' licensed goods, in the order granted (W22b).
	std::vector<std::string> licences{};

	// The scenario's grants it has claimed, in the order claimed (W22b).
	std::vector<std::string> claims{};

	// Its loose goods at every venue, by (venue, item): the oxygen of the tanks its ships exchanged
	// (L07).
	std::vector<World::Loose> loose{};

	// Its social score's latest marks, oldest first, which no other player sees (L122); its score is
	// with its name (Snapshot::names).
	std::vector<World::Mark> marks{};

	bool operator==(const CompanyView &) const = default;
};

// A tender's terms, as posted to every player (W12).
struct TenderView
{
	std::string tenderId;
	World::Tender tender;

	bool operator==(const TenderView &) const = default;
};

// A freight contract's terms and progress (L18, D-174, L92). Its bids are not in it: a company's own
// are in its CompanyView, sealed from every other.
struct FreightView
{
	std::string freightId;
	World::Freight freight;

	bool operator==(const FreightView &) const = default;
};

// A warehouse receipt (L19, D-191): its holder, goods and asking price.
struct WarrantView
{
	std::string warrantId;
	World::Warrant warrant;

	bool operator==(const WarrantView &) const = default;
};

// A forward contract (L21, D-192): its sides, goods, price, margin and due step.
struct ForwardView
{
	std::string forwardId;
	World::Forward forward;

	bool operator==(const ForwardView &) const = default;
};

// An auction of seized goods (L24, D-193), its leading bid and bidder in the open.
struct AuctionView
{
	std::string auctionId;
	World::Auction auction;

	bool operator==(const AuctionView &) const = default;
};

// A loan (L22, D-194), with the receipt pledged for it.
struct LoanView
{
	std::string loanId;
	World::Loan loan;
	World::Warrant warrant;

	bool operator==(const LoanView &) const = default;
};

// A region's project as its governor sees it (D-110): its phase, work and place in the queue, and what
// it holds, by (venue, item).
struct ProjectView
{
	World::Project project;
	std::vector<World::Holding> stock;

	bool operator==(const ProjectView &) const = default;
};

// A company's unpaid fines to a region, whole credits (D-154).
struct FineOwed
{
	std::string companyId;
	std::int64_t credits{0};

	bool operator==(const FineOwed &) const = default;
};

// A region as every player sees it (D-110): its governor, none for one open to founding, whether a
// player directs it, its condition and its wage-tax rate as posted (D-098), and for one the AI runs
// its price to the actor (World::RegionPrice, D-147), less what it owes them in default (L30). Its
// treasury, queue and development policy are its governor's: shown to the principal directing it and
// the Administrator, and otherwise empty.
struct RegionView
{
	std::string regionId;
	std::string planetId;
	std::string governorId;
	std::string governorName;
	bool playerGoverned{false};
	double population{0.0};
	double health{0.0};
	double happiness{0.0};
	int wageTaxBps{0};

	// What its employer pays for work it begins, its governor's minimum wage, both in basis points of
	// the normal wage, and the step its workers return from the strike they are on, 0 for none (D-178).
	int wageBps{0};
	int minimumWageBps{0};
	std::uint64_t strikeEndsStep{0};
	int quotaBps{0};
	double fatigue{0.0};

	// Its power as its last economic turn left it, none for a region with no power plant (L31b).
	std::optional<World::Grid> grid{};

	// Its compute and AI capability then, none for one with no server farm or AI lab (L31d).
	std::optional<World::Compute> compute{};

	// How corrupt its government is, a band every player sees (D-157), not the trait.
	World::CorruptionBand corruption{World::CorruptionBand::Clean};

	// Its basic income, in credits for each thousand of its people a day (D-145).
	bool basicIncomeOn{false};
	std::int64_t basicIncome{0};

	// What it fines an override, in basis points of the tuning's (D-154), the last fines its governor
	// forgave, and, to its governor and the Administrator alone, what each company owes it of its
	// fines, by company ID.
	int overrideFineBps{World::kDefaultFineBps};
	std::vector<World::Pardon> pardons{};
	std::vector<FineOwed> owed{};

	// The goods its governor bans (L120), by item ID.
	std::vector<std::string> bans{};

	// What companies lend it and are owed (L30), in the order first offered, every player's to see: a
	// lender judges by it, and a buyer what stands against it.
	std::vector<World::CreditLine> credit{};

	// Whether it can be restored by a remediation (World::Identities::Restorable, L33).
	bool restorable{false};
	std::optional<std::int64_t> price{};
	std::optional<std::int64_t> treasury{};

	// What it knows, how well kept up, and its facilities, to its governor and the Administrator alone
	// (D-205).
	std::optional<World::Knowledge> knowledge{};
	std::optional<World::Facilities> facilities{};

	// Its projects in its queue's order, done and cancelled ones among them.
	std::vector<ProjectView> queue{};
	std::optional<World::Development> development{};

	bool operator==(const RegionView &) const = default;
};

// A player's report of a venue's market: live while a ship of their fleet is docked there, so
// observed at the snapshot's own step, and otherwise stale, its age the steps since it was observed.
struct MarketView
{
	World::Report report;
	bool live{false};

	// The venue's fees as posted at the snapshot's step, however old the report: a venue posts them
	// to every ship that may come, so a player sees what a journey there would pay before it starts.
	World::Fees fees{};

	// A private venue's booking terms as posted at the snapshot's step (L04), what a quote is priced
	// at with its fees; none where its owner has set none, which are the tuning's.
	std::optional<World::Terms> terms{};

	// The venue's last round of its haul (L49), as open to all as its fees: what its shuttles can
	// carry, carried and left waiting.
	World::Haulage haulage{};

	bool operator==(const MarketView &) const = default;
};

// A port site some company holds or has built on, as every player sees it (L05): its venue, its
// construction, and the goods delivered to it while they are gathered, by (venue, item). The credits
// held for it are its company's principal's and the Administrator's to see, 0 to everyone else.
struct PortView
{
	std::string venueId;
	World::Construction construction;
	std::vector<World::Holding> delivered{};

	bool operator==(const PortView &) const = default;
};

// A public port's operation as every player sees it (L85, D-164): its venue and what the world holds of
// it. The bids are sealed: a player sees only those of their own companies, the Administrator all.
struct OperationView
{
	std::string venueId;
	World::Operation operation;

	bool operator==(const OperationView &) const = default;
};

// A station's upgrades as every player sees them (L115, D-206): its venue and what is fitted, by skill.
struct StationView
{
	std::string venueId;
	std::vector<World::Fitting> upgrades;

	bool operator==(const StationView &) const = default;
};

// A ship's booking at a venue the actor operates (L04), other companies' among them, which the venue's
// owner sees to run it: the ship and its booking, open ones only.
struct BookingView
{
	std::string shipId;
	World::Booking booking;

	bool operator==(const BookingView &) const = default;
};

// What a player named, by its ID, for a viewer to show in the ID's place (L65).
struct NameView
{
	std::string id;
	std::string displayName;

	// A company's social score (L122), and for an organisation a player directs their company's.
	std::optional<int> score{};

	bool operator==(const NameView &) const = default;
};

// A region's ground as every player sees it (L06): its reserves left, whether it is on the frontier
// with the term of running time a port there would be granted, published before anyone builds, and
// its concession once granted, one with an empty ID before.
struct DepositsView
{
	std::string regionId;
	World::Deposits deposits;
	World::Concession concession{};

	bool operator==(const DepositsView &) const = default;
};

// A company's colony as every player sees it (L87): its ID and record, and the goods delivered to it
// while it gathers them, by (venue, item). Its puppet government is its region's governor.
struct ColonyView
{
	std::string colonyId;
	World::Colony colony;
	std::vector<World::Holding> delivered{};

	bool operator==(const ColonyView &) const = default;
};

// A company's stargate expedition as every player sees it (L09): its ID and record, and the equipment
// delivered to it while it is prepared, by (venue, item).
struct ExpeditionView
{
	std::string expeditionId;
	World::Expedition expedition;
	std::vector<World::Holding> delivered{};

	bool operator==(const ExpeditionView &) const = default;
};

// A company's extraction project as every player sees it (L06): its ID and record, and the equipment
// delivered to it while it is gathered, by (venue, item).
struct ExtractionView
{
	std::string extractionId;
	World::Extraction extraction;
	std::vector<World::Holding> delivered{};

	bool operator==(const ExtractionView &) const = default;
};

// What an actor may see of the hosted world, copied out at a completed step: nothing in it refers
// back into the world, so a later step changes the next snapshot and never this one. Its markets are
// the world's one published set, each live in its place where a ship of the player's fleet is docked
// (docs/trading.md, "Market observations"), and no other company's stock, credits or orders are in it.
struct Snapshot
{
	// The clock's step: how many steps have completed.
	std::uint64_t step{0};

	// By ID: a player's own company, none before provisioning; every company for the Administrator.
	std::vector<CompanyView> companies;

	// By venue ID, a player's; none for the Administrator, which has no fleet to observe with.
	std::vector<MarketView> markets{};

	// By ID, open and kept closed: the tenders the actor's companies bid on or were awarded, those of
	// the regions whose treasury it sees, and every one at tendersAt, the venue it watches, empty for
	// none. Not every tender the world holds, which would grow each view with the galaxy (L75).
	std::vector<TenderView> tenders{};
	std::string tendersAt{};

	// By issue order: the freight contracts open for bids with their origin at tendersAt, those of the
	// actor's companies as shipper or carrier in any state kept, and those it has bid on. Bounded as
	// the tenders are (L75), and the same for every viewer of a contract open for bids.
	std::vector<FreightView> freight{};

	// By issue order: the warehouse receipts offered at tendersAt and those the actor's companies hold,
	// bounded as the freight is.
	std::vector<WarrantView> warrants{};

	// By issue order: the forward contracts offered at tendersAt and those the actor's companies are a
	// side of.
	std::vector<ForwardView> forwards{};

	// By issue order: the auctions at tendersAt and those the actor's companies are the debtor of or
	// lead.
	std::vector<AuctionView> auctions{};

	// By issue order: the loans asked for against goods at tendersAt and those the actor's companies
	// asked for or lent.
	std::vector<LoanView> loans{};

	// The passengers waiting at tendersAt for a ship (L121), in the order they came: every player's to
	// see.
	std::vector<World::Party> passengers{};

	// Every region, by ID.
	std::vector<RegionView> regions{};

	// Every gate's fare as posted (D-132), by gate ID.
	std::vector<World::GateFare> gates{};

	// The venues and gates whose charges the actor sets, by ID: those of the organisations it directs
	// (Company::SetFees, Travel::SetTerms, Travel::SetFareScale), and the gates its company owns that
	// no one operates (L10); none for the Administrator.
	std::vector<std::string> operated{};

	// Every port site held or built on, by venue ID; one open is in none.
	std::vector<PortView> ports{};

	// Every public port's operation, by venue ID (L85); and the open bookings at the venues in
	// operated, by venue, then ship.
	std::vector<OperationView> operations{};
	std::vector<BookingView> bookings{};

	// Every station with upgrades, by venue ID (L115).
	std::vector<StationView> stations{};

	// The world's running clock (L06), in milliseconds; every region with deposits, by ID; and every
	// extraction project, by ID.
	std::uint64_t running{0};
	std::vector<DepositsView> deposits{};
	std::vector<ExtractionView> extractions{};

	// Every colony, by ID (L87).
	std::vector<ColonyView> colonies{};

	// Every stargate expedition, by ID (L09).
	std::vector<ExpeditionView> expeditions{};

	// The venues the ship named, one of the actor's, could travel to, for a viewer that asks
	// (TripQuotes); none otherwise.
	std::vector<Travel::Trip> trips{};
	std::string tripsOf{};

	// The names given to every company, every organisation a player directs, and the ships of the
	// freight and bookings above, by ID (L65): the rest of the snapshot has their IDs alone.
	std::vector<NameView> names{};

	bool operator==(const Snapshot &) const = default;
};

// The actor's snapshot of the world. Called between steps, never from a command's handler, so it
// reads only completed state. A command's result is the requests' Outcome, which is the sender's
// alone in the same way. A tender's terms, and a freight contract's open for bids, are posted to every
// player, so any venue may be watched, the actor's ships there or not.
Snapshot Observe(
    const Jettison::Sim::SimWorld &world, const World::Identities &identities,
    const Command::Actor &actor, std::string_view watched = {});

// A burn a viewer asks trips be quoted at (Travel::Travel's thrust and acceleration), and for which of
// the actor's ships: its first for none named.
struct Burn
{
	std::uint32_t thrustBps{Travel::kFullThrustBps};
	std::uint32_t accelerationMilliG{Travel::kMilliGPerG};
	std::string shipId{};

	bool operator==(const Burn &) const = default;
};

// One viewer's trips (Travel::Trips), put in its snapshots while it asks for them. Each settles a
// course, so they are kept and quoted again once a second of the world's, or when the burn, the ship,
// where it is docked, its journey's start or end, its fuel or its company's credits change.
class TripQuotes
{
  public:
	// The snapshot is the actor's, just observed; with no burn, or for a ship not the actor's, it is
	// left with none and what was kept is dropped.
	void Add(
	    Snapshot &snapshot, const Jettison::Sim::SimWorld &world, const World::Identities &identities,
	    const Travel::Fleet &fleet, const Command::Actor &actor, const std::optional<Burn> &burn);

  private:
	struct Key
	{
		Burn burn;
		std::string shipId;
		std::string dockedAt;
		bool underWay{false};
		World::Fuel fuel{};
		std::int64_t credits{0};
		std::vector<World::Lot> cargo{};
		std::optional<World::Insurance> insurance{};
		std::vector<World::Party> passengers{};

		bool operator==(const Key &) const = default;
	};

	std::optional<Key> m_key;
	std::uint64_t m_quotedAt{0};
	std::vector<Travel::Trip> m_trips;
};

// The company's available totes of the item at the venue, 0 where it holds none.
std::uint64_t Held(const CompanyView &company, std::string_view venueId, std::string_view itemId);

// The sealed totes of the item aboard the ship, 0 where it carries none.
std::uint64_t Aboard(const ShipView &ship, std::string_view itemId);
} // namespace Manifest::Query
