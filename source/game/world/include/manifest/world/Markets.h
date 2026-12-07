#pragma once

#include <entt/entity/registry.hpp>

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <manifest/world/Identities.h>
#include <manifest/world/State.h>

namespace Manifest::World
{
// The venue's market as it stands (docs/trading.md, "Market observations"), observed at the step, its
// sales window the steps before it: for each of the goods, in their order, each side's best
// kReportLevels prices and the totes resting at each, the totes sold since the window began and its
// last sale. The world must hold the venue's Market.
Report Capture(
    const entt::registry &registry, const Identities &identities, std::string_view venueId,
    std::span<const std::string> itemIds, std::uint64_t observed, std::uint64_t windowSteps);

// What a player knows of the markets: each venue's published report (Reports), and in its place a live
// one wherever a ship of theirs is docked. It refers to the world's reports, which must outlive it and
// not change meanwhile.
struct Markets
{
	const Reports *pPublished{nullptr};
	std::vector<Report> live{};

	// The live report where there is one, the published one where not; null for a venue with none.
	const Report *Find(std::string_view venueId) const;
};

// The player's, a live report captured for each venue a ship of their company is docked at, observed at
// the step. None for a principal the world does not have, or a world with no reports published.
Markets MarketsFor(
    const entt::registry &registry, const Identities &identities, std::string_view principalId,
    std::uint64_t observed);
} // namespace Manifest::World
