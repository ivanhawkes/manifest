#pragma once

#include <entt/entity/registry.hpp>

#include <cstdint>
#include <functional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <manifest/world/Identities.h>
#include <manifest/world/State.h>

namespace Manifest::World
{
// The book's orders by venue and item, in the registry's context once BooksOf has listed them, kept as
// each order is made and retired, so a reader takes one market's orders and not the whole book's. Not
// saved: a world just loaded has none until BooksOf lists its book again.
struct Books
{
	// Hashed, not ordered: a reader finds one market, and nothing walks them all.
	template <typename Value>
	using ByText = std::unordered_map<std::string, Value, TextHash, std::equal_to<>>;
	ByText<ByText<std::vector<entt::entity>>> orders;

	// Every order by its expiresStep, 0 for none, so the sweep and its next step read the soonest and
	// not the whole book. Kept as an order is made, replaced, patched and retired: a write to an
	// order's expiresStep through a plain reference leaves it behind.
	std::set<std::pair<std::uint64_t, entt::entity>> expiries;
};

// The world's Books, listed from its orders the first time and kept from then on.
Books &BooksOf(entt::registry &registry);

// The market's orders, by entity, in no order.
std::span<const entt::entity> Listing(
    entt::registry &registry, std::string_view venueId, std::string_view itemId);

// The same of a registry whose Books are kept already (BooksOf), read from several threads at once.
std::span<const entt::entity> Listing(
    const entt::registry &registry, std::string_view venueId, std::string_view itemId);

// The venue's market as it stands (docs/trading.md, "Market observations"), in its star system's frame,
// observed at the step, its sales window the steps before it: for each of the goods, in their order,
// each side's best kReportLevels prices and the totes resting at each, the totes companies bought and
// sold since the window began and over kDayWindows of them, and its last sale. The world must hold the
// venue's Market. It reads the venue's orders from the Books where the world keeps them, and every
// order where it does not yet, as one just loaded.
Report Capture(
    const entt::registry &registry, const Identities &identities, std::string_view venueId,
    std::uint64_t system, std::span<const std::string> itemIds, std::uint64_t observed,
    std::uint64_t windowSteps);

// What a player knows of the markets: each venue's published report (Reports), the latest in a system a
// ship of theirs is in and the oldest kept in any other, in its place one their company bought that was
// observed later (BoughtReports), and a live one wherever a ship of theirs is docked. It refers to the
// world's reports, which must outlive it and not change meanwhile.
struct Markets
{
	const Reports *pPublished{nullptr};
	std::vector<Report> live{};

	// The player's companies' bought reports, by venue ID.
	std::vector<Report> bought{};

	// The star systems' frames their ships are in.
	std::vector<std::uint64_t> systems{};

	// The live report where there is one, else the bought one where it was observed after the published
	// one, else the published one; null for a venue with none.
	const Report *Find(std::string_view venueId) const;

	// The published report the player reads, by their ships' systems; null for a venue with none.
	const Report *Published(std::string_view venueId) const;
};

// The player's, a live report captured for each venue a ship of their company is docked at, observed at
// the step. None for a principal the world does not have, or a world with no reports published.
Markets MarketsFor(
    const entt::registry &registry, const Identities &identities, std::string_view principalId,
    std::uint64_t observed);

// Drops the bought reports that every published one a player may read of their venue is as new as, and
// a company's component when none is left, as the step ends.
void DropBought(entt::registry &registry);
} // namespace Manifest::World
