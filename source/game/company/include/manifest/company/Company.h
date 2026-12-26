#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

#include <manifest/command/Requests.h>
#include <manifest/content/Content.h>
#include <manifest/travel/Travel.h>
#include <manifest/world/Identities.h>
#include <manifest/world/State.h>

namespace Manifest::Company
{
// The command that provisions a player (D-089), the host's for anyone and a principal's for itself
// alone (D-122), refused NotAuthorised for another's: their Principal, with their starting
// market reports (Trade::Seed), a company with the configured starting credits, and one ship of the
// scenario's starter hull, parked on a pad of its starter venue (Travel::Fleet::Park) with an empty
// hold, every oxygen tank full and every cartridge fresh, once, its reaction mass tanks and pellet
// magazine full, once (D-107, D-108), and connected to the venue's life support (D-047); no region or
// polity. The company and the ship are named as given, trimmed of spaces (D-123).
// Rejected MalformedPayload for an empty principal ID or one longer than admission allows;
// for the company's name and then the ship's, NameEmpty for one empty once trimmed, NameTooLong for
// one of more than kMaxNameCodePoints and NameNotPrintable for one not UTF-8 or holding a control
// character; AlreadyProvisioned for a principal the world has, NoPadFree with no free pad there the
// starter fits, and NoServiceFree with no life-support connection free there.
struct Provision
{
	std::string principalId;
	std::string displayName;
	std::string companyName;
	std::string shipName;
};

// The most code points a company's or a ship's name holds, so it fits a line of the client's
// screens; a Japanese name counts a character a code point.
inline constexpr std::size_t kMaxNameCodePoints = 32;

// The name a ship is given where no one names it, a scenario's trader's, a claimed grant's and one
// bought: the company's name and the ship's numeral among the company's, from 1, the company's name cut
// short at a code point where both would be longer than kMaxNameCodePoints.
std::string DefaultShipName(std::string_view companyName, std::size_t numeral);

// DefaultShipName for a company with ships of the names: the first numeral past them that none of them
// has, since one sold leaves a numeral below another's.
std::string NextShipName(std::string_view companyName, std::span<const std::string> names);

// The players' commands that move goods between their company's stock at the venue a ship is docked
// at and the ship's hold, the one way and the other, neither changing their owner. The venue is the
// one the sender believes the ship is at. Each checks everything before it writes anything: the
// ship (UnknownTarget), that the sender's company owns it (NotAuthorised), that it is docked
// (NotDocked) at the venue (WrongVenue), the scenario's item (UnknownTarget), a count above 0
// (InvalidQuantity), enough available to move, reserved goods not counted (InsufficientStock), and
// room for them: the ship's hold, its opened totes taking a tote each, on loading, the warehouse's
// kMaxWarehouseTotes on unloading, less what the company's resting buy orders there may still fill
// (CapacityExceeded).
struct Move
{
	std::string shipId;
	std::string venueId;
	std::string itemId;
	std::uint64_t totes{0};
};

// The players' commands that resupply their company's ship's life support from its own hold, wherever
// it is (D-094). Refill fills its oxygen tanks, in order, from the tuning's oxygen item: an opened
// tote's first, then whole totes opened one at a time, what a tote has left kept opened in the hold.
// Replace takes one cartridge the same way and installs it fresh in place of the installed one with
// the least left, which is thrown away with what it had. Each checks before it writes: the ship
// (UnknownTarget), that the sender's company owns it (NotAuthorised), a hull with tanks to fill, not
// full, or cartridges to replace (CapacityExceeded), and the goods aboard (InsufficientStock).
//
// Exchange swaps the ship's emptiest tank, the first of those as empty, for a full one at the venue it
// is docked at, whose station does the work (L07): the full tank's oxygen is the company's at the
// venue, its loose oxygen there (World::Loose) first, then its whole totes, and the whole totes it
// still lacks are bought at the venue's asks, as refuelling buys, all or none; the removed tank's
// oxygen joins the company's loose oxygen there, its whole totes its holding. The company pays the
// venue lifeSupport.exchangeFee, and the ship stays docked lifeSupport.exchangeSeconds
// (World::LifeSupport::servicedUntil), its other tanks supplying it as ever. It checks before it
// writes: the ship (UnknownTarget), that the sender's company owns it (NotAuthorised), that it is
// docked (NotDocked) at a venue whose market trades the tuning's oxygen (WrongVenue), a tank not full
// (CapacityExceeded), the fee in the company's account (InsufficientFunds) and room for it in the
// venue's (InvalidQuantity), room in the warehouse for the oxygen's totes, less what the company's
// resting buy orders there may still fill (CapacityExceeded), and last, the totes on offer
// (InsufficientStock) and their price in the account after the fee (InsufficientFunds).
struct Service
{
	std::string shipId;
};

// The players' command that buys a tier of an offer (Content::OfferDefinition) for their company's
// ship with the company's credits, while the ship is docked at a station with outfitting lines (D-096,
// D-206). It pays UpgradePrice, the operator's share of it into the station's account and the rest to
// no one. Its price is the buyer's quote, refused when the station's has moved from it. The ship's
// Systems take the offer's skill at the tier, and its hold is then its hull's CargoVolume with every
// system's effect at its tier, as the effects engine computes a hull's stats. The tier is the one
// bought, one above the ship's, so a request repeated for a tier the ship has pays nothing and is
// refused AlreadyFitted. It checks before it writes: the ship (UnknownTarget), that the sender's
// company owns it (NotAuthorised), the offer, of a skill of the game mode (UnknownTarget), that the
// ship is docked (NotDocked), at a station with the lines (WrongVenue), a tier above 0
// (InvalidQuantity), not fitted already (AlreadyFitted), the next tier, at most the offer's, on a hull
// with a slot for the skill's effect and every prerequisite fitted to the ship at its tier
// (NotFittable), a hold of a whole number of totes up to kMaxHoldTotes (CapacityExceeded), the price
// quoted (InvalidPrice), and it in the company's account (InsufficientFunds).
struct Upgrade
{
	std::string shipId;
	std::string offerId;
	std::uint32_t tier{0};
	std::int64_t price{0};
};

// The command by which the principal directing a venue's operator organisation, as SetFees tests it,
// fits a tier of a station's offer (Content::OfferDefinition) to its station (L115, D-206), its goods
// taken all at once from what the sender's company holds at the venue, unreserved, and used up. The
// upgrade is the station's (World::Systems on its market), whoever operates it next. It checks before
// it writes: the venue and the offer (UnknownTarget), that the sender directs its operator and has a
// company (NotAuthorised), a tier above 0 (InvalidQuantity), not fitted already (AlreadyFitted), the
// next tier, at most the offer's, with every prerequisite fitted (NotFittable), and the goods
// (InsufficientStock).
struct UpgradeStation
{
	std::string venueId;
	std::string offerId;
	std::uint32_t tier{0};
};

// The players' command that buys their company a ship of a hull at a station with a dry dock (L48,
// D-208), wherever the company's own ships are. It pays HullPrice, the operator's share of it into the
// station's account and the rest to no one; its price is the buyer's quote, refused when the station's
// has moved from it. The ship is made as provisioning makes the starter, its life support, tanks and
// magazine full, on the smallest free pad it fits, connected to the venue's life support where a
// connection is free, and named as asked, trimmed of spaces, or NextShipName's for a name of nothing
// else. It checks before it writes: the sender's company, the venue and the hull
// (UnknownTarget), a hull for sale (ContentSet::hullsForSale; NotForSale), a dry dock (WrongVenue), a
// private port that denies the company (NotAuthorised), a fleet below company.mostShips
// (LimitReached), a pad the hull fits (NoPadFits) and one free (NoPadFree), a name as Provision's are
// (NameTooLong, NameNotPrintable), the price quoted (InvalidPrice), and it in the company's account
// (InsufficientFunds).
struct BuyShip
{
	std::string venueId;
	std::string hullId;
	std::int64_t price{0};
	std::string name{};
};

// The command that names a ship anew, at once: kRenameShip, a player's for their company's ship, and
// kModerateShipName, an administrator's for any, after which only an administrator may name it again
// (D-213). Its name is what the screens show, so nothing else of the ship changes. It checks before it
// writes: the ship (UnknownTarget), and of a player that their company owns it (NotAuthorised) and no
// administrator has named it (NameLocked); and the name, trimmed of spaces, as Provision's are
// (NameEmpty, NameTooLong, NameNotPrintable).
struct RenameShip
{
	std::string shipId;
	std::string name;
};

// The players' command that sells their company's ship, docked at a station with a dry dock (L48,
// D-208), for ResalePrice, credits no one pays, always below what buying it burned. The ship leaves the
// world with what it is fitted with, the fuel and air aboard and any tote opened for them, and the
// return it holds through a stargate pair is given back (Travel::ReleaseReturn). A record that names it
// afterwards, a closed freight's, keeps its ID, which no other ship is given. It checks before it
// writes: the ship (UnknownTarget), that the sender's company owns it (NotAuthorised), that it is
// docked (NotDocked), which one on its way or under tow is not, not setting out (Travelling), no tank
// of its oxygen being exchanged (InService), a dry dock (WrongVenue), a hull with a price and another
// ship of the company's (NotForSale), and nothing of its own left to settle: cargo, freight or
// passengers aboard,
// arrears, a repair bill, a booking or a freight contract still open, or a raid's claim unpaid
// (Encumbered).
struct SellShip
{
	std::string shipId;
};

// The command by which the principal directing a venue's operator organisation (World::Broker's
// operatorId, Organisation::principalId) posts its venue's whole World::Fees (D-100), charged from the
// next charge: a docking fee paid and an hour charged stay as they were. It checks before it writes:
// the venue (UnknownTarget), a sender who directs its operator, which no one does for an AI-run one
// (NotAuthorised), each pad class of the venue's posted fees named once in their order and every fee
// and rate at least 0 and shares of upgrades and of ships the tuning allows (InvalidQuantity), and an
// arrears rate at most the tuning's usury limit (RateTooHigh).
struct SetFees
{
	std::string venueId;
	World::Fees fees;
};

// The players' command that sets whether a journey from a venue first refuels their company's ship
// (World::Refuel), on until set off. Refuelling buys, at the venue's asks through its book
// (Trade::MakeBuyer) and within the company's account after what the journey still pays, the whole
// totes of the fuel tuning's reaction mass its tanks have room for, straight into them; the totes
// of pellets its magazine needs (PelletTotes) into its hold, as Load would, the hold's room allowing;
// and then fills the magazine from the pellets in its hold, opening a tote at a time (D-108). It checks
// the ship (UnknownTarget) and that the sender's company owns it (NotAuthorised).
struct SetRefuel
{
	std::string shipId;
	bool enabled{true};
};

// The players' command by which their company founds their homeworld (D-110): in a region no one
// governs, the company pays company.foundingPrice into the region's public account, and a new polity
// of the display name, its ID issued, directed by the sender, governs the region from this step. The
// region's population, accounts, condition, knowledge, facilities and projects carry on as they were.
// Where a station of its planet's gates' operator serves the region, the new polity runs those gates
// from then on and its director sets their fares (Travel::SetFareScale; D-132). No command takes a
// governed region's governor away. It checks before it writes: the region and the company
// (UnknownTarget), that the sender's principal owns the company (NotAuthorised), a display name
// (MalformedPayload), a region with no governor (Governed), a sender who directs no region's governor
// yet (AlreadyFounded), the price in the company's account (InsufficientFunds) and room for it in the
// public account (CapacityExceeded). The region records the company gained it (World::Acquired, L87).
// A generated region (L12) is founded as any other, and settled then by StartColony (L42).
struct Found
{
	std::string regionId;
	std::string companyId;
	std::string displayName;
};

// The players' command by which their company buys the decision rights of a region the AI runs (L03,
// D-147), at World::RegionPrice's price for the sender, paid into the region's public account, less
// what the region owes the company in default (World::DebtCounted), which that much of is then paid.
// The polity the sender directs governs it from this step, or a new one named for the company, its ID
// issued, where they direct none; and it takes the planet's gates as founding does. Nothing else
// changes hands: the treasury stays public money, the companies, ships and stations in the region keep
// their owners, and its people, condition, knowledge, facilities, projects, tenders, contracts, wage
// tax, quota and basic income carry on as they stand, the development policy off until the governor
// sets it. It checks before it writes: the region and the company (UnknownTarget), that the sender's
// principal owns the company (NotAuthorised), a region the AI runs (NotForSale), the price no more
// than most (InvalidPrice), the price in the company's account (InsufficientFunds) and room for it in
// the public account (CapacityExceeded). Of two buyers in one step the first accepted buys it. A
// company that gained control of a region on the planet (World::Acquired) fewer than
// company.expansionCooldownDays ago is refused (LimitReached, L87) before the price is checked, so no
// company takes a new planet at once.
struct Buy
{
	std::string regionId;
	std::string companyId;
	std::int64_t most{0};
};

// The players' command by which their company lobbies a government the AI runs to drive its region's
// people at a quota above the normal rate (L14, D-173), for company.lobby.termDays: the company pays
// company.lobby.perPersonDay for each of the region's people for each day of the term, times the share
// of the most push (overwork.maxBps) the quota is, rounded up, into the region's public account, and
// from this step the region works at the quota under a World::Lobbied, until kLobbySystem ends it. The
// company gains no right over the region, and its AI keeps the rest of its policies. It checks before
// it writes: the region and the company (UnknownTarget), that the sender's principal owns the company
// and a region the AI runs, no one's or a player's never lobbied (NotAuthorised), no lobby standing on
// it (LimitReached), a quota above the normal rate (InvalidQuantity) and at most overwork.maxBps
// (RateTooHigh), the price in the company's account (InsufficientFunds) and room for it in the public
// account (CapacityExceeded).
struct Lobby
{
	std::string regionId;
	std::string companyId;
	int quotaBps{0};
};

// The players' command by which their company applies to a polity the AI runs for its licence to buy
// the licensed goods its venues sell (W22b; docs/ships-plan.md, "The licence"): granted at once, the
// company paying licence.feeCredits evenly into the public accounts of the regions the polity governs,
// by region ID, the remainder to the first, or to no one where it governs none. The sender's company
// is the one its principal owns. Refused, writing nothing, for a sender with no company or no such
// polity (UnknownTarget), a polity a player directs (NotAuthorised), a licence held already
// (AlreadyLicensed), the fee more than the company's account holds or a fine it owes the polity
// (InsufficientFunds, D-140), and a treasury with no room for its share (CapacityExceeded).
struct Apply
{
	std::string organisationId;
};

// The command by which a player's polity grants or revokes a company's licence (W22b), sent by the
// polity's director, free. Revoking cancels the company's resting orders of licensed items at the
// polity's venues (Revoke). Refused for no such polity or company (UnknownTarget), a sender who does
// not direct the polity (NotAuthorised), and a grant to a company that owes it a fine
// (InsufficientFunds, D-140).
struct SetLicence
{
	std::string organisationId;
	std::string companyId;
	bool granted{true};
};

// Takes the polity's licence from the company, where it holds one, and cancels its resting orders of
// licensed items at the venues the polity operates (Trade::CancelAt), their escrow returned, so no
// ask fills them later.
void Revoke(
    Jettison::Sim::SimWorld &world, World::Identities &identities, const Content::ContentSet &content,
    const std::string &companyId, const std::string &polityId);

// The players' command by which their company claims one of the scenario's hull grants (W22b;
// docs/ships-plan.md, "A scenario's hull grants"): a ship of the grant's hull at its venue, made as
// provisioning makes the starter, its life support, tanks and magazine full, parked on the smallest
// free pad it fits and connected to the venue's life support where a connection is free; the price
// paid to no one, and the ship named DefaultShipName's for its numeral among the
// company's ships. The sender's company is the one its principal owns; each grant once a company.
// Refused, writing nothing, for a sender with no company or no such grant (UnknownTarget), a grant
// claimed already (AlreadyClaimed), no free pad the hull fits (NoPadFree) and the price more than the
// company's account holds (InsufficientFunds).
struct Claim
{
	std::string grantId;
};

// The players' command by which their company starts building an orbital port on one of the scenario's
// port sites (L05, D-159), Content::VenueDefinition::site, one a region: a region no one governs, one
// the AI runs or one the sender governs (D-016), never another player's. The company pays
// ports.mobilisationBps of ports.cost to no one, never refunded, and the rest is held from its account
// in the site's World::Construction, which must be built within ports.deadlineDays of this step; a
// request it cannot pay for holds nothing. The sender's Corporation, which will operate the port, is
// made then where they direct none, named for the company, its ID issued. It checks before it writes:
// the site and the company (UnknownTarget), that the sender's principal owns the company
// (NotAuthorised), a region another player governs (NotAuthorised), one of a generated system without a
// colony of the company's founded on it (Closed, L90), a site some company holds or has built on, or
// whose region's public port is queued or built (SiteTaken, L85), and the cost in the company's account
// (InsufficientFunds), with its colony's working capital and its kind of world's treasury on a
// generated system (D-184, D-201), held with it and paid in as the port is built. Of two starts in one
// step the first accepted holds the site; a governor who changes later changes nothing of it.
struct StartPort
{
	std::string venueId;
	std::string companyId;
};

// The players' command that delivers a port's goods (L05) from their company's ship docked at a venue
// serving the site's region, one the scenario opens or the origin of an open stargate pair to the
// generated system it is in (L90): of each of ports.inputs aboard, as many totes as the port still
// needs, unloaded into its World::Stock at that venue, the rest staying aboard. Refused, writing
// nothing, for a site or ship the world does not have (UnknownTarget), another's ship (NotAuthorised),
// a site the ship's company does not hold gathering its goods (Closed), a ship not docked (NotDocked)
// or docked at a venue not serving the site's region (WrongVenue), and none of the goods still needed
// aboard (InsufficientStock).
struct DeliverPort
{
	std::string venueId;
	std::string shipId;
};

// The players' command that abandons their company's port before it is built (L05): the site opens
// again and the work done is lost. The credits held for it come back less the share of its work done,
// a colony's working capital whole (L90), and the goods delivered and not yet consumed go to the
// company's stock at the venues they were delivered at; the mobilisation charge does not. Refused for a
// site the world does not have or no company holds (UnknownTarget), one another's company holds
// (NotAuthorised), and one built (Closed).
struct AbandonPort
{
	std::string venueId;
};

// The players' command that places or replaces their company's sealed bid for a public port's operation
// (L85, D-164) while its tender is open: the share of the port's takings, in basis points, it would pay
// the port's region each day, accepted at its step and request order; nothing is reserved, but the
// sender's Corporation, which would run the port, is made where they direct none. Refused,
// writing nothing, for a site or company the world does not have (UnknownTarget), another's company
// (NotAuthorised), a port with no operating tender open, or run at or past its bid close (Closed), a
// share outside 1 to 10,000 (InvalidPrice), and a new bid on a tender with procurement.maxBids
// (LimitReached).
struct BidOperation
{
	std::string venueId;
	std::string companyId;
	std::int64_t shareBps{0};
};

// The host's command that records the running time it has observed its world running (L06, D-160):
// the whole milliseconds since its last observation, which the world's World::RunningClock gains and
// each exclusive World::Concession spends of its term, one spent closing for good, its region open to
// all; and each expedition in flight whose arrival the clock reaches comes out at its target's gate
// (Jettison::Transit::ComeOut) and is commissioned from its arrival, and one whose commissioning the
// clock passes opens, its pair joined (Jettison::Transit::Join), in its ID's order (L09). An
// administrator's only, sent by the host before each flush, so it is journalled with the steps
// it covers and replayed as it ran; a replay reads no clock. Refused for no time (InvalidQuantity).
struct ObserveRunning
{
	std::uint64_t milliseconds{0};
};

// The administrator's command that launches a new world with this many generated regions (L42, D-076),
// sent by the host in the world's first step, so it is journalled and replayed as it ran: systems as
// the frontier's (kFrontierSystem), one after another outward, the last of no more planets than are
// left to make, stopping short once the share of regions no one governs is at the scenario's
// openShare.most. Refused for none or more than kMostLaunchRegions (InvalidQuantity), and in a world
// that has generated a system or has nothing to make one as (Closed).
struct LaunchRegions
{
	std::uint32_t regions{0};
};

inline constexpr std::uint32_t kMostLaunchRegions = 100;

// The players' command by which their company starts an extraction project in a frontier region
// (L06, D-160), its haul received at a venue serving the region that has a station and takes it
// without leave: a public one, or a port the sender's own organisation operates. Exploitation needs
// infrastructure: a region with no concession yet, its port unbuilt, admits none (Closed); while its
// concession is exclusive, only the company granted it (NotAuthorised); once spent, any company. It
// checks before it writes: the region, its deposits and the company (UnknownTarget), that the sender's
// principal owns the company (NotAuthorised), the venue (WrongVenue), and the company's project there
// already (AlreadyQueued). The project's equipment, extraction.inputs, is then delivered
// (DeliverExtraction).
struct StartExtraction
{
	std::string regionId;
	std::string companyId;
	std::string venueId;
};

// The players' command that delivers an extraction project's equipment (L06) from their company's ship
// docked at a venue serving its region, as DeliverPort does a port's: of each of extraction.inputs
// aboard, as many totes as it still needs; all in, they are consumed and it is Working from this step.
// Refused, writing nothing, for a project or ship the world does not have (UnknownTarget), another's
// ship (NotAuthorised), a project of another company or not gathering (Closed), a ship not docked
// (NotDocked) or docked at a venue not serving the region (WrongVenue), and none of the equipment still
// needed aboard (InsufficientStock), and one whose region's concession another company claimed from it
// (NotAuthorised, L30). Once it works (L87), it delivers the tuning's robotItem instead,
// as many totes aboard as still stand in for none of its workers (InsufficientStock for none aboard,
// Closed for none needed or a project exhausted).
struct DeliverExtraction
{
	std::string extractionId;
	std::string shipId;
};

// The players' command by which their company starts a colony on a frontier region no one governs
// (L87), its puppet government to take the display name, or on their own homeworld where no one lives
// (L42), which keeps its government: a Kind::Colony gathering colony.inputs, its
// equipment and life support (DeliverColony). It checks before it writes: the region and the company
// (UnknownTarget), that the sender's principal owns the company (NotAuthorised), a display name
// (MalformedPayload), a frontier region (Closed), no other governor there (Governed), no colony there
// already but one failed or lapsed (AlreadyQueued), and colony.deposit in the company's account
// (InsufficientFunds). Its claim (L110) holds the deposit from the account until it is founded, when
// it comes back whole, or abandoned (AbandonColony) or still gathering colony.deadlineDays on, when it
// lapses: the colony is kept as World::ColonyPhase::Lapsed, its region free to claim, and the deposit
// less colony.chargeBps of it comes back with the goods it was delivered, to the company's stock where
// they were delivered. Of two
// claims on a region in one step the first accepted holds it.
struct StartColony
{
	std::string regionId;
	std::string companyId;
	std::string displayName;
};

// The players' command that delivers a colony's goods (L87) from their company's ship docked at a venue
// serving its region, as DeliverExtraction does a project's equipment. All in, they are consumed and
// the colony is founded in this step: colony.founders people join its region's, and a new polity of its
// display name, its ID issued, directed by the sender, with a puppet's control link to the company
// (World::Puppet), governs the region, whose treasury stays public money. The region records the
// company gained it (World::Acquired). On the sender's homeworld (StartColony) its government governs
// on and no polity is made. Founded on a generated region (L13), in no economy, it delivers
// instead every good a need names, or its terraforming still uses (L90), aboard into its people's
// stock, which they live on and work from. Refused, writing nothing, for a colony or ship the world
// does not have (UnknownTarget), another's ship (NotAuthorised), a colony of another company, failed or
// founded in an economy (Closed), a region another governs since it started (Governed), a ship not
// docked (NotDocked) or docked at a venue not serving the region (WrongVenue), and none of the goods
// still needed aboard (InsufficientStock).
struct DeliverColony
{
	std::string colonyId;
	std::string shipId;
};

// The players' command that abandons their company's colony before it is founded (L110), as its
// deadline lapses it (StartColony). Refused for a colony the world does not have (UnknownTarget), one
// of another's company (NotAuthorised), and one no longer gathering (Closed).
struct AbandonColony
{
	std::string colonyId;
};

// The players' command by which their company funds a stargate expedition (L09, D-163): a pair of
// gates built at the origin, a jump point of the system of the venue its equipment is delivered at,
// one installed there and the other flown to a jump point of the target system, or, with no target jump
// point, to a gate site of its own its carrier makes there as it arrives (L11), "Gate" and the
// expedition's ID, beside a system's pairs already there whoever owns them. Of
// expeditions.services, mobilisationBps is charged to no one, never refunded, and the rest held from
// the company's account with contingencyBps of it more, in the Kind::Expedition's World::Expedition,
// until launch; a request it cannot pay for holds nothing. It checks before it writes: the company,
// the venue and the target system (UnknownTarget), that the sender's principal owns the company
// (NotAuthorised), a venue with its station (WrongVenue), a gate at each jump point, or for a site of
// its own a jump point of the target's to place it as (UnknownTarget), a target another system at least
// expeditions.leastLightYears away (InvalidQuantity), each jump point free of a lane, a link and
// another expedition's gate (SiteTaken), and the services and contingency in the company's account
// (InsufficientFunds). Its preparation pauses at expeditions.deadlineDays from this step unless
// launched, until extended (ExtendExpedition).
//
// A government sponsors one (L88) with companyId empty and regionId its region's, sent by the principal
// directing its governor (NotAuthorised otherwise, an AI's included), paid from the region's public
// account, from a venue serving the region (WrongVenue): its gates public assets, run by the region's
// governor as a lane's are and never its director's company's, and its equipment tendered for
// (Procurement::Publish), the budgets paid from what it holds. A request naming both or neither
// sponsor, or one the world does not have, is UnknownTarget.
struct FundExpedition
{
	std::string companyId;
	std::string venueId;
	std::string jumpPoint;
	std::string targetSystemId;
	std::string targetJumpPoint;
	std::string regionId;
};

// The players' command that delivers an expedition's equipment (L09) from their company's ship docked
// at its venue, as DeliverPort does a port's: of each of expeditions.inputs aboard, as many totes as
// it still needs; all in, they are consumed, and its origin gate is worked from this step. Refused,
// writing nothing, for an expedition or ship the world does not have (UnknownTarget), another's ship
// (NotAuthorised), an expedition of another company or not preparing (Closed), a ship not docked
// (NotDocked) or docked at another venue (WrongVenue), and none of the equipment still needed aboard
// (InsufficientStock).
struct DeliverExpedition
{
	std::string expeditionId;
	std::string shipId;
};

// The players' command that launches their expedition (L09) once its origin gate has been worked
// expeditions.workDays: its services paid from what is held and the rest released to its sponsor, its
// flight quoted and frozen from the systems' galaxy positions, and its carrier sent from the origin
// gate, in no frame (Jettison::Transit::Depart) until the running clock reaches its arrival
// (ObserveRunning). Refused, writing nothing, for an expedition the world does not have
// (UnknownTarget), one whose sponsor the sender does not direct (NotAuthorised), one not building, its
// gate not yet worked or its preparation paused at its deadline (Closed), a flight too long for the
// running clock to count (InvalidQuantity), and services more than it holds, which wait for its cap
// raised (InsufficientFunds, L88).
struct LaunchExpedition
{
	std::string expeditionId;
};

// The players' command by which an expedition's sponsor cancels it before launch (L88, D-163): what it
// holds released to its sponsor's account, its mobilisation and what was paid staying spent, its sites
// free. The equipment delivered stays its sponsor's: a company's moved into its stock at the venue, as
// much as the warehouse there has room for, and the rest, and a government's, held by the expedition;
// a government's open tenders for it are cancelled as the step's tenders run, their budgets to the
// public account, and its awarded ones run on, delivering into it. Refused, writing nothing, for an
// expedition the world does not have (UnknownTarget), one whose sponsor the sender does not direct
// (NotAuthorised), and one launched or cancelled (Closed).
struct CancelExpedition
{
	std::string expeditionId;
};

// The players' command by which an expedition's sponsor extends its paused preparation (L88, D-163):
// one not launched by its deadline pauses, its origin gate's work and its launch with it, until this
// sets the deadline expeditions.deadlineDays from now and its work on from where it paused, with no
// other penalty. Refused, writing nothing, for an expedition the world does not have (UnknownTarget),
// one whose sponsor the sender does not direct (NotAuthorised), and one not paused (Closed).
struct ExtendExpedition
{
	std::string expeditionId;
};

// The players' command by which an expedition's sponsor raises its cap (L88, D-163): whole credits
// moved from its sponsor's account into what it holds, for a payment it cannot cover, its launch's
// services or a government's tender's budget, which waits for this; nothing is borrowed. Refused,
// writing nothing, for an expedition the world does not have (UnknownTarget), one whose sponsor the
// sender does not direct (NotAuthorised), one launched or cancelled (Closed), credits below 1 or more
// than it can hold (InvalidQuantity), and an account short of them (InsufficientFunds).
struct RaiseExpeditionCap
{
	std::string expeditionId;
	std::int64_t credits{0};
};

// The players' command by which an expedition's sponsor bars companies from both gates of its pair
// (L10, D-163), replacing the list: each refused a crossing it holds no return for, as the journeys
// after it start (Travel::Travel), and its NPC traders' routes through the pair with it. Refused,
// writing nothing, for an expedition or a company the world does not have, or one named twice
// (UnknownTarget), and an expedition whose sponsor the sender does not direct (NotAuthorised).
struct SetPairBans
{
	std::string expeditionId;
	std::vector<std::string> banned;
};

// The players' command by which an expedition's sponsor takes its launched pair out of service for so
// many running hours from now (L10, D-163), or, for 0, back into service at once: an outage, counted on
// the running clock, so a server stopped pauses it. Out of service, a journey through the pair is
// refused Closed as it starts, and one already under way waits at the gate, every fare, return and
// supply kept; a pair commissioned during it is Blocked, opened as it ends (ObserveRunning). Refused,
// writing nothing, for an expedition the world does not have (UnknownTarget), another's
// (NotAuthorised), one not launched (Closed), and hours not finite, below 0 or past a century
// (InvalidQuantity).
struct SetPairOutage
{
	std::string expeditionId;
	double hours{0.0};
};

// The players' command by which a ship's company hauls a moongate pair out to a planet with none (L35,
// D-169): the ship, docked at a venue of the planet's system, carries the tuning's moongates.inputs,
// consumed, and its company pays moongates.services. Two gate sites are made, one over each planet, 60
// km past its last gate, joined as a link (Jettison::Transit::Join) of the planets' usual passage, each
// with a fare at 1 for the moongates' kind, owned by the company, which no organisation operates, so
// its principal sets it (Travel::SetFareScale). It is built in the step the command runs. Refused,
// writing nothing, for a ship, planet or partner the system does not have, a scenario without
// moongates, or a partner with no moongate to join (UnknownTarget), a ship not its sender's
// (NotAuthorised), not docked (NotDocked), the same planet twice (InvalidQuantity), a planet that has a
// moongate already or whose gate's name is taken (SiteTaken), a company short of the services
// (InsufficientFunds) and a hold short of the kit (InsufficientStock).
struct HaulMoongate
{
	std::string shipId;
	std::string planetId;
	std::string partnerPlanetId;
};

// The name of the gate a haul makes over the planet, for the one it leads to: what the pair's fares are
// posted by, and all a viewer is told of it.
std::string MoongateName(std::string_view planet, std::string_view toward);

// The totes of pellets a refuel buys for a magazine of the capacity, holding so much, with so much more
// aboard, all in kilograms: those that fit whole, or below the tuning's magazineFillShare as many as
// fill it, the last opened for what is left. What a refuel and a policy's estimate of one both go by.
std::uint64_t PelletTotes(
    const Content::FuelTuning &tuning, double capacity, double held, double aboard,
    double kilogramsPerTote);

// What a ship's upgrade or a ship costs its buyer, and the part of it that goes to the station's
// operator.
struct UpgradeCharge
{
	std::int64_t price{0};
	std::int64_t share{0};

	bool operator==(const UpgradeCharge &) const = default;
};

// What a tier of a ship's offer costs at a station with the upgrades, its operator taking the share
// (World::Fees::upgradeShareBps, D-206). Its list price is the offer's cost, less
// stations.refitDiscountBps of it, rounded down, at a station with refit docks. The share is of the
// list price, to the nearest credit, a half up, and what is left of the list price at the tuning's
// default share is added to it whatever the share: at the default the price is the list price. What
// Upgrade charges, and what a readout is to show.
UpgradeCharge UpgradePrice(
    const Content::ContentSet &content, const Content::OfferDefinition &offer,
    std::span<const World::Fitting> station, int shareBps);

// What a hull for sale costs at a station whose operator takes the share of ships
// (World::Fees::shipShareBps): its price as an offer's list price is charged, the refit docks' discount
// never off it (D-208). What BuyShip charges.
UpgradeCharge HullPrice(
    const Content::ContentSet &content, const Content::ShipClassSpec &hull, int shareBps);

// What a dry dock pays for a ship of a hull for sale with the systems fitted: stations.resaleBps of the
// list price of its hull and of each tier an offer sells, each rounded down, whatever the station's
// share. What SellShip pays.
std::int64_t ResalePrice(
    const Content::ContentSet &content, const Content::ShipClassSpec &hull,
    std::span<const World::Fitting> fitted);

inline constexpr std::string_view kClaim = "Manifest.Company.Claim";
inline constexpr std::string_view kProvision = "Manifest.Company.Provision";
inline constexpr std::string_view kApply = "Manifest.Company.Apply";
inline constexpr std::string_view kSetLicence = "Manifest.Company.SetLicence";
inline constexpr std::string_view kFound = "Manifest.Company.Found";
inline constexpr std::string_view kBuy = "Manifest.Company.Buy";
inline constexpr std::string_view kLobby = "Manifest.Company.Lobby";
inline constexpr std::string_view kLoad = "Manifest.Company.Load";
inline constexpr std::string_view kUnload = "Manifest.Company.Unload";
inline constexpr std::string_view kRefill = "Manifest.Company.Refill";
inline constexpr std::string_view kReplace = "Manifest.Company.Replace";
inline constexpr std::string_view kExchange = "Manifest.Company.Exchange";
inline constexpr std::string_view kUpgrade = "Manifest.Company.Upgrade";
inline constexpr std::string_view kUpgradeStation = "Manifest.Company.UpgradeStation";
inline constexpr std::string_view kBuyShip = "Manifest.Company.BuyShip";
inline constexpr std::string_view kSellShip = "Manifest.Company.SellShip";
inline constexpr std::string_view kRenameShip = "Manifest.Company.RenameShip";
inline constexpr std::string_view kModerateShipName = "Manifest.Company.ModerateShipName";
inline constexpr std::string_view kSetFees = "Manifest.Company.SetFees";
inline constexpr std::string_view kSetRefuel = "Manifest.Company.SetRefuel";
inline constexpr std::string_view kStartPort = "Manifest.Company.StartPort";
inline constexpr std::string_view kDeliverPort = "Manifest.Company.DeliverPort";
inline constexpr std::string_view kAbandonPort = "Manifest.Company.AbandonPort";
inline constexpr std::string_view kBidOperation = "Manifest.Company.BidOperation";
inline constexpr std::string_view kObserveRunning = "Manifest.Company.ObserveRunning";
inline constexpr std::string_view kLaunchRegions = "Manifest.Company.LaunchRegions";
inline constexpr std::string_view kStartExtraction = "Manifest.Company.StartExtraction";
inline constexpr std::string_view kDeliverExtraction = "Manifest.Company.DeliverExtraction";
inline constexpr std::string_view kStartColony = "Manifest.Company.StartColony";
inline constexpr std::string_view kDeliverColony = "Manifest.Company.DeliverColony";
inline constexpr std::string_view kAbandonColony = "Manifest.Company.AbandonColony";
inline constexpr std::string_view kFundExpedition = "Manifest.Company.FundExpedition";
inline constexpr std::string_view kDeliverExpedition = "Manifest.Company.DeliverExpedition";
inline constexpr std::string_view kLaunchExpedition = "Manifest.Company.LaunchExpedition";
inline constexpr std::string_view kCancelExpedition = "Manifest.Company.CancelExpedition";
inline constexpr std::string_view kExtendExpedition = "Manifest.Company.ExtendExpedition";
inline constexpr std::string_view kRaiseExpeditionCap = "Manifest.Company.RaiseExpeditionCap";
inline constexpr std::string_view kSetPairBans = "Manifest.Company.SetPairBans";
inline constexpr std::string_view kSetPairOutage = "Manifest.Company.SetPairOutage";
inline constexpr std::string_view kHaulMoongate = "Manifest.Company.HaulMoongate";

// The system, by the name the step's table gives it: after manifest.travel, it lets go of the
// life-support connection of each ship no longer docked at its venue, connects each docked ship while
// the venue has a connection free (Content::VenueDefinition::lifeSupportCapacity), in entity order,
// and draws each unconnected ship's step of use from its own tanks and cartridges, in order: the
// tuning's rates times everyone aboard, passengers too, never more than is left (D-046, D-094).
inline constexpr std::string_view kLifeSupportSystem = "manifest.lifeSupport";

// The system after it that prices each venue whose operator no principal directs (D-100), as each
// simulation day's last step ends: its World::Pricing level, in basis points of the tuning's defaults,
// rises by charges.pricing's stepBps when more of its station's pads (display pads aside) are taken
// than raiseAboveBps of them and falls by it when fewer than lowerBelowBps are, within minLevelBps to
// maxLevelBps, and each of its World::Fees is then the default at that level, to the nearest credit,
// the arrears rate the default's.
inline constexpr std::string_view kPricingSystem = "manifest.pricing";

// The ports' system after it (L05), before the berths and observation: in the scenario's order of its
// port sites, a construction not built by its deadline closes as AbandonPort leaves it; one Gathering
// whose Stock holds all of ports.inputs has them consumed, all at once, and is Working from that step;
// and one Working ports.workDays is Built, the credits held for it spent, its station made
// (Travel::OpenStation) and operated by the Corporation its company's principal directs (StartPort), on
// booking terms that deny no one and add no premium (L04). Building is once: a station already made is
// not made again. As each day's last step ends, a port built pays its company its venue's account's
// takings (L115), less the docking fees a breach could still refund. A port built in a frontier region
// with no concession grants one there (L06, D-160) to its company, for concessions.termHours of running
// time from the running clock's present count. A site whose region's public port project is Done (L85,
// D-164) has its station made, unless it is there, run by the region's government on such terms, and a
// World::Operation on its market. As each day's last step ends, each public port in turn: its operator
// pays the region the share it owes (due), or is in default, its security forfeit for the share of its
// term left, rounded down, and the rest returned; a term that ends then ends, its security returned;
// the venue's account's takings go to the operator, which then owes shareBps of them, rounded to the
// nearest, a half up, or to the region's public account; and with no operator its operation's tender
// opens for ports.operation.bidDays, or at its bid close goes to the highest share, then the earliest
// accepted, then the company's ID, whose company can lock ports.operation.security, its Corporation
// running the port for ports.operation.termDays, or opens again. A new operator, or the region's
// government again, starts on terms that deny no one and add no premium.
inline constexpr std::string_view kPortSystem = "manifest.ports";

// The extraction system after it (L06, D-160), before the berths: as each simulation hour's last step
// ends, each Working extraction project, in ID order, not idle receives the haul in transit into its
// company's Stock at its venue, as far as the warehouse has room, sends what is on the surface into
// transit, and takes up to extraction.totesPerHour from its region's reserves, in item order, to the
// surface. That last needs labour (L87): extraction.workers less those its robots stand in for, hired
// from its region's people not hired that hour by a project before it, their wages paid from its
// company's account, the region's wage tax withheld for its treasury and the rest to its households;
// short of people or of the wages, it takes nothing that hour. One whose reserves are gone with nothing
// left on the surface or in transit is Exhausted. As each day's last step ends, each Working project
// then pays extraction.upkeep from its company's account for the day to come, or is idle through it.
// Before the projects at each day's end, an exclusive concession whose holder's player directs the
// region's governor passes, for the rest of its term, to the region's creditor with first claim
// (World::Claimant, L30, D-204); the project of the company that lost it receives its haul and then
// stands still, at no cost, until the term ends.
inline constexpr std::string_view kExtractionSystem = "manifest.extraction";

// The colonies' system after it (L87), before the berths: in ID order, each gathering colony at its
// deadline lapses (L110, StartColony), and as each day's last step ends, each founded colony whose
// region's households went without no more than colony.shortShare of any need since the last day's end
// grows its region's people by colony.growthPerDay, and one short of more through colony.failDays days
// in a row fails (L110): its people gone, its region empty and governed by none, free to claim again,
// but its founder's homeworld (L42), which they govern still, and the colony kept as
// World::ColonyPhase::Failed. No other region's people change.
inline constexpr std::string_view kColonySystem = "manifest.colonies";

// The lobbies' system after it (L14, D-173), before the berths: as each day's last step ends, each
// region's World::Lobbied, in the regions' ID order, ends where a player now directs the region, its
// quota left to them, or where its term has run or its people's happiness is below
// company.lobby.resistHappiness, its quota back at the normal rate.
inline constexpr std::string_view kLobbySystem = "manifest.lobbies";

// The frontier's system (L12, D-167), the step's last, after the berths and the observation: as the
// last step of every frontier.intervalDays ends, while the world has fewer people than
// frontier.peoplePerShip for each ship, it generates a star system at the map's edge from the world's
// seed and the count of those generated, its frame, gate sites and gates and an empty frontier region
// on each of its planets published in that step (Space::GeneratedSystem); none in a world whose content
// has no jump point over a planet to make one as. In a scenario with an openShare (L42, D-076) it
// generates more while the share of regions no one governs is below openShare.least,
// frontier.mostSystems in all as one interval ends, the crowd's among them.
inline constexpr std::string_view kFrontierSystem = "manifest.frontier";

// The system after it that charges the berth fee (D-097, D-100): as each simulation hour's last step
// ends, each company first pays what its account holds of the fines it owes (World::Debts, D-140), as a
// day ends grown by a day's interest at charges.arrearsRateBps. Then each ship docked then, in entity
// order, pays its World::Arrears and its venue's World::Fees, the berthPerHour of its fee class
// (Content::FeeClass) and berthPerOccupantHour for everyone aboard while it is connected
// to the venue's life support, from its company's account to its venue's, as far as the one holds and
// the other has room, what is left owed carried as its arrears from the step it began, the fee added to
// the charges of the lot its World::Job has aboard. As each day's last step ends, first, the arrears
// grow by a day's interest at the venue's arrearsRateBps, at most the tuning's usury limit.
//
// A ship docked on its booking's visit (L04, World::Booking) pays its service hours from the booking
// instead, at the price it was accepted at, until they are served and it closes Served; one whose
// booking includes life support the venue has not connected it to closes Breached first, and pays the
// hour as any other. Before the ships, an open booking whose arrival window has passed closes Missed,
// and one whose ship has left the venue it docked at closes Served (World::Close).
inline constexpr std::string_view kBerthSystem = "manifest.berths";

inline constexpr std::uint32_t kVersion = 1;

// The payloads, with Reflect, and the command types. Safe to call again.
void RegisterTypes();

// Registers the commands with the requests, the life-support, pricing, ports, extraction, colonies,
// lobbies and berth systems after manifest.travel, the ships' holds with the identities
// (World::Identities::SetHolds), and their refuelling with the fleet (Travel::Fleet::SetRefueller,
// SetRefuel). The identities, the fleet and the content, whose scenario they run on, must outlive the
// world. Throws std::invalid_argument for a content set with no scenario selected.
void RegisterCommands(
    Jettison::Sim::SimWorld &world, Command::Requests &requests, World::Identities &identities,
    Travel::Fleet &fleet, const Content::ContentSet &content);
} // namespace Manifest::Company
