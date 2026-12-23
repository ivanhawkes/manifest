#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include <jettison/sim/SimWorld.h>

#include <manifest/command/Requests.h>
#include <manifest/content/Definitions.h>
#include <manifest/world/Identities.h>
#include <manifest/world/State.h>

namespace Manifest::Trade
{
// The credit companies lend regions (L30, D-204; docs/economy.md, "Credit"): World::Borrowing.

// The command by which a company offers a region credit, its essentials bought with it as its own funds
// fall short: at most limit owed, in whole credits, at a yearly rate in basis points, the lender's
// account paying each loan as it is drawn and lending nothing it does not hold. Sent again it changes
// the offer, and a limit of 0 withdraws it at the rate it had, what is owed staying owed. Refused,
// writing nothing, for a region the world does not have, or one withdrawn from that the company lends
// nothing (UnknownTarget), a sender who directs no company (NotAuthorised), a limit or a rate below 0
// (InvalidQuantity), a rate past charges.maxArrearsRateBps (RateTooHigh) or, while it is owed anything,
// above the one it lent at (Closed), and one more than World::kMostCreditLines (LimitReached).
struct OfferCredit
{
	std::string regionId;
	std::int64_t limit{0};
	int rateBps{0};
};

inline constexpr std::string_view kOfferCredit = "Manifest.Trade.OfferCredit";

Command::Result CreditOffered(
    entt::registry &registry, const World::Identities &identities,
    const Content::TuningDefinition &tuning, const std::string &companyId, const OfferCredit &offer);

// What the region's creditors would lend it now, in whole credits: each line's limit less what it is
// owed, as far as its company's account holds it. Nothing while any debt of the region's is in default.
std::int64_t CreditRoom(
    const entt::registry &registry, const World::Identities &identities, const std::string &regionId);

// Lends the region credits above 0 into its HouseholdAccount or PublicAccount, from the cheapest line
// first and of equals the first offered. Whether it did: all of them, or none for more than CreditRoom.
bool Borrow(
    Jettison::Sim::SimWorld &world, const World::Identities &identities, const std::string &regionId,
    World::Kind account, std::int64_t credits);

// Pays the region's creditors their share of the tax its treasury has just been paid, the oldest debt
// first: credit.repayShareBps of it, or defaultShareBps while any is in default, and nothing while its
// people went short in their last interval.
void RepayCredit(
    Jettison::Sim::SimWorld &world, const World::Identities &identities,
    const Content::CreditTuning &tuning, const std::string &regionId, std::int64_t tax);

// The region's debts as a day of so many steps ends: a day's interest on each, then a debt whose period
// of credit.graceDays ends is judged. One smaller than at some day's end within it begins another
// period. One no smaller is paid in full if its people are fed and its treasury holds it and what is
// kept back, and is otherwise in default until it is paid.
void SettleCredit(
    Jettison::Sim::SimWorld &world, const World::Identities &identities,
    const Content::TuningDefinition &tuning, const std::string &regionId, std::uint64_t daySteps,
    std::int64_t kept);
} // namespace Manifest::Trade
