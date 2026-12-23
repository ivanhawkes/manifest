#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>


namespace Manifest::Core
{
// The configuration records, as Jettison's DefinitionRegistry reads them through Manifest::Content
// (docs/content.md, "Loading and validation"). A field a file leaves out keeps its initialiser here;
// which fields are required, and every rule between records, is the content set's validation, not the
// reader's.

enum class NodeType
{
	Tech,
	Skill
};

// Each enumeration's count, raised with each enumerator added: its registration refuses fewer names
// (Reflect's ExpectCount).
inline constexpr std::size_t kNodeTypeCount = 2;

// Defines a prerequisite with a specific tier requirement.
struct Prerequisite
{
	std::string nodeId;
	int requiredTier{1};
};

struct AgeNode
{
	// Identifier of the age: the ageId an item names as its age, and the id the
	// skillId of the age's gate in the tree repeats.
	std::string ageId;

	// Display name of the age.
	std::string displayName;

	// Description of the age.
	std::string description;
};

using Ages = std::vector<AgeNode>;

struct CategoryNode
{
	// Identifier of the category: the categoryId an item names as its category.
	std::string categoryId;

	// Display name of the category.
	std::string displayName;

	// Type of the category; empty means the categoryId.
	std::string type;

	// Description of the category; empty means the displayName.
	std::string description;
};

using Categories = std::vector<CategoryNode>;

// Registered by the names the authored files use.
enum class TradeUnit
{
	Carat,
	TroyOunce,
	Kilogram,
	Tonne,
	Litre,
	Kilolitre,
	CubicMetre,
	Barrel,
	MMBtu,
	Unit,
	Sheet,
	SquareMetre
};

inline constexpr std::size_t kTradeUnitCount = 12;

// The container a good is held, moved and traded in: a tote, or a case for the dearest goods (D-104).
enum class Container
{
	Tote,
	Case
};

struct ItemNode
{
	// Identifier of the item: the itemId a game-mode file names to select the good.
	std::string itemId;

	// Display name of the item.
	std::string displayName;

	// Description of the item.
	std::string description;

	// Category and age links: each names a loaded definition.
	std::string categoryId;
	std::string ageId;

	// The number of units that can fit into one cubic metre of storage.
	double unitsPerCubicMetre{0.0};

	// Universal base price of the item: Decimal text as authored, parsed by Decimal::TryParse
	// where it is used, since a float in between would round the microcredits.
	std::string basePrice;

	// The type of units of measurement for this type of item.
	std::optional<TradeUnit> unitType;

	// Specific gravity of the item's material against water at sea level, so 1.0
	// is 1000 kilograms per cubic metre.
	double density{0.0};

	// Packing factor of the item. The fraction of a storage cube the product
	// fills, counting packaging, dunnage and the voids between the pieces, so the
	// mass in a cubic metre is density x 1000 x packFactor kilograms.
	double packFactor{0.0};

	// Sold only to a company the venue's operator, a polity, licenses, and never bought from one
	// (W22b; docs/ships-plan.md, "The licence"): the pulse drive's units.
	bool licensed{false};

	// What each count of the good is of: "totes" in a name is its cases for a good kept in them.
	Container container{Container::Tote};
};

using Items = std::vector<ItemNode>;

// Goods are held, moved and traded in totes (D-078, D-087): an IBC is a full container of one cubic
// metre, an item's unitsPerCubicMetre in its unit, and a tote an eighth of one, a full container
// 500 mm a side. Every count of goods is in totes, eight to the IBC, or in cases of a litre for a good
// kept in them (Container), which a hold takes by their volume.
inline constexpr std::uint64_t kTotesPerIbc = 8;
inline constexpr std::uint64_t kLitresPerIbc = 1000;
inline constexpr std::uint64_t kLitresPerTote = kLitresPerIbc / kTotesPerIbc;
inline constexpr std::uint64_t kLitresPerCase = 1;

// The most a hull's hold carries is the largest pad class's envelope, the titan's 1,000 x 250 x 200 m
// (data/docks/pads/titan.yaml): no hold is bigger than its hull. Content and the commands each refuse a
// hull over it.
inline constexpr std::uint64_t kMaxHoldTotes = 50'000'000 * kTotesPerIbc;

// The most one owner holds of one item at one venue's warehouse: a hundred of the largest holds.
// Even in diamonds' carats, 9,653 to the case, that many is below 2^53 units.
inline constexpr std::uint64_t kMaxWarehouseTotes = 100 * kMaxHoldTotes;

struct SkillNode
{
	// Identifier of the node: the skillId a game-mode file names to select the node,
	// the skillId of the age whose gate a Tech node is, and the nodeId a
	// prerequisite names.
	std::string skillId;

	// Display name of the skill; empty means the skillId.
	std::string displayName;

	// Description of the skill.
	std::string description;

	// Type of the node (Tech or Skill).
	NodeType nodeType{NodeType::Skill};

	// Maximum number of tiers this skill can have. Must be at least 1.
	int maxTiers{1};

	// List of skills required to unlock this skill: the YAML key "requires".
	std::vector<Prerequisite> requiredSkills;

	// Amount of resources required to unlock this skill.
	int resourceCostPerTier{1};

	// ID of the effect that this skill targets.
	std::string targetEffectID;

	// Mutual exclusion group ID.
	// If empty, this node has no rival choices.
	// If populated, only ONE node sharing this group ID can be unlocked.
	std::string exclusiveGroupId;

	// Layout metadata for UI Rendering.
	float gridX{0.0f};
	float gridY{0.0f};
};

using Skills = std::vector<SkillNode>;

// A game mode resolved: its goods and skill nodes, each in the mode's order.
struct GameModeNode
{
	Items items;
	Skills skills;
};
} // namespace Manifest::Core
