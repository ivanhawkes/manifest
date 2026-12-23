#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <manifest/content/Content.h>
#include <manifest/query/Query.h>

namespace Manifest::Client
{
// The skill trees' windows (docs/client.md, "The skill trees"): what they draw, made from the content
// and the player's snapshot, with nothing of the UI in it.

// An item to place in a tree: its ID, and what must come first, each need met by any one of the items
// it names.
struct TreeItem
{
	std::string id;
	std::vector<std::vector<std::string>> needs;
};

struct TreeCell
{
	int column{0};
	int row{0};

	bool operator==(const TreeCell &) const = default;
};

// A line from one item to another that needs it, by their places in the list. In the gap before the
// other's column it turns in its own lane of so many, one for each item whose lines turn there, so two
// items' lines are never drawn as one.
struct TreeConnector
{
	std::size_t from{0};
	std::size_t to{0};
	int lane{1};
	int lanes{1};
};

struct TreeLayout
{
	// Each item's, in the items' order.
	std::vector<TreeCell> cells;
	std::vector<TreeConnector> connectors;
	int columns{0};
	int rows{0};
};

// The items laid out left to right by what must come first: each in a column past everything it needs,
// what follows from it on its own row where that is free, no two in one cell. A need already behind
// another of the item's has no line of its own. Items nothing joins share the first rows; the groups
// joined follow, side by side once they are more rows than a window shows.
TreeLayout PlaceTree(std::span<const TreeItem> items);

// The states a node's frame shows (TreeNode::state).
inline constexpr std::string_view kTreeLocked = "locked";
inline constexpr std::string_view kTreeWanting = "wanting";
inline constexpr std::string_view kTreeOpen = "open";
inline constexpr std::string_view kTreePartial = "partial";
inline constexpr std::string_view kTreeComplete = "complete";

// A node as the window draws it: the item's ID, which its pictures are named by, and its name, the
// content's until the client words it; its cell; and its state: complete at its last rank, partial at
// one before it, open while its first can be had now, wanting while that lacks only credits, a berth or
// a place in the hull, and otherwise locked. Its ranks are pips, 1 for one it has. One no offer sells
// is not offered; one whose next rank lacks nothing it needs first has its cost, poor where the company
// cannot pay it.
struct TreeNode
{
	std::string id;
	std::string name;
	std::string initials;
	std::string picture;
	int column{0};
	int row{0};
	std::string state;
	int rank{0};
	int ranks{1};
	std::vector<int> pips;
	std::int64_t cost{0};
	bool poor{false};
	bool offered{false};
	bool chosen{false};

	bool operator==(const TreeNode &) const = default;
};

// A connector, lit once what it leads from is met.
struct TreeLink
{
	int fromColumn{0};
	int fromRow{0};
	int toColumn{0};
	int toRow{0};
	int lane{1};
	int lanes{1};
	bool lit{false};

	bool operator==(const TreeLink &) const = default;
};

// Something a node's next rank needs: an item by its ID, at a rank.
struct TreeNeed
{
	std::string id;
	std::string name;
	int rank{1};
	bool met{false};

	bool operator==(const TreeNeed &) const = default;
};

// The node chosen, in full: what its next tier needs, and what it changes, by the stat's name
// (kHoldStat and the rest) as it is and as it would be; the tier's cost, how far the company's credits
// fall short of it, and why it cannot be bought now, by the last part of each reason's key under
// manifest.trees.refused, none for one that can (buyable).
struct TreeDetail
{
	std::string id;
	std::string name;
	std::string about;
	std::string state;
	int rank{0};
	int ranks{1};
	bool offered{false};
	std::vector<TreeNeed> needs;
	std::string stat;
	double now{0.0};
	double next{0.0};
	std::int64_t cost{0};
	std::int64_t shortOf{0};
	std::vector<std::string> refusals;
	bool buyable{false};

	bool operator==(const TreeDetail &) const = default;
};

// What a tier of a system changes, in the player's units: the hold in totes, the reaction mass tanks in
// tonnes, the oxygen bank's days, and the percent of the air an algae recycler supplies.
inline constexpr std::string_view kHoldStat = "hold";
inline constexpr std::string_view kTanksStat = "tanks";
inline constexpr std::string_view kOxygenStat = "oxygen";
inline constexpr std::string_view kRecyclerStat = "recycler";

// A ship whose tree can be shown.
struct TreeSubject
{
	std::string id;
	std::string name;
	bool chosen{false};

	bool operator==(const TreeSubject &) const = default;
};

// The skill trees' window.
struct TreeScreen
{
	std::vector<TreeSubject> subjects;
	std::vector<TreeNode> nodes;
	std::vector<TreeLink> links;
	int columns{0};
	int rows{0};
	TreeDetail detail;

	// The client's, for the frame it draws in: larger words at the side where there is room, and, in
	// dp, the size of a node's text, which its own measures follow, a column's width, the gap at its
	// end the lines turn in, a row's height, and how far down it a line meets an icon.
	bool large{false};
	float textSize{0.0F};
	float columnWidth{0.0F};
	float gap{0.0F};
	float rowHeight{0.0F};
	float middle{0.0F};

	bool operator==(const TreeScreen &) const = default;
};

// The ship systems of the game mode, in its order, placed.
struct ShipTree
{
	std::vector<const Core::SkillNode *> skills;
	TreeLayout layout;
};

ShipTree MakeShipTree(const Content::ContentSet &content);

// The offer of the skill a company's ship buys its tiers by, null for one none sells.
const Content::OfferDefinition *OfferOf(const Content::ContentSet &content, std::string_view skillId);

// The tier of the skill the ship has, 0 for none.
int TierOf(const Query::ShipView &ship, std::string_view skillId);

// The tree of the company's ship on the screen, the node of the ID in detail: the first that can be
// bought, or is sold, for an ID it has not. A tier is refused here as Company::Upgrade would refuse it.
void ShowShipTree(
    TreeScreen &screen, const ShipTree &tree, const Content::ContentSet &content,
    const Query::CompanyView &company, const Query::ShipView &ship, std::string_view nodeId);
} // namespace Manifest::Client
