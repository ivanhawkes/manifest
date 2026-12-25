#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <manifest/company/Company.h>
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

	// A region's: how many stand of a facility built again and again, 0 for any other item, and whether
	// a project of it is in the queue, with the percent of its work done.
	int standing{0};
	bool underWay{false};
	int progress{0};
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

// Something a node's next rank needs: an item by its ID, at a rank, 0 for a facility; or any one of it
// and the others. One not met is coming where a project before it in the queue gives it.
struct TreeNeed
{
	std::string id;
	std::string name;
	int rank{1};
	bool met{false};
	bool coming{false};
	std::vector<std::string> others{};

	bool operator==(const TreeNeed &) const = default;
};

// Goods a region's project or a station's upgrade takes: the totes held for it and those it needs.
struct TreeGood
{
	std::string itemId;
	std::uint64_t held{0};
	std::uint64_t totes{0};

	bool operator==(const TreeGood &) const = default;
};

// A ship a dry dock sells (Company::BuyShip): its hold in totes, its price there, how far the company's
// credits fall short of it, and why it cannot be bought now, by the last part of each reason's key
// under manifest.trees.yard.refused.
struct HullForSale
{
	std::string hullId;
	std::uint64_t hold{0};
	std::int64_t price{0};
	std::int64_t shortOf{0};
	std::vector<std::string> refusals;
	bool buyable{false};

	bool operator==(const HullForSale &) const = default;
};

// A ship of the company's docked there, and what the dock pays for it (Company::SellShip), or why it is
// not sold, as above; and whether the player has asked to sell it, and is to be asked if they mean it.
struct ShipToSell
{
	std::string shipId;
	std::string displayName;
	std::int64_t resale{0};
	std::vector<std::string> refusals;
	bool sellable{false};
	bool asked{false};

	bool operator==(const ShipToSell &) const = default;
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

	// Of the cost at a station that sells it (Company::UpgradePrice): the operator's share, and its
	// rate in basis points of the list price; and what it would cost there without the refit docks, 0
	// at one that has none.
	std::int64_t share{0};
	int shareBps{0};
	std::int64_t undiscounted{0};

	// One company's part of a station's storage (kSpaceStat), as now and next are the whole.
	double nowEach{0.0};
	double nextEach{0.0};
	std::vector<std::string> refusals;
	bool buyable{false};

	// A region's: the project that gives its next rank, empty for none, with the rank, its goods, the
	// most days of its work, and the percent of AI capability it takes and the region has; how many
	// stand of a facility built again and again; and whether a project of it is in the queue. Buyable
	// is that the project can be queued.
	std::string projectId;
	int nextRank{0};
	std::vector<TreeGood> goods;
	std::uint32_t days{0};
	int capability{0};
	int capabilityHas{0};
	int standing{0};
	bool underWay{false};

	// A dry dock's, at a station that has it: the ships it sells, the name one bought now has unless
	// the player gives another (Company::NextShipName), empty when none can be, and the company's
	// docked there.
	bool yard{false};
	std::string newName;
	std::vector<HullForSale> hulls;
	std::vector<ShipToSell> ships;

	bool operator==(const TreeDetail &) const = default;
};

// What a tier of a system changes, in the player's units: the hold in totes, the reaction mass tanks in
// tonnes, the oxygen bank's days, and the percent of the air an algae recycler supplies.
inline constexpr std::string_view kHoldStat = "hold";
inline constexpr std::string_view kTanksStat = "tanks";
inline constexpr std::string_view kOxygenStat = "oxygen";
inline constexpr std::string_view kRecyclerStat = "recycler";

// And a station's upgrade: its operator's share of a ship's upgrade and what is taken off its price, in
// percent, and the totes its market stores for sale.
inline constexpr std::string_view kShareStat = "share";
inline constexpr std::string_view kDiscountStat = "discount";
inline constexpr std::string_view kSpaceStat = "space";

// A project of a region's queue: what it gives, by its item's ID, at which of its ranks, 0 for an item
// of one; its phase, Manifest.World.ProjectPhase's name; the totes it holds of those it needs, and of
// those it holds, the ones still to come down from the station (L128); the percent of its work done;
// and whether it can be taken out of the queue.
struct TreeProject
{
	std::string projectId;
	std::string itemId;
	std::string name;
	int rank{0};
	std::string phase;
	std::uint64_t held{0};
	std::uint64_t totes{0};
	std::uint64_t waiting{0};
	int percent{0};
	bool cancellable{false};

	bool operator==(const TreeProject &) const = default;
};

// The kinds of tree (TreeScreen::kind).
inline constexpr std::string_view kShipTrees = "ships";
inline constexpr std::string_view kRegionTrees = "regions";
inline constexpr std::string_view kStationTrees = "stations";

// Why a station's tree can be shown (TreeSubject::mark): the player operates it, or only has a ship
// there.
inline constexpr std::string_view kOperatedMark = "operated";
inline constexpr std::string_view kDockedMark = "docked";

// A ship, a region or a station whose tree can be shown.
struct TreeSubject
{
	std::string id;
	std::string name;
	bool chosen{false};
	std::string mark{};

	bool operator==(const TreeSubject &) const = default;
};

// The control that posts a station's share of ships' upgrades or of whole ships
// (World::Fees::upgradeShareBps, shipShareBps): the share shown in basis points, and in steps of the
// tuning's above the least, of so many to the most; and for one of what it is taken of, the first of
// the game mode's skills sold for a ship or the cheapest hull, what its buyer would pay and the
// operator get. Its example is empty where nothing is, as for ships at a station with no dry dock.
struct ShareRow
{
	int bps{0};
	int step{0};
	int steps{0};
	std::string exampleId;
	std::int64_t price{0};
	std::int64_t share{0};

	bool operator==(const ShareRow &) const = default;
};

// The skill trees' window: the trees of its kind, and the one chosen. A region's is known, with its
// treasury and queue, to its governor alone; of another's the window says what any player may see. Its
// tendering is whether its development policy has its queue's goods tendered for: "on", "off", or why
// the project gathering its goods waits, Manifest.World.DevelopmentWait's name; with the spending limit
// as the player has it, and whether a policy that is on has another. A station's says whether the
// player operates it, whether it sells ships' upgrades and its operator's shares of them and of whole
// ships, as the operator has them on the screen, with changes not applied yet when edited.
struct TreeScreen
{
	std::string kind;
	std::vector<TreeSubject> subjects;
	std::string subjectId;
	bool known{true};
	std::int64_t treasury{0};
	std::string tendering;
	std::int64_t spendingLimit{0};
	bool limitEdited{false};
	std::vector<TreeProject> queue;
	bool operated{false};
	bool sells{false};
	ShareRow share{};
	ShareRow shipShare{};
	bool shareEdited{false};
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

// The game mode's systems for a ship, or its upgrades for a station, in its order, placed.
struct SystemTree
{
	std::vector<const Core::SkillNode *> skills;
	TreeLayout layout;
};

SystemTree MakeShipTree(const Content::ContentSet &content);
SystemTree MakeStationTree(const Content::ContentSet &content);

// The offer a ship's or a station's tiers of the skill are bought by, null for one none sells.
const Content::OfferDefinition *OfferOf(const Content::ContentSet &content, std::string_view skillId);

// The tier of the skill among those fitted, 0 for none.
int TierOf(std::span<const World::Fitting> fitted, std::string_view skillId);

// The upgrades of the venue's station, none for one the snapshot shows none of.
std::span<const World::Fitting> UpgradesOf(const Query::Snapshot &snapshot, std::string_view venueId);

// What a tier of a ship's offer costs at the venue, by the upgrades and the fees the snapshot shows of
// it: what Company::Upgrade is to be sent. A venue it shows no fees of sells at the offer's cost.
Company::UpgradeCharge ChargeAt(
    const Query::Snapshot &snapshot, const Content::ContentSet &content, std::string_view venueId,
    const Content::OfferDefinition &offer);

// The same for a hull with a price: what Company::BuyShip is to be sent.
Company::UpgradeCharge HullChargeAt(
    const Query::Snapshot &snapshot, const Content::ContentSet &content, std::string_view venueId,
    const Content::ShipClassSpec &hull);

ShareRow MakeShare(
    const Content::ContentSet &content, std::span<const World::Fitting> upgrades, int shareBps);

ShareRow MakeShipShare(
    const Content::ContentSet &content, std::span<const World::Fitting> upgrades, int shareBps);

// The tree of the company's ship on the screen, the node of the ID in detail: the first that can be
// bought, or is sold, for an ID it has not. A tier is priced and refused here as Company::Upgrade
// would, at the station the ship is docked at.
void ShowShipTree(
    TreeScreen &screen, const SystemTree &tree, const Content::ContentSet &content,
    const Query::Snapshot &snapshot, const Query::ShipView &ship, std::string_view nodeId);

// The tree of the venue's station on the screen, with its shares of ships' upgrades and of ships, the
// node of the ID in detail. For its operator, with the goods the next tier takes, refused as
// Company::UpgradeStation would refuse it; for any other, what the station has. Its dry dock's has the
// ships bought and sold there, for anyone.
void ShowStationTree(
    TreeScreen &screen, const SystemTree &tree, const Content::ContentSet &content,
    const Query::Snapshot &snapshot, const std::string &venueId, bool operated,
    std::string_view nodeId);

// What the tuning's projects give a region, each item once, placed: a skill, by its projects a rank; a
// facility, its ID Facility and its kind; or what else a project gives, by the project's ID.
struct RegionItem
{
	std::string id;
	std::string name;
	std::string about;

	// By rank, one for all but a skill.
	std::vector<const Content::ProjectDefinition *> projects;
	bool repeats{false};
};

struct RegionTree
{
	std::vector<RegionItem> items;
	TreeLayout layout;
};

// The remediation is a restorable region's alone (Query::RegionView, L33): no other can queue it.
RegionTree MakeRegionTree(const Content::ContentSet &content, bool restorable);

// A facility kind's item ID.
std::string FacilityItem(Content::FacilityKind kind);

// The region's queue, and its tree with the node of the ID in detail, for a region whose knowledge
// the snapshot has. A project is refused where Procurement::Queue would refuse it, and where nothing
// known or before it in the queue gives what it needs, since it would hold the queue up.
void ShowRegionTree(
    TreeScreen &screen, const RegionTree &tree, const Content::ContentSet &content,
    const Query::RegionView &region, std::span<const Query::PortView> ports, double fixedStep,
    std::string_view nodeId);
} // namespace Manifest::Client
