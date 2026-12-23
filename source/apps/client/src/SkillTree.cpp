#include <manifest/client/SkillTree.h>

#include <algorithm>
#include <iterator>
#include <map>
#include <optional>
#include <ranges>
#include <set>
#include <tuple>
#include <utility>

#include <manifest/effects/EffectCatalogue.h>
#include <manifest/effects/ShipStats.h>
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


// The ship's node in full.
TreeDetail Describe(
    const Core::SkillNode &skill, const Content::ContentSet &content, const Query::CompanyView &company,
    const Query::ShipView &ship)
{
	const Content::OfferDefinition *pOffer = OfferOf(content, skill.skillId);
	const Content::ShipClassSpec *pHull = Content::FindHull(content, ship.hullId);
	TreeDetail detail;
	detail.id = skill.skillId;
	detail.name = skill.displayName;
	detail.about = skill.description;
	detail.rank = TierOf(ship, skill.skillId);
	detail.ranks = pOffer != nullptr ? pOffer->maxTier : skill.maxTiers;
	detail.offered = pOffer != nullptr;
	const bool complete = detail.rank >= detail.ranks;
	bool prepared = true;
	for (const Core::Prerequisite &need : skill.requiredSkills)
	{
		const Core::SkillNode *pNeeded = Content::FindSkill(content, need.nodeId);
		const bool met = TierOf(ship, need.nodeId) >= need.requiredTier;
		detail.needs.push_back(
		    {need.nodeId, pNeeded != nullptr ? pNeeded->displayName : need.nodeId, need.requiredTier,
		     met});
		prepared = prepared && met;
	}
	if (pHull != nullptr)
	{
		std::tie(detail.stat, detail.now) = Measured(content, *pHull, skill, ship.systems);
		if (pOffer != nullptr && !complete)
			detail.next =
			    Measured(content, *pHull, skill, WithNext(ship.systems, skill.skillId)).second;
	}
	if (pOffer != nullptr && !complete)
	{
		detail.cost = pOffer->cost;
		detail.shortOf = std::max<std::int64_t>(pOffer->cost - company.credits, 0);

		// In the order the command checks them (docs/companies.md, "Upgrades"), but all of them.
		const auto refuse = [&detail](bool refused, const char *pReason)
		{
			if (refused)
				detail.refusals.emplace_back(pReason);
		};
		refuse(ship.dockedAt.empty(), "notDocked");
		refuse(!ship.dockedAt.empty() && ship.journey && !ship.journey->Ended(), "settingOut");
		refuse(
		    pHull == nullptr || std::ranges::find(pHull->fitableEffects, skill.targetEffectID) ==
		                            pHull->fitableEffects.end(),
		    "noSlot");
		refuse(!prepared, "needs");
		refuse(detail.shortOf > 0, "credits");
		detail.buyable = detail.refusals.empty();
	}
	detail.state =
	    StateOf(detail.rank, detail.ranks, detail.buyable, detail.offered && prepared && !complete);
	return detail;
}
} // namespace


TreeLayout PlaceTree(std::span<const TreeItem> items)
{
	return Placing{items}.Place();
}


ShipTree MakeShipTree(const Content::ContentSet &content)
{
	ShipTree tree;
	std::vector<TreeItem> items;
	for (const Core::SkillNode &skill : content.gameMode.skills)
	{
		const Core::EffectDefinition *pEffect =
		    Core::EffectCatalogue::Default().Find(skill.targetEffectID);
		if (skill.nodeType != Core::NodeType::Skill || pEffect == nullptr ||
		    pEffect->domain != Core::EffectDomain::Ship)
			continue;
		tree.skills.push_back(&skill);
		TreeItem &item = items.emplace_back(TreeItem{skill.skillId, {}});
		for (const Core::Prerequisite &need : skill.requiredSkills)
			item.needs.push_back({need.nodeId});
	}
	tree.layout = PlaceTree(items);
	return tree;
}


const Content::OfferDefinition *OfferOf(const Content::ContentSet &content, std::string_view skillId)
{
	const auto offer = std::ranges::find(content.offers, skillId, &Content::OfferDefinition::skillId);
	return offer == content.offers.end() ? nullptr : &*offer;
}


int TierOf(const Query::ShipView &ship, std::string_view skillId)
{
	const auto fitted = std::ranges::find(ship.systems, skillId, &World::Fitting::skillId);
	return fitted == ship.systems.end() ? 0 : fitted->tier;
}


void ShowShipTree(
    TreeScreen &screen, const ShipTree &tree, const Content::ContentSet &content,
    const Query::CompanyView &company, const Query::ShipView &ship, std::string_view nodeId)
{
	std::vector<TreeDetail> details;
	for (const Core::SkillNode *pSkill : tree.skills)
	{
		const TreeDetail &detail = details.emplace_back(Describe(*pSkill, content, company, ship));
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
	for (const TreeConnector &connector : tree.layout.connectors)
	{
		const std::vector<TreeNeed> &needs = details[connector.to].needs;
		lit.push_back(std::ranges::find(needs, details[connector.from].id, &TreeNeed::id)->met);
	}
	Lay(screen, tree.layout, lit);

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
} // namespace Manifest::Client
