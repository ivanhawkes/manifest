#include <manifest/client/SkillTree.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <iterator>
#include <map>
#include <optional>
#include <ranges>
#include <set>
#include <tuple>
#include <utility>

#include <jettison/reflect/Reflect.h>

#include <manifest/effects/EffectCatalogue.h>
#include <manifest/effects/ShipStats.h>
#include <manifest/procurement/Procurement.h>
#include <manifest/world/LifeSupport.h>

namespace Manifest::Client
{
namespace
{
// The rows of a tree a window 1080 pixels high shows with no scrolling (trees.rml's row).
constexpr int kMostRows = 12;

constexpr double kFullPercent = 100.0;

using Cells = std::vector<std::pair<std::size_t, TreeCell>>;


// Works a tree out from its items' needs, by their places in the list.
class Placing
{
  public:
	explicit Placing(std::span<const TreeItem> items)
	    : m_needs(items.size()), m_columns(items.size()), m_working(items.size()),
	      m_parents(items.size()), m_children(items.size()), m_heights(items.size())
	{
		std::map<std::string_view, std::size_t> places;
		for (std::size_t item = 0; item < items.size(); ++item)
			places.emplace(items[item].id, item);
		for (std::size_t item = 0; item < items.size(); ++item)
			for (const std::vector<std::string> &need : items[item].needs)
			{
				std::vector<std::size_t> any;
				for (const std::string &id : need)
					if (const auto found = places.find(id); found != places.end())
						any.push_back(found->second);
				if (!any.empty())
					m_needs[item].push_back(std::move(any));
			}
	}


	TreeLayout Place()
	{
		TreeLayout layout;
		layout.cells.resize(m_needs.size());
		for (std::size_t item = 0; item < m_needs.size(); ++item)
			(void)Column(item);
		Join();

		const std::vector<Cells> groups = Groups();
		int rows = 0;
		for (const Cells &group : groups)
			rows += Extent(group).row;
		const int bands = std::max(1, (rows + kMostRows - 1) / kMostRows);
		const int bandRows = (rows + bands - 1) / bands;
		TreeCell at;
		for (const Cells &group : groups)
		{
			const TreeCell extent = Extent(group);
			if (bands > 1 && at.row > 0 && at.row + extent.row > bandRows)
				at = {layout.columns + 1, 0};
			for (const auto &[item, cell] : group)
				layout.cells[item] = {at.column + cell.column, at.row + cell.row};
			at.row += extent.row;
			layout.columns = std::max(layout.columns, at.column + extent.column);
			layout.rows = std::max(layout.rows, at.row);
		}
		Connect(layout);
		return layout;
	}

  private:
	// The item's column: past every need's, the nearest of those any one of which meets it. None while
	// it is being worked out, so items that need each other end somewhere.
	std::optional<int> Column(std::size_t item)
	{
		if (m_columns[item] || m_working[item])
			return m_columns[item];
		m_working[item] = true;
		int column = 0;
		for (const std::vector<std::size_t> &need : m_needs[item])
		{
			std::optional<int> nearest;
			for (const std::size_t from : need)
				if (const std::optional<int> its = Column(from))
					nearest = std::min(nearest.value_or(*its), *its);
			column = std::max(column, nearest.value_or(-1) + 1);
		}
		m_columns[item] = column;
		return column;
	}


	// The lines: from every need in an earlier column, but one another of the item's leads from. The
	// item follows the latest of them, the first of several.
	void Join()
	{
		std::vector<std::size_t> order(m_needs.size());
		for (std::size_t item = 0; item < order.size(); ++item)
			order[item] = item;
		std::ranges::stable_sort(order, {}, [this](std::size_t item) { return *m_columns[item]; });
		std::vector<std::set<std::size_t>> before(m_needs.size());
		std::vector<std::optional<std::size_t>> follows(m_needs.size());
		for (const std::size_t item : order)
		{
			std::vector<std::size_t> from;
			for (const std::vector<std::size_t> &need : m_needs[item])
				std::ranges::copy_if(
				    need, std::back_inserter(from),
				    [&](std::size_t each) { return *m_columns[each] < *m_columns[item]; });
			for (const std::size_t each : from)
			{
				before[item].insert(each);
				before[item].insert(before[each].begin(), before[each].end());
				if (std::ranges::any_of(
				        from, [&](std::size_t other) { return before[other].contains(each); }) ||
				    std::ranges::find(m_parents[item], each) != m_parents[item].end())
					continue;
				m_parents[item].push_back(each);
			}
			const auto latest = std::ranges::max_element(
			    m_parents[item], {}, [this](std::size_t each) { return *m_columns[each]; });
			if (latest != m_parents[item].end())
				follows[item] = *latest;
		}
		for (std::size_t item = 0; item < m_needs.size(); ++item)
			if (follows[item])
				m_children[*follows[item]].push_back(item);
			else
				m_roots.push_back(item);
		for (const std::size_t item : order | std::views::reverse)
		{
			m_heights[item] = 1;
			for (const std::size_t child : m_children[item])
				m_heights[item] = std::max(m_heights[item], m_heights[child] + 1);
		}

		// The longest line of what follows keeps its row, the rest under it.
		const auto deepest = [this](std::size_t item) { return -m_heights[item]; };
		for (std::vector<std::size_t> &children : m_children)
			std::ranges::stable_sort(children, {}, deepest);
		std::ranges::stable_sort(m_roots, {}, deepest);
	}


	// Added at the first row where every cell of it is free.
	static void Fit(Cells &cells, const Cells &added)
	{
		const auto clashes = [&](int down)
		{
			return std::ranges::any_of(
			    added,
			    [&](const auto &each)
			    {
				    const TreeCell cell{each.second.column, each.second.row + down};
				    return std::ranges::any_of(
				        cells, [&](const auto &held) { return held.second == cell; });
			    });
		};
		int down = 0;
		while (clashes(down))
			++down;
		for (const auto &[item, cell] : added)
			cells.push_back({item, {cell.column, cell.row + down}});
	}


	// The item on its row, with what follows from it.
	Cells Branch(std::size_t item) const
	{
		Cells cells{{item, {*m_columns[item], 0}}};
		for (const std::size_t child : m_children[item])
			Fit(cells, Branch(child));
		return cells;
	}


	// The items joined to each other, placed from the group's own corner, by the first item of each;
	// those joined to nothing first, in rows as wide as the widest group.
	std::vector<Cells> Groups() const
	{
		std::vector<std::size_t> group(m_needs.size());
		for (std::size_t item = 0; item < group.size(); ++item)
			group[item] = item;
		for (std::size_t item = 0; item < m_parents.size(); ++item)
			for (const std::size_t from : m_parents[item])
			{
				const auto [least, most] = std::minmax(group[item], group[from]);
				std::ranges::replace(group, std::size_t{most}, std::size_t{least});
			}
		std::map<std::size_t, Cells> joined;
		std::vector<std::size_t> alone;
		for (const std::size_t root : m_roots)
			if (m_children[root].empty() && std::ranges::count(group, group[root]) == 1)
				alone.push_back(root);
			else
				Fit(joined[group[root]], Branch(root));
		std::ranges::sort(alone);

		std::vector<Cells> groups;
		int across = 1;
		for (auto &[first, cells] : joined)
		{
			across = std::max(across, Extent(cells).column);
			groups.push_back(std::move(cells));
		}
		if (alone.empty())
			return groups;
		Cells apart;
		for (std::size_t each = 0; each < alone.size(); ++each)
		{
			const int place = static_cast<int>(each);
			apart.push_back({alone[each], {place % across, place / across}});
		}
		groups.insert(groups.begin(), std::move(apart));
		return groups;
	}


	// How many columns and rows the cells take from their corner.
	static TreeCell Extent(const Cells &cells)
	{
		TreeCell extent;
		for (const auto &[item, cell] : cells)
			extent = {std::max(extent.column, cell.column + 1), std::max(extent.row, cell.row + 1)};
		return extent;
	}


	// Each line, and its lane in the gap before the column it leads to, the lowest item's first.
	void Connect(TreeLayout &layout) const
	{
		std::map<int, std::set<std::pair<int, std::size_t>>> turning;
		for (std::size_t item = 0; item < m_parents.size(); ++item)
			for (const std::size_t from : m_parents[item])
				if (layout.cells[from].row != layout.cells[item].row)
					turning[layout.cells[item].column].insert({-layout.cells[from].row, from});
		for (std::size_t item = 0; item < m_parents.size(); ++item)
			for (const std::size_t from : m_parents[item])
			{
				TreeConnector &made = layout.connectors.emplace_back(TreeConnector{from, item});
				const auto gap = turning.find(layout.cells[item].column);
				if (gap == turning.end())
					continue;
				const auto lane = gap->second.find({-layout.cells[from].row, from});
				if (lane == gap->second.end())
					continue;
				made.lane = static_cast<int>(std::distance(gap->second.begin(), lane)) + 1;
				made.lanes = static_cast<int>(gap->second.size());
			}
	}


	std::vector<std::vector<std::vector<std::size_t>>> m_needs;
	std::vector<std::optional<int>> m_columns;
	std::vector<bool> m_working;

	// The items each has a line from, those that follow it on its rows, and the longest line of those.
	std::vector<std::vector<std::size_t>> m_parents;
	std::vector<std::vector<std::size_t>> m_children;
	std::vector<int> m_heights;
	std::vector<std::size_t> m_roots;
};


std::vector<int> Pips(int rank, int ranks)
{
	std::vector<int> pips(static_cast<std::size_t>(std::max(ranks, 0)), 0);
	std::fill_n(pips.begin(), std::clamp<int>(rank, 0, static_cast<int>(pips.size())), 1);
	return pips;
}


// The state of a node at the rank of its ranks: at none, open, or wanting what is not in the tree, or
// locked.
std::string_view StateOf(int rank, int ranks, bool open, bool wanting)
{
	if (rank >= ranks)
		return kTreeComplete;
	if (rank > 0)
		return kTreePartial;
	if (open)
		return kTreeOpen;
	return wanting ? kTreeWanting : kTreeLocked;
}


// The nodes' places and the lines between them, those lit last, so they are drawn over the rest.
void Lay(TreeScreen &screen, const TreeLayout &layout, const std::vector<bool> &lit)
{
	screen.columns = layout.columns;
	screen.rows = layout.rows;
	for (std::size_t node = 0; node < screen.nodes.size(); ++node)
		std::tie(screen.nodes[node].column, screen.nodes[node].row) =
		    std::pair{layout.cells[node].column, layout.cells[node].row};
	for (std::size_t each = 0; each < layout.connectors.size(); ++each)
	{
		const TreeConnector &connector = layout.connectors[each];
		const TreeCell from = layout.cells[connector.from];
		const TreeCell to = layout.cells[connector.to];
		screen.links.push_back(
		    {from.column, from.row, to.column, to.row, connector.lane, connector.lanes, lit[each]});
	}
	std::ranges::stable_partition(screen.links, [](const TreeLink &link) { return !link.lit; });
}


// What the system's tiers change of the ship, in the player's units: its stat's name, and its value
// with the systems given; no name for a system the hosted game gives no effect yet.
std::pair<std::string_view, double> Measured(
    const Content::ContentSet &content, const Content::ShipClassSpec &hull,
    const Core::SkillNode &skill, const std::vector<World::Fitting> &systems)
{
	const Core::EffectCatalogue &catalogue = Core::EffectCatalogue::Default();
	const Core::EffectDefinition *pEffect = catalogue.Find(skill.targetEffectID);
	if (pEffect == nullptr)
		return {};
	std::map<std::string, int> tiers;
	for (const World::Fitting &fitting : systems)
		if (const Core::SkillNode *pFitted = Content::FindSkill(content, fitting.skillId))
			tiers[pFitted->targetEffectID] = fitting.tier;
	const Core::EffectStat stat = pEffect->modifiers.front().stat;
	const double value = Core::ShipStat(catalogue, hull.baseStats, tiers, stat);
	switch (stat)
	{
		case Core::EffectStat::CargoVolume: return {kHoldStat, value};
		case Core::EffectStat::FuelCapacity: return {kTanksStat, value};
		case Core::EffectStat::LifeSupportDays:
			return {kOxygenStat, value + (hull.oxygenBank ? hull.oxygenBank->endurance : 0.0)};
		case Core::EffectStat::AlgaeRecycler:
			return {kRecyclerStat, (1.0 - World::DrawShare(content, systems)) * kFullPercent};
		default: return {};
	}
}


// The ship's systems with one more tier of the skill.
std::vector<World::Fitting> WithNext(std::vector<World::Fitting> systems, const std::string &skillId)
{
	const auto at = std::ranges::lower_bound(systems, skillId, {}, &World::Fitting::skillId);
	if (at != systems.end() && at->skillId == skillId)
		++at->tier;
	else
		systems.insert(at, {skillId, 1});
	return systems;
}


// The fees the snapshot shows of the venue, null for none.
const World::Fees *FeesAt(const Query::Snapshot &snapshot, std::string_view venueId)
{
	const auto market = std::ranges::find(
	    snapshot.markets, venueId, [](const Query::MarketView &each) { return each.report.venueId; });
	return market == snapshot.markets.end() ? nullptr : &market->fees;
}


// What a node shows of its skill whoever has it fitted: its words, its tier of those on sale, and what
// it needs first.
TreeDetail DescribeSkill(
    const Core::SkillNode &skill, const Content::ContentSet &content,
    std::span<const World::Fitting> fitted, const Content::OfferDefinition *pOffer)
{
	TreeDetail detail;
	detail.id = skill.skillId;
	detail.name = skill.displayName;
	detail.about = skill.description;
	detail.rank = TierOf(fitted, skill.skillId);
	detail.ranks = pOffer != nullptr ? pOffer->maxTier : skill.maxTiers;
	detail.offered = pOffer != nullptr;
	for (const Core::Prerequisite &need : skill.requiredSkills)
	{
		const Core::SkillNode *pNeeded = Content::FindSkill(content, need.nodeId);
		detail.needs.push_back(
		    {need.nodeId, pNeeded != nullptr ? pNeeded->displayName : need.nodeId, need.requiredTier,
		     TierOf(fitted, need.nodeId) >= need.requiredTier});
	}
	return detail;
}


bool Prepared(const TreeDetail &detail)
{
	return std::ranges::all_of(detail.needs, &TreeNeed::met);
}


// The node's state, once whether its next tier can be bought is known.
void SetState(TreeDetail &detail)
{
	detail.state = StateOf(
	    detail.rank, detail.ranks, detail.buyable,
	    detail.offered && Prepared(detail) && detail.rank < detail.ranks);
}


// The ship's node in full.
TreeDetail Describe(
    const Core::SkillNode &skill, const Content::ContentSet &content, const Query::Snapshot &snapshot,
    const Query::ShipView &ship)
{
	const Content::OfferDefinition *pOffer = OfferOf(content, skill.skillId);
	const Content::ShipClassSpec *pHull = Content::FindHull(content, ship.hullId);
	TreeDetail detail = DescribeSkill(skill, content, ship.systems, pOffer);
	const bool complete = detail.rank >= detail.ranks;
	if (pHull != nullptr)
	{
		std::tie(detail.stat, detail.now) = Measured(content, *pHull, skill, ship.systems);
		if (pOffer != nullptr && !complete)
			detail.next =
			    Measured(content, *pHull, skill, WithNext(ship.systems, skill.skillId)).second;
	}
	if (pOffer != nullptr && !complete)
	{
		const std::span<const World::Fitting> station = UpgradesOf(snapshot, ship.dockedAt);
		const World::Fees *pFees = FeesAt(snapshot, ship.dockedAt);
		const bool lines = World::Added(content, station, Core::EffectStat::YardFitSlots) > 0.0;
		const Company::UpgradeCharge charge = ChargeAt(snapshot, content, ship.dockedAt, *pOffer);
		detail.cost = lines ? charge.price : pOffer->cost;
		if (lines && pFees != nullptr)
		{
			detail.share = charge.share;
			detail.shareBps = pFees->upgradeShareBps;
			const std::int64_t full =
			    Company::UpgradePrice(content, *pOffer, {}, detail.shareBps).price;
			detail.undiscounted = full > detail.cost ? full : 0;
		}
		detail.shortOf = std::max<std::int64_t>(detail.cost - snapshot.companies.front().credits, 0);

		// In the order the command checks them (docs/companies.md, "Upgrades"), but all of them.
		const auto refuse = [&detail](bool refused, const char *pReason)
		{
			if (refused)
				detail.refusals.emplace_back(pReason);
		};
		refuse(ship.dockedAt.empty(), "notDocked");
		refuse(!ship.dockedAt.empty() && ship.journey && !ship.journey->Ended(), "settingOut");
		refuse(!ship.dockedAt.empty() && !lines, "noLines");
		refuse(
		    pHull == nullptr || std::ranges::find(pHull->fitableEffects, skill.targetEffectID) ==
		                            pHull->fitableEffects.end(),
		    "noSlot");
		refuse(!Prepared(detail), "needs");
		refuse(detail.shortOf > 0, "credits");
		detail.buyable = detail.refusals.empty();
	}
	SetState(detail);
	return detail;
}


// The share's control, with no example yet.
ShareRow ShareOf(const Content::StationTuning &tuning, int shareBps)
{
	ShareRow row;
	row.bps = shareBps;
	row.step = (shareBps - tuning.leastShareBps) / tuning.shareStepBps;
	row.steps = (tuning.mostShareBps - tuning.leastShareBps) / tuning.shareStepBps;
	return row;
}


// What the station's upgrade gives, at the tier it has and, for one with another on sale, the next.
void Measure(
    TreeDetail &detail, const Core::SkillNode &skill, const Content::ContentSet &content, int shareBps)
{
	const Core::EffectDefinition *pEffect = Core::EffectCatalogue::Default().Find(skill.targetEffectID);
	const auto percent = [](int bps)
	{ return static_cast<double>(bps) * kFullPercent / static_cast<double>(Core::kWholeBps); };
	const Content::MarketTuning &market = content.tuning.market;
	const auto space = [](std::uint64_t totes, int tier)
	{ return static_cast<double>(totes) * (1 + tier); };
	switch (pEffect->modifiers.front().stat)
	{
		case Core::EffectStat::YardFitSlots:
			detail.stat = kShareStat;
			detail.now = percent(shareBps);
			break;
		case Core::EffectStat::YardRefitSlots:
			detail.stat = kDiscountStat;
			detail.now = percent(content.tuning.stations.refitDiscountBps);
			break;
		case Core::EffectStat::YardWarehouses:
			detail.stat = kSpaceStat;
			detail.now = space(market.consignmentMarketTotes, detail.rank);
			detail.nowEach = space(market.consignmentCompanyTotes, detail.rank);
			if (detail.offered && detail.rank < detail.ranks)
			{
				detail.next = space(market.consignmentMarketTotes, detail.rank + 1);
				detail.nextEach = space(market.consignmentCompanyTotes, detail.rank + 1);
			}
			break;
		default: break;
	}
}


// The ships the station's dry dock sells and the company's docked there, refused in the order the
// commands check them (docs/companies.md, "Buying a ship"), but all of them. Whether a pad is free the
// snapshot does not say, so that is left to the command.
void ShowYard(
    TreeDetail &detail, const Query::Snapshot &snapshot, const Content::ContentSet &content,
    std::string_view venueId)
{
	detail.yard = true;
	if (snapshot.companies.empty())
		return;
	const Query::CompanyView &company = snapshot.companies.front();
	const auto market = std::ranges::find(
	    snapshot.markets, venueId, [](const Query::MarketView &each) { return each.report.venueId; });
	const Content::VenueDefinition *pVenue = Content::FindVenue(content, venueId);
	const bool denied = pVenue != nullptr && !pVenue->isPublic && market != snapshot.markets.end() &&
	                    market->terms &&
	                    std::ranges::binary_search(market->terms->denied, company.companyId);
	const auto refuse = [](auto &row, bool refused, const char *pReason)
	{
		if (refused)
			row.refusals.emplace_back(pReason);
	};
	for (const std::string &hullId : content.hullsForSale)
	{
		const Content::ShipClassSpec &hull = *Content::FindHull(content, hullId);
		HullForSale &row = detail.hulls.emplace_back();
		row.hullId = hullId;
		if (const auto hold = hull.baseStats.find(Core::EffectStat::CargoVolume);
		    hold != hull.baseStats.end())
			row.hold = static_cast<std::uint64_t>(hold->second);
		row.price = HullChargeAt(snapshot, content, venueId, hull).price;
		row.shortOf = std::max<std::int64_t>(row.price - company.credits, 0);
		refuse(row, denied, "denied");
		refuse(row, company.ships.size() >= content.tuning.company.mostShips, "fleet");
		refuse(row, !Content::PadFits(content, venueId, hullId), "pads");
		row.buyable = row.refusals.empty() && row.shortOf == 0;
	}
	if (std::ranges::any_of(detail.hulls, &HullForSale::buyable))
	{
		std::vector<std::string> names;
		std::ranges::transform(company.ships, std::back_inserter(names), &Query::ShipView::displayName);
		detail.newName = Company::NextShipName(company.displayName, names);
	}
	for (const Query::ShipView &ship : company.ships)
	{
		if (ship.dockedAt != venueId)
			continue;
		const Content::ShipClassSpec *pHull = Content::FindHull(content, ship.hullId);
		const bool sold = pHull != nullptr && pHull->price;
		ShipToSell &row = detail.ships.emplace_back();
		row.shipId = ship.shipId;
		row.displayName = ship.displayName;
		row.resale = sold ? Company::ResalePrice(content, *pHull, ship.systems) : 0;
		refuse(row, ship.journey && !ship.journey->Ended(), "settingOut");
		refuse(row, snapshot.step < ship.lifeSupport.servicedUntil, "serviced");
		refuse(row, !sold, "hull");
		refuse(row, company.ships.size() < 2, "last");
		refuse(row, !ship.cargo.empty(), "cargo");
		refuse(row, !ship.passengers.empty(), "passengers");
		refuse(row, ship.owed > 0 || ship.repairs > 0, "debt");
		refuse(row, ship.booking && ship.booking->Open(), "booked");
		refuse(
		    row,
		    std::ranges::any_of(
		        snapshot.freight,
		        [&ship](const Query::FreightView &each)
		        {
			        return each.freight.state == World::TenderState::Awarded &&
			               each.freight.shipId == ship.shipId;
		        }),
		    "freight");
		refuse(row, ship.insurance && ship.insurance->claim > 0, "claim");
		row.sellable = row.refusals.empty();
	}
}


// The node of the ID in detail: the first whose next can be had, or is offered, for an ID the tree has
// not.
void Choose(TreeScreen &screen, std::vector<TreeDetail> details, std::string_view nodeId)
{
	auto chosen = std::ranges::find(details, nodeId, &TreeDetail::id);
	if (chosen == details.end())
		chosen = std::ranges::find(details, true, &TreeDetail::buyable);
	if (chosen == details.end())
		chosen = std::ranges::find(details, true, &TreeDetail::offered);
	if (chosen == details.end())
		return;
	screen.nodes[static_cast<std::size_t>(chosen - details.begin())].chosen = true;
	screen.detail = std::move(*chosen);
}


// The nodes of the systems, a detail for each, and the one of the ID in full.
void ShowSystems(
    TreeScreen &screen, const TreeLayout &layout, std::vector<TreeDetail> details,
    std::string_view nodeId)
{
	for (const TreeDetail &detail : details)
	{
		TreeNode &node = screen.nodes.emplace_back();
		node.id = detail.id;
		node.name = detail.name;
		node.state = detail.state;
		node.rank = detail.rank;
		node.ranks = detail.ranks;
		node.pips = Pips(detail.rank, detail.ranks);
		node.offered = detail.offered;
		if (detail.state != kTreeLocked)
		{
			node.cost = detail.cost;
			node.poor = detail.shortOf > 0;
		}
	}
	std::vector<bool> lit;
	for (const TreeConnector &connector : layout.connectors)
	{
		const std::vector<TreeNeed> &needs = details[connector.to].needs;
		lit.push_back(std::ranges::find(needs, details[connector.from].id, &TreeNeed::id)->met);
	}
	Lay(screen, layout, lit);
	Choose(screen, std::move(details), nodeId);
}


// The game mode's skills of an effect of the domain, placed.
SystemTree MakeSystemTree(const Content::ContentSet &content, Core::EffectDomain domain)
{
	SystemTree tree;
	std::vector<TreeItem> items;
	for (const Core::SkillNode &skill : content.gameMode.skills)
	{
		const Core::EffectDefinition *pEffect =
		    Core::EffectCatalogue::Default().Find(skill.targetEffectID);
		if (skill.nodeType != Core::NodeType::Skill || pEffect == nullptr || pEffect->domain != domain)
			continue;
		tree.skills.push_back(&skill);
		TreeItem &item = items.emplace_back(TreeItem{skill.skillId, {}});
		for (const Core::Prerequisite &need : skill.requiredSkills)
			item.needs.push_back({need.nodeId});
	}
	tree.layout = PlaceTree(items);
	return tree;
}


int Percent(double share)
{
	return static_cast<int>(std::llround(share * kFullPercent));
}


// The totes of the item the project has been delivered, at the station and brought down from it (L128).
std::uint64_t HeldOf(const Query::ProjectView &view, std::string_view itemId)
{
	std::uint64_t held = 0;
	for (const World::Holding &holding : view.stock)
		if (holding.itemId == itemId)
			held += holding.available + holding.reserved;
	for (const World::Hauled &each : view.project.store)
		if (each.itemId == itemId)
			held += each.ground + each.moving;
	return held;
}


// A region whose knowledge the snapshot has, read against the tree of its projects.
class RegionSeen
{
  public:
	RegionSeen(
	    const RegionTree &tree, const Content::ContentSet &content, const Query::RegionView &region,
	    std::span<const Query::PortView> ports, double fixedStep)
	    : m_tree(tree), m_content(content), m_region(region), m_ports(ports), m_fixedStep(fixedStep)
	{
		for (const Query::ProjectView &view : region.queue)
			if (view.project.phase != World::ProjectPhase::Done &&
			    view.project.phase != World::ProjectPhase::Cancelled)
				m_live.push_back(&view);
	}


	std::vector<TreeProject> Queue() const
	{
		std::vector<TreeProject> queue;
		for (const Query::ProjectView *pView : m_live)
		{
			const World::Project &project = pView->project;
			TreeProject &row = queue.emplace_back();
			row.projectId = project.projectId;
			row.phase = Jettison::Reflect::EnumName(project.phase);
			for (const World::Holding &holding : pView->stock)
				row.waiting += holding.available + holding.reserved;
			for (const World::Hauled &each : project.store)
				row.waiting += each.moving;
			row.cancellable = project.phase == World::ProjectPhase::Queued ||
			                  project.phase == World::ProjectPhase::Tendering;
			for (const RegionItem &item : m_tree.items)
				for (const Content::ProjectDefinition *pProject : item.projects)
				{
					if (pProject->projectId != project.projectId)
						continue;
					row.itemId = item.id;
					row.name = item.name;
					row.rank = item.projects.size() > 1 ? pProject->rank : 0;
					for (const Content::ItemTotes &input : pProject->inputs)
					{
						row.held += HeldOf(*pView, input.itemId);
						row.totes += input.totes;
					}
					row.percent = Percent(
					    static_cast<double>(project.worked) /
					    static_cast<double>(Procurement::Steps(pProject->workDays, m_fixedStep)));
				}
		}
		return queue;
	}


	TreeDetail Describe(const RegionItem &item) const
	{
		TreeDetail detail;
		detail.id = item.id;
		detail.name = item.name;
		detail.about = item.about;
		detail.offered = true;
		detail.rank = RankOf(item);
		detail.ranks = item.projects.back()->rank;
		detail.standing = item.repeats ? Standing(item) : 0;
		const Content::ProjectDefinition *pNext = nullptr;
		for (const Content::ProjectDefinition *pProject : item.projects)
		{
			const bool live = Live(*pProject);
			detail.underWay = detail.underWay || live;
			if (!live && (item.repeats || pProject->rank > detail.rank) && pNext == nullptr)
				pNext = pProject;
		}
		if (pNext != nullptr)
			Plan(detail, *pNext);
		const bool complete = detail.rank >= detail.ranks;
		if (complete)
			detail.state = item.repeats ? kTreePartial : kTreeComplete;
		else
			detail.state = StateOf(detail.rank, detail.ranks, detail.buyable || detail.underWay, false);
		return detail;
	}


	// Whether the region has of the one item what the other's first rank needs of it.
	bool Leads(const RegionItem &from, const RegionItem &to) const
	{
		for (const Content::SkillRank &need : to.projects.front()->requiredSkills)
			if (need.skillId == from.id)
				return RankOf(from) >= need.rank;
		return RankOf(from) > 0;
	}

  private:
	bool Live(const Content::ProjectDefinition &project) const
	{
		return std::ranges::any_of(
		    m_live, [&project](const Query::ProjectView *pView)
		    { return pView->project.projectId == project.projectId; });
	}


	bool Operational(Content::FacilityKind kind) const
	{
		return World::Operational(*m_region.facilities, kind);
	}


	int Standing(const RegionItem &item) const
	{
		return static_cast<int>(std::ranges::count(
		    m_region.facilities->facilities, item.projects.front()->builds, &World::Facility::kind));
	}


	// The rank the region has of the item, 1 for one of a single rank it has.
	int RankOf(const RegionItem &item) const
	{
		const Content::ProjectDefinition &first = *item.projects.front();
		if (!first.teachesSkill.empty())
			return World::RankOf(*m_region.knowledge, first.teachesSkill);
		if (first.builds)
			return Operational(*first.builds) ? 1 : 0;
		const bool known =
		    std::ranges::binary_search(m_region.knowledge->recipes, first.unlocksRecipe) ||
		    std::ranges::any_of(
		        m_region.queue,
		        [&first](const Query::ProjectView &view)
		        {
			        return view.project.projectId == first.projectId &&
			               view.project.phase == World::ProjectPhase::Done;
		        });
		return known ? 1 : 0;
	}


	// Whether a project in the queue gives the skill at the rank, or builds the facility.
	template <class Gives> bool Coming(Gives gives) const
	{
		for (const Content::ProjectDefinition &project : m_content.tuning.projects)
			if (gives(project) && Live(project))
				return true;
		return false;
	}


	// Why the region's public port cannot be queued, or null: its site is held, or it has none.
	const char *PortRefused() const
	{
		const char *pRefused = "noSite";
		for (const Content::VenueDefinition &venue : Content::SelectedScenario(m_content).venues)
			if (venue.site == m_region.regionId)
				pRefused = std::ranges::find(m_ports, venue.venueId, &Query::PortView::venueId) !=
				                   m_ports.end()
				               ? "siteTaken"
				               : nullptr;
		return pRefused;
	}


	// The project that gives the item's next rank: what it takes, and whether it can be queued.
	void Plan(TreeDetail &detail, const Content::ProjectDefinition &project) const
	{
		detail.projectId = project.projectId;
		detail.nextRank = project.rank;
		detail.days = project.workDays;
		for (const Content::ItemTotes &input : project.inputs)
			detail.goods.push_back({input.itemId, HeldFor(project, input.itemId), input.totes});
		for (const Content::SkillRank &skill : project.requiredSkills)
		{
			const Core::SkillNode *pSkill = Content::FindSkill(m_content, skill.skillId);
			TreeNeed &need = detail.needs.emplace_back();
			need.id = skill.skillId;
			need.name = pSkill != nullptr ? pSkill->displayName : skill.skillId;
			need.rank = skill.rank;
			need.met = World::RankOf(*m_region.knowledge, skill.skillId) >= skill.rank;
			need.coming =
			    !need.met &&
			    Coming([&skill](const Content::ProjectDefinition &gives)
			           { return gives.teachesSkill == skill.skillId && gives.rank >= skill.rank; });
		}
		if (const std::vector<Content::FacilityKind> kinds =
		        Content::WorkedAt(m_content.tuning, project);
		    !kinds.empty())
		{
			TreeNeed &need = detail.needs.emplace_back();
			need.id = FacilityItem(kinds.front());
			need.name = need.id;
			need.rank = 0;
			for (const Content::FacilityKind kind : kinds | std::views::drop(1))
				need.others.push_back(FacilityItem(kind));
			need.met = std::ranges::any_of(
			    kinds, [this](Content::FacilityKind kind) { return Operational(kind); });
			need.coming =
			    !need.met &&
			    Coming(
			        [&kinds](const Content::ProjectDefinition &gives)
			        { return gives.builds && std::ranges::find(kinds, *gives.builds) != kinds.end(); });
		}
		const double capability = m_region.compute ? m_region.compute->capability : 0.0;
		detail.capability = Percent(project.capability);
		detail.capabilityHas = Percent(capability);

		const auto refuse = [&detail](bool refused, const char *pReason)
		{
			if (refused)
				detail.refusals.emplace_back(pReason);
		};
		refuse(
		    std::ranges::any_of(
		        detail.needs, [](const TreeNeed &need) { return !need.met && !need.coming; }),
		    "regionNeeds");
		refuse(capability < project.capability, "capability");
		const World::SkillRank *pBelow = World::Find(*m_region.knowledge, project.teachesSkill);
		refuse(pBelow != nullptr && pBelow->kept < m_content.tuning.ranks.climbKept, "kept");
		if (const char *pPort = project.buildsPort ? PortRefused() : nullptr)
			detail.refusals.emplace_back(pPort);
		detail.buyable = detail.refusals.empty();
	}


	// What a project taken out of the queue kept of the goods it was delivered.
	std::uint64_t HeldFor(const Content::ProjectDefinition &project, std::string_view itemId) const
	{
		const auto view = std::ranges::find(
		    m_region.queue, project.projectId, [](const Query::ProjectView &seen) -> const std::string &
		    { return seen.project.projectId; });
		return view == m_region.queue.end() ? 0 : HeldOf(*view, itemId);
	}

	const RegionTree &m_tree;
	const Content::ContentSet &m_content;
	const Query::RegionView &m_region;
	std::span<const Query::PortView> m_ports;
	double m_fixedStep;
	std::vector<const Query::ProjectView *> m_live;
};
} // namespace


TreeLayout PlaceTree(std::span<const TreeItem> items)
{
	return Placing{items}.Place();
}


SystemTree MakeShipTree(const Content::ContentSet &content)
{
	return MakeSystemTree(content, Core::EffectDomain::Ship);
}


SystemTree MakeStationTree(const Content::ContentSet &content)
{
	return MakeSystemTree(content, Core::EffectDomain::Yard);
}


const Content::OfferDefinition *OfferOf(const Content::ContentSet &content, std::string_view skillId)
{
	const auto offer = std::ranges::find(content.offers, skillId, &Content::OfferDefinition::skillId);
	return offer == content.offers.end() ? nullptr : &*offer;
}


int TierOf(std::span<const World::Fitting> fitted, std::string_view skillId)
{
	const auto found = std::ranges::find(fitted, skillId, &World::Fitting::skillId);
	return found == fitted.end() ? 0 : found->tier;
}


std::span<const World::Fitting> UpgradesOf(const Query::Snapshot &snapshot, std::string_view venueId)
{
	const auto station = std::ranges::find(snapshot.stations, venueId, &Query::StationView::venueId);
	return station == snapshot.stations.end() ? std::span<const World::Fitting>{} : station->upgrades;
}


Company::UpgradeCharge ChargeAt(
    const Query::Snapshot &snapshot, const Content::ContentSet &content, std::string_view venueId,
    const Content::OfferDefinition &offer)
{
	const World::Fees *pFees = FeesAt(snapshot, venueId);
	return Company::UpgradePrice(
	    content, offer, UpgradesOf(snapshot, venueId),
	    pFees != nullptr ? pFees->upgradeShareBps : content.tuning.stations.operatorShareBps);
}


Company::UpgradeCharge HullChargeAt(
    const Query::Snapshot &snapshot, const Content::ContentSet &content, std::string_view venueId,
    const Content::ShipClassSpec &hull)
{
	const World::Fees *pFees = FeesAt(snapshot, venueId);
	return Company::HullPrice(
	    content, hull,
	    pFees != nullptr ? pFees->shipShareBps : content.tuning.stations.operatorShareBps);
}


ShareRow MakeShipShare(
    const Content::ContentSet &content, std::span<const World::Fitting> upgrades, int shareBps)
{
	ShareRow row = ShareOf(content.tuning.stations, shareBps);
	if (content.hullsForSale.empty() ||
	    World::Added(content, upgrades, Core::EffectStat::YardDockThroughput) <= 0.0)
		return row;
	row.exampleId = content.hullsForSale.front();
	const Company::UpgradeCharge charge =
	    Company::HullPrice(content, *Content::FindHull(content, row.exampleId), shareBps);
	row.price = charge.price;
	row.share = charge.share;
	return row;
}


ShareRow MakeShare(
    const Content::ContentSet &content, std::span<const World::Fitting> upgrades, int shareBps)
{
	ShareRow row = ShareOf(content.tuning.stations, shareBps);
	const Content::OfferDefinition *pOffer = nullptr;
	const auto skill = std::ranges::find_if(
	    content.gameMode.skills,
	    [&](const Core::SkillNode &each)
	    {
		    pOffer = OfferOf(content, each.skillId);
		    return pOffer != nullptr && pOffer->target == Content::OfferTarget::Ship;
	    });
	if (skill == content.gameMode.skills.end())
		return row;
	row.exampleId = skill->skillId;
	const Company::UpgradeCharge charge = Company::UpgradePrice(content, *pOffer, upgrades, shareBps);
	row.price = charge.price;
	row.share = charge.share;
	return row;
}


void ShowShipTree(
    TreeScreen &screen, const SystemTree &tree, const Content::ContentSet &content,
    const Query::Snapshot &snapshot, const Query::ShipView &ship, std::string_view nodeId)
{
	std::vector<TreeDetail> details;
	for (const Core::SkillNode *pSkill : tree.skills)
		details.push_back(Describe(*pSkill, content, snapshot, ship));
	ShowSystems(screen, tree.layout, std::move(details), nodeId);
}


void ShowStationTree(
    TreeScreen &screen, const SystemTree &tree, const Content::ContentSet &content,
    const Query::Snapshot &snapshot, const std::string &venueId, bool operated, std::string_view nodeId)
{
	const std::span<const World::Fitting> upgrades = UpgradesOf(snapshot, venueId);
	const World::Fees *pFees = FeesAt(snapshot, venueId);
	const int shareBps =
	    pFees != nullptr ? pFees->upgradeShareBps : content.tuning.stations.operatorShareBps;
	screen.operated = operated;
	screen.sells = World::Added(content, upgrades, Core::EffectStat::YardFitSlots) > 0.0;
	screen.share = MakeShare(content, upgrades, shareBps);
	screen.shipShare = MakeShipShare(
	    content, upgrades,
	    pFees != nullptr ? pFees->shipShareBps : content.tuning.stations.operatorShareBps);
	std::vector<TreeDetail> details;
	for (const Core::SkillNode *pSkill : tree.skills)
	{
		const Content::OfferDefinition *pOffer = OfferOf(content, pSkill->skillId);
		TreeDetail &detail = details.emplace_back(DescribeSkill(*pSkill, content, upgrades, pOffer));
		Measure(detail, *pSkill, content, shareBps);
		if (pOffer != nullptr && detail.rank < detail.ranks && operated)
		{
			// In the order the command checks them (docs/stations.md, "Station upgrades"), but all of
			// them.
			for (const Content::ItemTotes &good : pOffer->goods)
			{
				const World::Holding *pHeld =
				    World::Find(snapshot.companies.front().holdings, venueId, good.itemId);
				detail.goods.push_back(
				    {good.itemId, pHeld != nullptr ? pHeld->available : 0, good.totes});
			}
			if (!Prepared(detail))
				detail.refusals.emplace_back("stationNeeds");
			if (std::ranges::any_of(
			        detail.goods, [](const TreeGood &good) { return good.held < good.totes; }))
				detail.refusals.emplace_back("goods");
			detail.buyable = detail.refusals.empty();
		}
		else if (pOffer != nullptr && detail.rank < detail.ranks)
			detail.refusals.emplace_back("notOperator");
		if (detail.rank > 0 &&
		    Core::EffectCatalogue::Default().Find(pSkill->targetEffectID)->modifiers.front().stat ==
		        Core::EffectStat::YardDockThroughput)
			ShowYard(detail, snapshot, content, venueId);
		SetState(detail);
	}
	ShowSystems(screen, tree.layout, std::move(details), nodeId);
}


std::string FacilityItem(Content::FacilityKind kind)
{
	return std::format("Facility{}", Jettison::Reflect::EnumName(kind));
}


RegionTree MakeRegionTree(const Content::ContentSet &content, bool restorable)
{
	RegionTree tree;
	for (const Content::ProjectDefinition &project : content.tuning.projects)
	{
		if (project.builds == Content::FacilityKind::Remediation && !restorable)
			continue;
		const std::string id = !project.teachesSkill.empty() ? project.teachesSkill
		                       : project.builds              ? FacilityItem(*project.builds)
		                                                     : project.projectId;
		auto item = std::ranges::find(tree.items, id, &RegionItem::id);
		if (item == tree.items.end())
		{
			item = tree.items.insert(item, RegionItem{id, id, {}, {}, false});
			if (const Core::SkillNode *pSkill = Content::FindSkill(content, id))
			{
				item->name = pSkill->displayName;
				item->about = pSkill->description;
			}
		}
		item->projects.push_back(&project);
		item->repeats = Content::Repeats(content.tuning, project);
	}
	std::vector<TreeItem> placed;
	for (RegionItem &item : tree.items)
	{
		std::ranges::sort(item.projects, {}, &Content::ProjectDefinition::rank);
		const Content::ProjectDefinition &first = *item.projects.front();
		TreeItem &node = placed.emplace_back(TreeItem{item.id, {}});
		for (const Content::SkillRank &need : first.requiredSkills)
			node.needs.push_back({need.skillId});
		std::vector<std::string> facilities;
		for (const Content::FacilityKind kind : Content::WorkedAt(content.tuning, first))
			facilities.push_back(FacilityItem(kind));
		if (!facilities.empty())
			node.needs.push_back(std::move(facilities));
	}
	tree.layout = PlaceTree(placed);
	return tree;
}


void ShowRegionTree(
    TreeScreen &screen, const RegionTree &tree, const Content::ContentSet &content,
    const Query::RegionView &region, std::span<const Query::PortView> ports, double fixedStep,
    std::string_view nodeId)
{
	const RegionSeen seen{tree, content, region, ports, fixedStep};
	screen.queue = seen.Queue();
	std::vector<TreeDetail> details;
	for (const RegionItem &item : tree.items)
	{
		const TreeDetail &detail = details.emplace_back(seen.Describe(item));
		TreeNode &node = screen.nodes.emplace_back();
		node.id = detail.id;
		node.name = detail.name;
		node.state = detail.state;
		node.rank = detail.rank;
		node.ranks = detail.ranks;
		node.pips = Pips(detail.rank, detail.ranks);
		node.offered = true;
		node.standing = detail.standing;
		node.underWay = detail.underWay;
		for (const TreeProject &project : screen.queue)
			if (project.itemId == item.id)
				node.progress = std::max(node.progress, project.percent);
	}
	std::vector<bool> lit;
	for (const TreeConnector &connector : tree.layout.connectors)
		lit.push_back(seen.Leads(tree.items[connector.from], tree.items[connector.to]));
	Lay(screen, tree.layout, lit);
	Choose(screen, std::move(details), nodeId);
}
} // namespace Manifest::Client
