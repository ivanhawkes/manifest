#pragma once

#include <jettison/sim/SimWorld.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include <manifest/content/Content.h>
#include <manifest/world/Identities.h>

namespace Manifest::World
{
// Registers the hosted components, in the order that is the save's, and adds the Identities
// service, which the world owns and the returned reference reaches for the world's lifetime.
// RegisterTypes must have run.
Identities &RegisterWorld(Jettison::Sim::SimWorld &world);

// The selected scenario's organisations, then its regions, each with its Knowledge and Facilities and
// followed by its public and household accounts, its households' goods, its employer with its account
// and its projects, each Tendering with no stock, then its venues, each a
// broker holding the venue's stock, the broker's account with the authored treasury and the venue's
// empty account, in the scenario's order, so the same content creates the same entities. Throws
// std::invalid_argument for a content set with no scenario selected, or a world that already holds any
// of them.
void CreateInitialState(
    Jettison::Sim::SimWorld &world, Identities &identities, const Content::ContentSet &content);

// The ID of the principal who directs the region's governor: empty for a governor no player directs,
// an AI's; none for a region no one governs, or governed by an organisation the world does not hold.
std::optional<std::string_view> DirectorOf(
    const entt::registry &registry, const Identities &identities, const Region &region);

// Whether the principal directs the company that owns the ship, which the world must hold, as the
// company must.
bool Owns(
    const entt::registry &registry, const Identities &identities, std::string_view principalId,
    entt::entity ship);

// The regions whose governor the principal directs.
std::size_t GovernedBy(
    const entt::registry &registry, const Identities &identities, std::string_view principalId);

// What the region's decision rights cost the principal (D-147), by the identities' RegionPrice tuning:
// creditsPerPersonRank for each of its people for each rank of the mean of its skills' ranks, 1 where
// it knows none, less mostUnhappyDiscount of it at no happiness and nothing at 100, times
// portfolioGrowth for each of the regions the principal governs already (GovernedBy, which a caller
// quoting many regions counts once), rounded to the nearest credit and held within half the ledger's
// int64. None for a region no one governs or a player governs, which are not for sale, and none at all
// while the tuning is unset.
std::optional<std::int64_t> RegionPrice(
    const entt::registry &registry, const Identities &identities, entt::entity region,
    std::size_t governed);
} // namespace Manifest::World
