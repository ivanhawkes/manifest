#include <manifest/world/Markets.h>

#include <algorithm>
#include <functional>

#include <jettison/core/Assert.h>

namespace Manifest::World
{
Report Capture(
    const entt::registry &registry, const Identities &identities, std::string_view venueId,
    std::span<const std::string> itemIds, std::uint64_t observed, std::uint64_t windowSteps)
{
	Report report{
	    std::string{venueId},
	    Source::Docked,
	    observed,
	    observed > windowSteps ? observed - windowSteps : 0,
	    {}};
	report.lines.reserve(itemIds.size());
	for (const std::string &itemId : itemIds)
		report.lines.emplace_back().itemId = itemId;
	const auto lineOf = [&](std::string_view itemId) -> Line *
	{
		const auto line = std::ranges::find(report.lines, itemId, &Line::itemId);
		return line == report.lines.end() ? nullptr : &*line;
	};

	for (const auto [entity, order] : registry.view<const Order>().each())
	{
		Line *pLine = order.venueId == venueId ? lineOf(order.itemId) : nullptr;

		// An order that no longer matches after the observed step is not in the book it shows.
		if (!pLine || (order.expiresStep != 0 && order.expiresStep <= observed))
			continue;
		std::vector<Level> &side = order.side == Side::Buy ? pLine->bids : pLine->asks;
		const auto level = std::ranges::find(side, order.limit, &Level::price);
		if (level == side.end())
			side.push_back({order.limit, order.remaining});
		else
			level->totes += order.remaining;
	}
	for (Line &line : report.lines)
	{
		std::ranges::sort(line.bids, std::greater{}, &Level::price);
		std::ranges::sort(line.asks, {}, &Level::price);
		line.bids.resize(std::min(line.bids.size(), kReportLevels));
		line.asks.resize(std::min(line.asks.size(), kReportLevels));
	}

	const entt::entity market = identities.Find(Kind::Market, std::string{venueId});
	JETTISON_VERIFY(market != entt::null);
	const Sales &sales = registry.get<const Sales>(market);
	for (const Sold &sold : sales.recent)
		if (Line *pLine = sold.step >= report.since ? lineOf(sold.itemId) : nullptr)
			pLine->sold += sold.totes;
	for (const LastSale &last : sales.last)
		if (Line *pLine = lineOf(last.itemId))
		{
			pLine->lastStep = last.step;
			pLine->lastPrice = last.price;
		}
	return report;
}


const Report *Markets::Find(std::string_view venueId) const
{
	if (const auto at = std::ranges::find(live, venueId, &Report::venueId); at != live.end())
		return &*at;
	if (!pPublished)
		return nullptr;
	const auto at = std::ranges::lower_bound(pPublished->reports, venueId, {}, &Report::venueId);
	return at != pPublished->reports.end() && at->venueId == venueId ? &*at : nullptr;
}


Markets MarketsFor(
    const entt::registry &registry, const Identities &identities, std::string_view principalId,
    std::uint64_t observed)
{
	Markets markets;
	const auto published = registry.view<const Reports>();
	if (published.begin() == published.end() ||
	    identities.Find(Kind::Principal, std::string{principalId}) == entt::null)
		return markets;
	markets.pPublished = &published.get<const Reports>(*published.begin());
	for (const auto [entity, ship] : registry.view<const Ship>().each())
	{
		if (ship.dockedAt.empty() ||
		    std::ranges::find(markets.live, ship.dockedAt, &Report::venueId) != markets.live.end() ||
		    registry.get<const Company>(identities.Find(Kind::Company, ship.companyId)).principalId !=
		        principalId)
			continue;
		const Report *pReport = markets.Find(ship.dockedAt);
		if (!pReport)
			continue;
		std::vector<std::string> itemIds;
		itemIds.reserve(pReport->lines.size());
		for (const Line &line : pReport->lines)
			itemIds.push_back(line.itemId);
		markets.live.push_back(Capture(
		    registry, identities, ship.dockedAt, itemIds, observed, markets.pPublished->windowSteps));
	}
	return markets;
}
} // namespace Manifest::World
