#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <jettison/sim/SimWorld.h>

#include <manifest/command/Requests.h>
#include <manifest/content/Content.h>
#include <manifest/world/Identities.h>
#include <manifest/world/State.h>

namespace Manifest::Trade
{
// A player's limit order for their company at a venue, in totes at a price per the item's unit
// (docs/trading.md, "How it works"). It reserves, then matches at once against the other side of the
// venue's book, best price first and oldest first within a price, the resting order setting the price,
// for at most kMaxFills fills; what is left rests as "Order<n>" until it fills, is cancelled or
// expires. Everything is checked and planned before anything is written: the sender's company
// (NotAuthorised), the venue and an item its market lists (UnknownTarget), totes above 0 and up to a
// warehouse's (InvalidQuantity), a limit above 0 whose reservation the ledger holds (InvalidPrice), for
// a sell the totes available at the venue (InsufficientStock), for a buy the credits its reservation
// takes (InsufficientFunds) and the warehouse's room for all it may fill (CapacityExceeded), every
// balance a fill pays into (InvalidQuantity), and room on its side of the book for what is left
// (BookFull). Too little on the other side is a success that rests: what filled is the order's totes
// less its remaining, found by the request's sequence (Order::request), and none rests when the whole
// filled.
struct Place
{
	std::string venueId;
	std::string itemId;
	World::Side side{World::Side::Buy};
	std::uint64_t totes{0};

	// A Core::Decimal's raw microcredits per the item's unit.
	std::int64_t limit{0};
};

// A player's purchase of a venue's price report for their company (L20, D-182): its market as a ship
// docked there reads it in the step the command runs (Capture), for market.reportPrice credits to the
// venue's account, kept as the company's (World::BoughtReports) in place of the last it bought of the
// venue. The principal reads it instead of the venue's published report while it was observed later,
// and standing policies with them. It checks as Place does: the sender's company, which companyId must
// be (NotAuthorised), a venue the scenario holds (UnknownTarget), no ship of the company docked there,
// where it reads the market live (AlreadyThere), and the credits (InsufficientFunds).
struct BuyReport
{
	std::string companyId;
	std::string venueId;
};

// A player's consignment (L16, D-171): the company's goods already in its warehouse at the venue,
// listed for sale at a limit as a resting sell that never expires, until it fills or the company
// cancels it, which gives the totes back as available to load. Place's checks and matching apply to a
// sell, its order marked World::Order::consigned; and, before anything is written, that the totes are
// within what the market's warehouse still lists (market.consignmentMarketTotes) and the company's
// share of it (market.consignmentCompanyTotes), the whole refused CapacityExceeded. While it rests each
// tote pays market.consignmentFeePerToteDay to the venue on each day's last step (Storage).
struct Consign
{
	std::string venueId;
	std::string itemId;
	std::uint64_t totes{0};

	// A Core::Decimal's raw microcredits per the item's unit.
	std::int64_t limit{0};
};

// A player's warehouse receipt (L19, D-191) for their company's goods held available at the venue's
// warehouse: the totes leave the holding as World::Warrant's, issued "Warrant<n>", which the company
// holds, not offered. Refused, writing nothing, for a sender who directs no company (NotAuthorised), a
// venue or an item its market does not list (UnknownTarget), a licensed item, which only its venue
// sells (NotAuthorised), no totes or more than a warehouse's (InvalidQuantity), fewer available
// (InsufficientStock), and the venue's or the company's consignment share passed, as Consign's
// (CapacityExceeded). Each tote then pays market.consignmentFeePerToteDay, its holder's, on each day's
// last step (Storage).
struct IssueWarrant
{
	std::string venueId;
	std::string itemId;
	std::uint64_t totes{0};
};

// A receipt's holder offers the whole of it to every other company at a price in whole credits, or,
// at 0, withdraws its offer. Refused for a receipt the world does not have (UnknownTarget), another's
// (NotAuthorised), one pledged for a loan (Closed) and a price below 0 or past an account's
// (InvalidPrice).
struct OfferWarrant
{
	std::string warrantId;
	std::int64_t price{0};
};

// A company buys an offered receipt whole, its title passing to the buyer's company, which pays the
// price and the venue's listing fee on it (Fee at market.listingFeeBps) and the seller is paid the
// price less the same fee, both fees to the venue's account; the receipt is then not offered. Its
// totes and price are the buyer's quote, refused InvalidPrice when either has moved. Refused, writing
// nothing, for a receipt the world does not have (UnknownTarget), a sender who directs no company or
// holds it (NotAuthorised), one not offered or not as quoted (InvalidPrice), too few credits
// (InsufficientFunds), a seller's credit past its account (InvalidQuantity), and the buyer's share of
// the venue's consignments passed (CapacityExceeded).
struct BuyWarrant
{
	std::string warrantId;
	std::uint64_t totes{0};
	std::int64_t price{0};
};

// A receipt's holder collects totes of it into its holding at the venue, available to load: the
// receipt is no longer offered, and ends with its last tote. Refused for a receipt the world does not
// have (UnknownTarget), another's (NotAuthorised), one pledged for a loan (Closed), no totes or more
// than it holds (InvalidQuantity), and a holding with no room for them (CapacityExceeded).
struct CollectWarrant
{
	std::string warrantId;
	std::uint64_t totes{0};
};

// A player's forward contract (L21, D-192): their company promises to deliver (sell) or to take and pay
// for (not sell) totes of an item at the venue's warehouse by the last step of the day days from now,
// for a price in whole credits for the whole, offered to every other company. Its margin,
// market.forwardMarginBps of the price rounded up, moves from the company's account into the
// contract's. Refused, writing nothing, for a sender who directs no company (NotAuthorised), a venue or
// an item its market does not list (UnknownTarget), a port site not yet built (WrongVenue), a licensed
// item, which only its venue sells (NotAuthorised), no totes or more than
// market.consignmentCompanyTotes, the most one receipt holds (InvalidQuantity), a price below 1 or,
// with its fee, past an account's (InvalidPrice), days below 1 or past market.forwardMostDays
// (InvalidQuantity), a company already a side of procurement.maxOpenTenders contracts (LimitReached)
// and too few credits for the margin (InsufficientFunds). Unaccepted by its due step, it lapses and the
// margin returns.
struct OfferForward
{
	std::string venueId;
	std::string itemId;
	std::uint64_t totes{0};
	std::int64_t price{0};
	std::uint32_t days{0};
	bool sell{true};
};

// A company takes the other side of an offered forward contract, its margin moving into the contract's.
// Its totes, price and due step are the quote, refused InvalidPrice when any has moved. Refused for a
// contract the world does not have (UnknownTarget), a sender who directs no company or wrote it
// (NotAuthorised), one already accepted (Closed), a company at the limit OfferForward has
// (LimitReached) and too few credits (InsufficientFunds).
struct AcceptForward
{
	std::string forwardId;
	std::uint64_t totes{0};
	std::int64_t price{0};
	std::uint64_t dueStep{0};
};

// Its writer withdraws a contract not yet accepted, its margin returned. Refused for one the world does
// not have (UnknownTarget), another's (NotAuthorised) and one accepted (Closed).
struct WithdrawForward
{
	std::string forwardId;
};

// The seller delivers a warehouse receipt it holds for exactly the contract's goods: both margins
// return, the buyer pays the price and the venue's listing fee on it (Fee at market.listingFeeBps), the
// seller is paid the price less the same fee, both fees to the venue's account, and the receipt passes
// to the buyer, not offered, past the buyer's storage share if need be, so a buyer cannot fill its
// share to refuse it. A buyer who cannot pay then defaults: the seller keeps the receipt and takes both
// margins. Either way the contract ends. Refused, writing nothing, for a contract or a receipt the
// world does not have (UnknownTarget), a sender who is not its seller or does not hold the receipt
// (NotAuthorised), one not accepted or a receipt pledged for a loan (Closed), a receipt of other goods,
// venue or totes (InvalidQuantity) and a credit past an account (InvalidQuantity). Undelivered by the
// end of its due step, the seller defaults and the buyer takes both margins.
struct DeliverForward
{
	std::string forwardId;
	std::string warrantId;
};

// A company bids whole credits for all the goods of an auction (L24, D-193), the debtor's among them:
// the bid moves into the auction's BondAccount and the one it passes goes back to its bidder. Refused,
// writing nothing, for an auction the world does not have, or has closed (UnknownTarget), a sender who
// directs no company (NotAuthorised), a bid under World::Auction's least or so high that no bid could
// pass it (InvalidPrice), too few credits (InsufficientFunds) and a refund past an account
// (InvalidQuantity).
struct BidAuction
{
	std::string auctionId;
	std::int64_t bid{0};
};

// A company pledges a warehouse receipt it holds for a loan (L22, D-194): it asks every other company
// for a principal in whole credits, for days from the one it is lent on, at a yearly rate in basis
// points. The interest is fixed as it asks, the principal at the rate over the days, rounded down so
// that it never passes the rate. The receipt is no longer offered and, until the loan ends, not
// offered, collected or delivered; the borrower pays its storage still. Refused, writing nothing, for a
// receipt the world does not have (UnknownTarget), another's (NotAuthorised), one pledged already
// (Closed), days below 1 or past market.loanMostDays (InvalidQuantity), a rate below 0
// (InvalidQuantity) or past charges.maxArrearsRateBps (RateTooHigh), and a principal below 1 or, with
// its interest, past an account's (InvalidPrice).
struct AskLoan
{
	std::string warrantId;
	std::int64_t principal{0};
	int rateBps{0};
	std::uint32_t days{0};
};

// A company lends what is asked, its principal passing to the borrower. The principal, interest and
// days are its quote, refused InvalidPrice when any differs. Refused for a loan the world does not have
// (UnknownTarget), a sender who directs no company or asked for it (NotAuthorised), one lent already
// (Closed), too few credits (InsufficientFunds) and a credit past the borrower's account
// (InvalidQuantity).
struct GrantLoan
{
	std::string loanId;
	std::int64_t principal{0};
	std::int64_t interest{0};
	std::uint32_t days{0};
};

// The borrower ends a loan: one not yet lent is withdrawn, and one lent is repaid, principal and all
// its interest, on any day up to its due step. Either way the receipt is pledged no more. Refused for a
// loan the world does not have (UnknownTarget), another's (NotAuthorised), too few credits
// (InsufficientFunds) and a credit past the lender's account (InvalidQuantity). One lent and not repaid
// is taken from the borrower's account as its due step ends if it holds the whole; if not, or on a day
// the borrower cannot pay the receipt's storage, the receipt passes to the lender, past its storage
// share if need be, and nothing more is owed.
struct EndLoan
{
	std::string loanId;
};

// Takes the sender's company's resting order off the book and gives back what it reserves: one the
// book does not hold (UnknownTarget) or someone else's (NotAuthorised) is refused.
struct Cancel
{
	std::string orderId;
};

// The command by which the principal directing a region's governing organisation (World::Region's
// governorId, Organisation::principalId) posts its wage-tax rate, in basis points of the wages paid
// (D-098, D-120), withheld from its employer's next payment of wages, none already paid changed. It
// checks before it writes: the region (UnknownTarget), a sender who directs its governor, which no
// one does for an ungoverned or AI-run one (NotAuthorised), and a rate at least the tuning's
// economy.wageTax.minBps (InvalidQuantity) and at most its maxBps (RateTooHigh).
struct SetWageTax
{
	std::string regionId;
	int rateBps{0};
};

// The command by which the principal directing a region's governor sets its minimum wage (D-178), in
// basis points of the normal one: what its employer pays for each batch it begins from now on, and a
// company's extraction project there for each hour. It checks as SetWageTax does, the wage at least
// 10,000 (InvalidQuantity) and at most the tuning's economy.minimumWage.mostBps (RateTooHigh).
struct SetMinimumWage
{
	std::string regionId;
	int wageBps{0};
};

// The command by which the principal directing a region's governor sets the rate its employer drives
// people to work at (D-142), in basis points of the normal one, from the next step. It checks as
// SetWageTax does, the quota at least 10,000 (InvalidQuantity) and at most the tuning's overwork.maxBps
// (RateTooHigh).
struct SetQuota
{
	std::string regionId;
	int quotaBps{0};
};

// The command by which the principal directing a region's governor sets whether its treasury pays its
// people a basic income (D-145) and how much, in credits for each thousand of them a day, from the next
// turn. It checks as SetWageTax does, the amount at least 0 (InvalidQuantity) and at most the tuning's
// economy.basicIncome.most (RateTooHigh).
struct SetBasicIncome
{
	std::string regionId;
	bool enabled{false};
	std::int64_t perThousand{0};
};

// Raised (SimWorld::Events) as whole totes leave the world: a household's opened into its pantry, a
// project's inputs as its work starts, a hold's opened totes used up for its ship's life support or
// magazine, and reaction mass bought straight into a ship's tanks. Presentation's, and a ledger's that
// counts the world's goods; not state.
struct Consumed
{
	std::string itemId;
	std::uint64_t totes{0};

	// The venue they were used at; none for a ship's hold.
	std::string venueId{};
};

// Raised as an employer's finished batch goes into its holding at the venue. Presentation's and the
// activity log's; not state.
struct Produced
{
	std::string itemId;
	std::uint64_t totes{0};
	std::string venueId;
};

inline constexpr std::string_view kPlace = "Manifest.Trade.Place";
inline constexpr std::string_view kCancel = "Manifest.Trade.Cancel";
inline constexpr std::string_view kConsign = "Manifest.Trade.Consign";
inline constexpr std::string_view kBuyReport = "Manifest.Trade.BuyReport";
inline constexpr std::string_view kIssueWarrant = "Manifest.Trade.IssueWarrant";
inline constexpr std::string_view kOfferWarrant = "Manifest.Trade.OfferWarrant";
inline constexpr std::string_view kBuyWarrant = "Manifest.Trade.BuyWarrant";
inline constexpr std::string_view kCollectWarrant = "Manifest.Trade.CollectWarrant";
inline constexpr std::string_view kOfferForward = "Manifest.Trade.OfferForward";
inline constexpr std::string_view kAcceptForward = "Manifest.Trade.AcceptForward";
inline constexpr std::string_view kWithdrawForward = "Manifest.Trade.WithdrawForward";
inline constexpr std::string_view kDeliverForward = "Manifest.Trade.DeliverForward";
inline constexpr std::string_view kBidAuction = "Manifest.Trade.BidAuction";
inline constexpr std::string_view kAskLoan = "Manifest.Trade.AskLoan";
inline constexpr std::string_view kGrantLoan = "Manifest.Trade.GrantLoan";
inline constexpr std::string_view kEndLoan = "Manifest.Trade.EndLoan";
inline constexpr std::string_view kSetWageTax = "Manifest.Trade.SetWageTax";
inline constexpr std::string_view kSetMinimumWage = "Manifest.Trade.SetMinimumWage";
inline constexpr std::string_view kSetQuota = "Manifest.Trade.SetQuota";
inline constexpr std::string_view kSetBasicIncome = "Manifest.Trade.SetBasicIncome";
inline constexpr std::uint32_t kVersion = 1;

// One matching pass settles at most this many fills, and one side of a venue's book for one item
// holds at most this many resting orders, so a pass can settle every maker it crosses (D-085).
inline constexpr std::size_t kMaxFills = 64;
inline constexpr std::size_t kMaxRestingOrders = 64;

// A broker posts at most this many orders a side for each good, its ladder's rungs (D-102).
inline constexpr std::uint64_t kLevels = 4;

// The systems, by the names the step's table gives them.
inline constexpr std::string_view kExpiry = "manifest.expiry";
inline constexpr std::string_view kBrokers = "manifest.brokers";

// After manifest.travel, at the completed step's boundary, it publishes the markets' reports
// (World::Reports), each venue's once every market.reportDelaySeconds, their turns spread over it: the
// one taken a delay ago, as it takes the next, those before it kept till they are
// market.farReportDelaySeconds late (docs/trading.md, "Market observations"); and drops the reports a
// company bought (BuyReport) once every published one a player may read is as new.
inline constexpr std::string_view kObserve = "manifest.observe";

// The market price rules (docs/pricing.md, "From a price to credits"), in whole credits, none for an
// amount the ledger cannot hold. Fee is a gross's listing fee at the rate in basis points, rounded up;
// Cost a count of an item's units at a price, raw microcredits per unit, the units read to 15
// significant digits and the product rounded once, up or to the nearest, a half up, as a fill's gross
// is; and PerTote what a buy order at the limit holds in
// escrow for each tote, a tote's cost rounded up and its fee.
std::optional<std::int64_t> Fee(std::int64_t gross, int feeBps);

std::optional<std::int64_t> Cost(std::int64_t price, double units, bool roundUp);

std::optional<std::int64_t> PerTote(std::int64_t limit, double unitsPerTote, int feeBps);

// The payloads, with Reflect. Safe to call again.
void RegisterTypes();

// The report of the venue's market as the world holds it now, observed at the step: the venue's goods
// in its market's order, each side's best World::kReportLevels prices that still match after that step
// and the totes resting at each, the totes companies bought and sold since the window began and over
// World::kDayWindows of them, and its last sale. The world must hold the venue's Market.
World::Report Capture(
    const entt::registry &registry, const World::Identities &identities,
    const Content::VenueDefinition &venue, std::uint64_t observed, std::uint64_t windowSteps);

// Registers the commands with the requests and the systems with the world: each step the expiry
// sweep, retiring in placement order every order whose expiresStep has come, then the regional economy
// (kEconomy, manifest/trade/Economy.h), then on the last step of each economic turn every broker's
// requote (Quote), all ahead of the movement Travel::Register attaches, which must be attached, and
// after it the observation (kObserve), and the load check that holds each opened tote to its item's
// tote. Every fill is recorded in its venue's Sales. The identities and
// the content must outlive the world. The market's rules are made from them once a world, kept in its
// registry's context and not saved, and shared by every function here given the same pair: a world
// just loaded, or another pair, makes them again. Throws std::invalid_argument for a content set with
// no scenario selected, or an order life, economic interval, sales window or report delay that is not a
// whole number of the world's steps, or a day that is not.
void Register(
    Jettison::Sim::SimWorld &world, Command::Requests &requests, World::Identities &identities,
    const Content::ContentSet &content);

// Whether the item is licensed (Core::ItemNode::licensed): sold only by its venue, and only to a
// company the venue's operator licenses (W22b; docs/ships-plan.md, "The licence").
bool Licensed(const Content::ContentSet &content, std::string_view itemId);

// What the auctions of the ship's seized cargo promise towards its arrears, in whole credits: each
// one's leading bid, or the least its first may be.
std::int64_t AuctionPledged(const entt::registry &registry, std::string_view shipId);

// Puts goods the ship's company holds available at the venue where it is docked to auction for its
// arrears (L24, D-193): as many of the totes as the least first bid needs to cover the claim, in whole
// credits, as World::Auction, "Auction<n>". The totes taken, none of a licensed item.
std::uint64_t AuctionSeized(
    Jettison::Sim::SimWorld &world, World::Identities &identities, const Content::ContentSet &content,
    const std::string &shipId, const std::string &itemId, std::uint64_t totes, std::int64_t claim);

// Whether the company may buy the item at the venue: any item but a licensed one, and that one where
// the company holds the licence of the venue's operator (World::Licences). Place, and so a ship's
// refuelling, refuses a company's buy of a licensed item it may not buy NotAuthorised, and any
// company's sell of one.
bool MayBuy(
    const entt::registry &registry, const World::Identities &identities,
    const Content::ContentSet &content, std::string_view companyId, std::string_view venueId,
    std::string_view itemId);

// Cancels the owner's resting orders in the venue's market for the item, in placement order, their
// escrow and reserved totes returned: a revoked licence's buys (Company::SetLicence).
void CancelAt(
    Jettison::Sim::SimWorld &world, World::Identities &identities, World::Kind kind,
    const std::string &id, const std::string &venueId, const std::string &itemId);

// Buys for the company at the venue at the asks resting on its book now, best price first and then
// oldest, as many of the totes as the budget, in whole credits, holds the reservation of a buy at the
// limit of the dearest ask it takes (PerTote): a buy that rests nothing, its fills in the company's
// holding there, recorded as any fill is. Gives the totes bought, none for a venue or item the
// scenario does not trade or nothing on offer, and with all, none unless it buys every tote. A ship's
// refuelling (W21) and a tank exchange (L07). On the world's rules, as Register's are; throws as
// Register does.
using Buyer = std::function<std::uint64_t(
    Jettison::Sim::SimWorld &, const std::string &companyId, const std::string &venueId,
    const std::string &itemId, std::uint64_t totes, std::int64_t budget, bool all)>;

Buyer MakeBuyer(
    Jettison::Sim::SimWorld &world, World::Identities &identities, const Content::ContentSet &content);

// What that many totes of the item are worth, in whole credits: at the venue's best ask, or at the
// item's base price with none there or no venue named; 0 for an item the scenario does not trade.
// Throws as Register does.
using Appraiser = std::function<std::int64_t(
    const Jettison::Sim::SimWorld &, std::string_view venueId, std::string_view itemId,
    std::uint64_t totes)>;

Appraiser MakeAppraiser(
    Jettison::Sim::SimWorld &world, World::Identities &identities, const Content::ContentSet &content);

// What a Buyer would buy now, and for how many credits, nothing bought: none of a licensed item the
// company may not buy (MayBuy). Throws as Register does.
struct BuyEstimate
{
	std::uint64_t totes{0};
	std::int64_t credits{0};
};

using BuyEstimator = std::function<BuyEstimate(
    const Jettison::Sim::SimWorld &, const std::string &companyId, const std::string &venueId,
    const std::string &itemId, std::uint64_t totes, std::int64_t budget)>;

BuyEstimator MakeBuyEstimator(
    Jettison::Sim::SimWorld &world, World::Identities &identities, const Content::ContentSet &content);

// Every broker's requote (D-084), venue by venue in the scenario's order: its resting orders
// cancelled, then for each good of the venue's market in its order, half the spread either side of
// the native price, an ask for all it holds and a bid for what its share of its funds covers, an
// equal share for each good still to quote. Each goes through the path a player's order takes, so it
// may fill, and a side it cannot fund or rest posts nothing. The initial state's, and each turn's;
// this, the initial state's, then publishes every market's report as it stands. Throws as Register
// does.
void Quote(
    Jettison::Sim::SimWorld &world, World::Identities &identities, const Content::ContentSet &content);

// Every employer's first batches started part done, each row's by a different share of a batch, so that
// their goods come in through the day and not all at once (L76): the initial state's, before the first
// step. The next turn pays the wages of the work done. Throws as Register does.
void Stagger(
    Jettison::Sim::SimWorld &world, World::Identities &identities, const Content::ContentSet &content);

// Publishes the report of a venue the world has just made (L90) as it stands now, the next of it and
// those before it the same, as Publish does every market's; nothing in a world that has published none.
void PublishNew(
    Jettison::Sim::SimWorld &world, World::Identities &identities, const Content::ContentSet &content,
    const std::string &venueId);

// Publishes every market's report as it stands now (World::Reports), the next of each and those before
// it the same: the initial state's. Throws as Register does.
void Publish(
    Jettison::Sim::SimWorld &world, World::Identities &identities, const Content::ContentSet &content);

// ─── Prices by need, for W12's tenders (D-102) ───
// A need's pressure past this calls a relief tender, and the relief's urgency is its pressure times
// kReliefUrgency.
inline constexpr double kReliefPressure = 0.25;
inline constexpr double kReliefUrgency = 3.0;

// A tender's budget in whole credits: the units at the price, raw microcredits per unit, rounded up as
// a buy's cost is, times one and the urgency, rounded up. None for an urgency below 0 or a budget the
// ledger cannot hold.
std::optional<std::int64_t> Budget(std::int64_t price, double units, double urgency);

// A relief tender a region's government calls for an essential its households are short of.
struct Relief
{
	std::string regionId;
	std::string needId;

	// The region's first venue, where its households keep their goods, and the cheapest of the need's
	// goods there by the tender price (Pricer), the first in the need's order of those as cheap.
	std::string venueId;
	std::string itemId;

	// The day's shortfall, a day's requirement times the pressure, in whole totes rounded up.
	std::uint64_t totes{0};
	std::int64_t budget{0};
};

// On the world's rules, as Register's are, for a caller that asks them every turn (W12's issuer).
// Throws as Register does.
struct Pricer
{
	// What a tender at the venue prices the item at, raw microcredits per its unit: the lowest ask
	// resting on the venue's book, or its broker's native price where nothing is offered. None for an
	// item the venue's market does not price.

	std::function<std::optional<std::int64_t>(
	    Jettison::Sim::SimWorld &, std::string_view venueId, std::string_view itemId)>
	    tenderPrice;

	// Each relief tender called for now, by region in the scenario's order and need in the tuning's:
	// one for each essential need whose pressure is past kReliefPressure, budgeted at its pressure
	// times kReliefUrgency. None for a need whose goods its venue does not price, or whose budget the
	// ledger cannot hold.
	std::function<std::vector<Relief>(Jettison::Sim::SimWorld &)> reliefs;
};

Pricer MakePricer(
    Jettison::Sim::SimWorld &world, World::Identities &identities, const Content::ContentSet &content);
} // namespace Manifest::Trade
