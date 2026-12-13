#include <manifest/world/Markets.h>

#include <algorithm>
#include <functional>
#include <utility>

#include <jettison/core/Assert.h>
#include <jettison/core/Sorted.h>
#include <jettison/sim/Snapshot.h>

namespace Manifest::World
{
namespace
{
void Listed(entt::registry &registry, entt::entity entity)
{
	const auto &order = registry.get<const Order>(entity);
	Books &books = registry.ctx().get<Books>();
	books.orders[order.venueId][order.itemId].push_back(entity);
	books.expiries.emplace(order.expiresStep, entity);
}


// The order's expiry, which a replace or a patch may have moved, indexed where it now is.
void Expiring(entt::registry &registry, entt::entity entity)
{
	auto &expiries = registry.ctx().get<Books>().expiries;
	const std::pair indexed{registry.get<const Order>(entity).expiresStep, entity};
	if (expiries.contains(indexed))
		return;
	std::erase_if(expiries, [&](const auto &expiry) { return expiry.second == entity; });
	expiries.insert(indexed);
}


void Delisted(entt::registry &registry, entt::entity entity)
{
	const auto &order = registry.get<const Order>(entity);
	Books &books = registry.ctx().get<Books>();
	std::erase(books.orders[order.venueId][order.itemId], entity);
	books.expiries.erase({order.expiresStep, entity});
}
} // namespace


Books &BooksOf(entt::registry &registry)
{
	if (auto *pBooks = registry.ctx().find<Books>())
		return *pBooks;
	auto &books = registry.ctx().emplace<Books>();
	for (const auto [entity, order] : registry.view<const Order>().each())
	{
		books.orders[order.venueId][order.itemId].push_back(entity);
		books.expiries.emplace(order.expiresStep, entity);
	}
	registry.on_construct<Order>().connect<&Listed>();
	registry.on_update<Order>().connect<&Expiring>();
	registry.on_destroy<Order>().connect<&Delisted>();
	return books;
}


std::span<const entt::entity> Listing(
    entt::registry &registry, std::string_view venueId, std::string_view itemId)
{
	(void)BooksOf(registry);
	return Listing(std::as_const(registry), venueId, itemId);
}


std::span<const entt::entity> Listing(
    const entt::registry &registry, std::string_view venueId, std::string_view itemId)
{
	const Books *pBooks = registry.ctx().find<Books>();
	JETTISON_VERIFY(pBooks != nullptr);
	const Books &books = *pBooks;
	const auto venue = books.orders.find(venueId);
	if (venue == books.orders.end())
		return {};
	const auto item = venue->second.find(itemId);
	return item == venue->second.end() ? std::span<const entt::entity>{} : item->second;
}


Report Capture(
    const entt::registry &registry, const Identities &identities, std::string_view venueId,
    std::uint64_t system, std::span<const std::string> itemIds, std::uint64_t observed,
    std::uint64_t windowSteps)
{
	const std::uint64_t daySteps = kDayWindows * windowSteps;
	const std::uint64_t daySince = observed > daySteps ? observed - daySteps : 0;
	Report report{
	    std::string{venueId},
	    Source::Docked,
	    observed,
	    observed > windowSteps ? observed - windowSteps : 0,
	    {},
	    system};
	report.lines.reserve(itemIds.size());
	for (const std::string &itemId : itemIds)
		report.lines.emplace_back().itemId = itemId;
	const auto lineOf = [&](std::string_view itemId) -> Line *
	{
		const auto line = std::ranges::find(report.lines, itemId, &Line::itemId);
		return line == report.lines.end() ? nullptr : &*line;
	};

	const auto add = [&](const Order &order, Line &line)
	{
		// An order that no longer matches after the observed step is not in the book it shows.
		if (order.expiresStep != 0 && order.expiresStep <= observed)
			return;
		std::vector<Level> &side = order.side == Side::Buy ? line.bids : line.asks;
		const auto level = std::ranges::find(side, order.limit, &Level::price);
		if (level == side.end())
			side.push_back({order.limit, order.remaining});
		else
			level->totes += order.remaining;
	};
	if (const auto pBooks = registry.ctx().find<Books>())
	{
		if (const auto venue = pBooks->orders.find(venueId); venue != pBooks->orders.end())
			for (Line &line : report.lines)
				if (const auto item = venue->second.find(line.itemId); item != venue->second.end())
					for (const entt::entity entity : item->second)
						add(registry.get<const Order>(entity), line);
	}
	else
		for (const auto [entity, order] : registry.view<const Order>().each())
			if (Line *pLine = order.venueId == venueId ? lineOf(order.itemId) : nullptr)
				add(order, *pLine);
	for (Line &line : report.lines)
	{
		std::ranges::sort(line.bids, std::greater{}, &Level::price);
		std::ranges::sort(line.asks, {}, &Level::price);
		line.bids.resize(std::min(line.bids.size(), kReportLevels));
		line.asks.resize(std::min(line.asks.size(), kReportLevels));
	}

	const entt::entity market = identities.Require(Kind::Market, std::string{venueId});
	const Sales &sales = registry.get<const Sales>(market);
	for (const Sold &sold : sales.recent)
		if (Line *pLine = sold.step >= daySince ? lineOf(sold.itemId) : nullptr)
		{
			pLine->boughtDay += sold.bought;
			pLine->soldDay += sold.sold;
			if (sold.step < report.since)
				continue;
			pLine->bought += sold.bought;
			pLine->sold += sold.sold;
		}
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
	const Report *pReport = Published(venueId);
	const auto own = std::ranges::find(bought, venueId, &Report::venueId);
	return own != bought.end() && (!pReport || own->observed > pReport->observed) ? &*own : pReport;
}


const Report *Markets::Published(std::string_view venueId) const
{
	if (!pPublished)
		return nullptr;
	const Report *pReport = Jettison::Core::FindSorted(pPublished->reports, venueId, &Report::venueId);
	if (!pReport)
		return nullptr;
	if (std::ranges::find(systems, pReport->system) != systems.end())
		return pReport;
	const auto past = std::ranges::upper_bound(pPublished->older, venueId, {}, &Report::venueId);
	return past != pPublished->older.begin() && std::prev(past)->venueId == venueId ? &*std::prev(past)
	                                                                                : pReport;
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
	for (const auto [entity, company, held] :
	     registry.view<const Company, const BoughtReports>().each())
		if (company.principalId == principalId)
			markets.bought.insert(markets.bought.end(), held.reports.begin(), held.reports.end());
	std::ranges::sort(markets.bought, {}, &Report::venueId);
	for (const auto [entity, ship] : registry.view<const Ship>().each())
	{
		if (registry.get<const Company>(identities.Find(Kind::Company, ship.companyId)).principalId !=
		    principalId)
			continue;
		if (const auto *pInFrame = registry.try_get<const Jettison::Sim::InFrame>(entity);
		    pInFrame && std::ranges::find(markets.systems, pInFrame->frame) == markets.systems.end())
			markets.systems.push_back(pInFrame->frame);
		if (ship.dockedAt.empty() ||
		    std::ranges::find(markets.live, ship.dockedAt, &Report::venueId) != markets.live.end())
			continue;
		const Report *pReport = markets.Find(ship.dockedAt);
		if (!pReport)
			continue;
		std::vector<std::string> itemIds;
		itemIds.reserve(pReport->lines.size());
		for (const Line &line : pReport->lines)
			itemIds.push_back(line.itemId);
		markets.live.push_back(Capture(
		    registry, identities, ship.dockedAt, pReport->system, itemIds, observed,
		    markets.pPublished->windowSteps));
	}
	return markets;
}


void DropBought(entt::registry &registry)
{
	const auto published = registry.view<const Reports>();
	if (published.begin() == published.end())
		return;

	// With no ship anywhere, the oldest kept of each venue.
	const Markets farthest{.pPublished = &published.get<const Reports>(*published.begin())};
	const auto outdated = [&farthest](const Report &report)
	{
		const Report *pPublished = farthest.Published(report.venueId);
		return pPublished && pPublished->observed >= report.observed;
	};
	std::vector<entt::entity> emptied;
	for (const auto [entity, held] : registry.view<BoughtReports>().each())
	{
		std::erase_if(held.reports, outdated);
		if (held.reports.empty())
			emptied.push_back(entity);
	}
	for (const entt::entity entity : emptied)
		registry.remove<BoughtReports>(entity);
}
} // namespace Manifest::World
