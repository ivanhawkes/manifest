#pragma once

#include <entt/entity/fwd.hpp>

#include <cstdint>
#include <string_view>
#include <vector>

#include <manifest/content/Content.h>

namespace Jettison::Sim
{
class SimWorld;
}

namespace Manifest::World
{
class Identities;
struct Account;
struct Hauled;

// What that many totes of the item are worth at its base price, in credits; 0 for an item the content
// does not have.
double BaseWorth(const Content::ContentSet &content, std::string_view itemId, std::uint64_t totes);

// The handling rate the company's ships pay at the venue (L49, D-220), in basis points of the goods'
// base worth: the one its operator posts, and 0 where the company's own player directs the operator, as
// a charge between them moves nothing.
int HandlingBps(
    const entt::registry &registry, const Identities &identities, std::string_view venueId,
    std::string_view companyId);

// What handling or hauling goods of that base worth costs at the rate, rounded up to whole credits.
std::int64_t ChargeOf(double worth, int rateBps);

// Charges the docked ship's company for that many totes of the item moved between its hold and the
// venue's warehouse, either way, once a move: from its account to the venue's, what the account lacks
// owed as the ship's Arrears there, so no goods are ever refused for it.
void PayHandling(
    Jettison::Sim::SimWorld &world, const Identities &identities, const Content::ContentSet &content,
    entt::entity ship, std::string_view itemId, std::uint64_t totes);

// The haul's rate to the company at the venue, in basis points of its goods' base worth: the one the
// operator posts, and the crew's wages alone where the company's own player directs the operator.
int HaulBps(
    const entt::registry &registry, const Identities &identities, const Content::ContentSet &content,
    std::string_view venueId, std::string_view companyId);

// Takes a haul's charge from its goods' owner's account, once, as they set out: the crew's share of it,
// crewBps of the rate it was charged at, to the region's people as their wages, the region's wage tax
// withheld, and the rest to the venue. The account must hold the charge.
void PayHaul(
    Jettison::Sim::SimWorld &world, const Identities &identities, const Content::ContentSet &content,
    std::string_view venueId, std::string_view regionId, Account &payer, std::int64_t charge,
    int haulBps);

// The goods of the item at the venue among those listed, null for none.
const Hauled *FindHauled(
    const std::vector<Hauled> &goods, std::string_view venueId, std::string_view itemId);

// Those goods, listed in their place with none where they are not; Settled takes out those left with
// none.
Hauled &HauledAt(std::vector<Hauled> &goods, std::string_view venueId, std::string_view itemId);
void Settled(std::vector<Hauled> &goods);
} // namespace Manifest::World
