#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include <jettison/sim/SimWorld.h>

#include <manifest/command/Requests.h>
#include <manifest/content/Content.h>
#include <manifest/world/Identities.h>

// Freight contracts (L18, D-174): a company posts goods to be carried between two venues and companies
// bid to carry them, on a tender's lifecycle (D-101, docs/governance.md, "A tender's life") with the
// shipper in the region's place: its goods and its most fee are reserved as it posts, the lowest bid
// wins at the bid close and locks a performance security, the carrier collects the goods from its ship
// docked at the origin and delivers them docked at the destination, paid for each tote delivered, and
// a contract short of its totes at the delivery close, or abandoned, is in default.
namespace Manifest::Freight
{
// The players' command that posts goods for carriage, sent by the principal of the shipper's company:
// totes of an item from its warehouse holding at the origin venue, and the most fee it will pay, in
// whole credits, moved from its account into the contract's own, with whole days of bid and delivery
// windows within procurement's bounds. Refused, writing nothing, for a company or venue the world does
// not have (UnknownTarget), another's company (NotAuthorised), the same venue at both ends or a port
// site no company has built (WrongVenue), no totes, more than a warehouse holds or a window out of
// bounds (InvalidQuantity), a fee below a credit (InvalidPrice), a company with
// procurement.maxOpenTenders freight contracts not yet closed (LimitReached), fewer totes available at
// the origin (InsufficientStock) and an account short of the fee (InsufficientFunds).
struct Post
{
	std::string companyId;
	std::string itemId;
	std::string originId;
	std::string destinationId;
	std::uint64_t totes{0};
	std::int64_t fee{0};
	std::uint32_t bidDays{0};
	std::uint32_t deliveryDays{0};
};

// The players' command that cancels an open freight contract before its bid close, its goods back in
// the shipper's holding at the origin, its fee in its account and its bids dropped. Refused for a
// contract the world does not have (UnknownTarget), another's (NotAuthorised), one closed or run at or
// past its bid close (Closed), and goods the origin's warehouse has no room to take back
// (CapacityExceeded).
struct Cancel
{
	std::string freightId;
};

// The players' command that places or replaces a company's sealed bid on an open freight contract: the
// fee it will carry the goods for, from 1 to the shipper's most, with no goods or money reserved. A new
// bid gives revision 0, a replacement the bid's current revision. Refused, writing nothing, as
// Procurement::Bid is, but with no influence to pay.
struct Bid
{
	std::string freightId;
	std::string companyId;
	std::int64_t fee{0};
	std::uint64_t revision{0};
};

// The players' command that withdraws a company's bid before the bid close, refused as
// Procurement::Withdraw.
struct Withdraw
{
	std::string freightId;
	std::string companyId;
};

// The players' command that takes goods aboard for the carrier, from its ship docked at the origin:
// at most the totes not yet collected and the hold's free room, which the goods then take until
// they are delivered or the contract ends. The first collection fixes the contract's ship. Refused,
// writing nothing, for a contract or ship the world does not have (UnknownTarget), a ship of another
// company than the carrier, or another than the contract's (NotAuthorised), a contract not awarded,
// run at or past its delivery close or with every tote collected (Closed), a ship not docked
// (NotDocked) or docked elsewhere than the origin (WrongVenue), and a hold with no room
// (CapacityExceeded).
struct Collect
{
	std::string freightId;
	std::string shipId;
};

// The players' command that delivers the goods aboard from the contract's ship docked at the
// destination, into the shipper's holding there, at most the room its warehouse has, the rest staying
// aboard. Each delivery pays the carrier what it adds to World::Owed from the contract's account; the
// last fulfils the contract and returns the bond. Refused as Collect is, and for no goods aboard
// (InsufficientStock) and no room for a tote (CapacityExceeded).
struct Deliver
{
	std::string freightId;
	std::string shipId;
};

// The players' command that abandons the carrier's contract, in default at once. Refused for a contract
// the world does not have (UnknownTarget), another company's (NotAuthorised), and one not awarded or
// run at or past its delivery close (Closed).
struct Abandon
{
	std::string freightId;
};

inline constexpr std::string_view kPost = "Manifest.Freight.Post";
inline constexpr std::string_view kCancel = "Manifest.Freight.Cancel";
inline constexpr std::string_view kBid = "Manifest.Freight.Bid";
inline constexpr std::string_view kWithdraw = "Manifest.Freight.Withdraw";
inline constexpr std::string_view kCollect = "Manifest.Freight.Collect";
inline constexpr std::string_view kDeliver = "Manifest.Freight.Deliver";
inline constexpr std::string_view kAbandon = "Manifest.Freight.Abandon";
inline constexpr std::uint32_t kVersion = 1;

// The freight system, by the name the step's table gives it: after manifest.tenders and before
// manifest.economy. Each awarded contract whose delivery close it is, in ID order, ends in default, as
// Abandon ends it; then each open contract whose bid close it is, in ID order, is awarded to its lowest
// bid, then the earliest accepted, then its company's ID, whose company can fund the bond,
// procurement's rate of the fee rounded up, the delivery window running from the step; with none it
// closes unawarded, its goods and fee returned. Its bids are dropped either way, and each shipper keeps
// its last procurement.keptClosed closed contracts.
inline constexpr std::string_view kFreight = "manifest.freight";

void RegisterTypes();

// Registers the commands and kFreight, after Procurement::Register has added kTenders.
void Register(
    Jettison::Sim::SimWorld &world, Command::Requests &requests, World::Identities &identities,
    const Content::ContentSet &content);
} // namespace Manifest::Freight
