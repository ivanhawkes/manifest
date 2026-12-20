#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include <manifest/command/Requests.h>
#include <manifest/content/Content.h>
#include <manifest/world/Identities.h>
#include <manifest/world/State.h>

// The sealed auction a region's tenders and a company's freight contracts are both awarded by (D-101,
// D-174): its World::Bid, whose tenderId is the ID of either.
namespace Manifest::Procurement
{
// Whether the actor is the company's principal: UnknownTarget for a company the world does not have,
// NotAuthorised for another's.
Command::Result Bidder(
    const entt::registry &registry, const World::Identities &identities, const Command::Actor &actor,
    const std::string &companyId);

// Whether the company may place a bid of the revision: StaleRevision for one that is not its held bid's,
// 0 with none held, and LimitReached for a first bid past the tuning's maxBids.
Command::Result MayBid(
    const entt::registry &registry, const World::Identities &identities, std::uint32_t maxBids,
    const std::string &tenderId, const std::string &companyId, std::uint64_t revision);

// Places the bid, or replaces its company's held one, at the next revision, its influence added to what
// the company has paid.
void PlaceBid(entt::registry &registry, World::Identities &identities, World::Bid bid);

// Takes the company's bid out: UnknownTarget with none.
Command::Result WithdrawBid(
    entt::registry &registry, World::Identities &identities, const std::string &tenderId,
    const std::string &companyId);

void DropBids(entt::registry &registry, World::Identities &identities, const std::string &tenderId);

// What an auction came to; no company with no winner.
struct Awarded
{
	World::Award award{World::Award::NoBids};
	std::string companyId;
	std::int64_t total{0};
	std::int64_t bond{0};
};

// Closes an auction: to its lowest score, then its earliest accepted, then its company's ID, whose
// company can fund the bond on its total. Its bids are dropped, won or not; the bond is the caller's to
// take.
Awarded CloseBids(
    entt::registry &registry, World::Identities &identities, const Content::ProcurementTuning &tuning,
    const std::string &tenderId, const std::function<std::int64_t(const World::Bid &)> &score);
} // namespace Manifest::Procurement
