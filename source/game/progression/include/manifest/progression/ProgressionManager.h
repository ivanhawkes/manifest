#pragma once

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <manifest/config/SimulationConfig.h>


namespace Manifest::Core
{
enum class UpgradeResult
{
	Success,
	UnknownNode,
	MaxTier,
	ExclusiveLock,
	Prerequisites,
	InsufficientResources
};

// What an upgrade came to and, when it was refused, why in words: which prerequisite is missing,
// which tier was reached, what the tier costs.
struct UpgradeOutcome
{
	UpgradeResult result{UpgradeResult::Success};
	std::string reason;
};

// A skill graph the game cannot play: the field and the problem, as content reports them, and the
// records of the skills given that are behind it, the one at fault first: a cycle's skills, or a
// skill and those on its way to each rival it requires.
struct SkillGraphError
{
	std::vector<std::size_t> records;
	std::string field;
	std::string problem;
};

// Checks skills as one graph: each with a skillId given once, at least one tier and a cost not below
// 0, each prerequisite a skill of the graph at a tier from 1 to its maxTiers, no prerequisite cycle,
// and no skill whose prerequisites, itself included, reach two members of one exclusive group: the
// first bought locks the other out, so the skill can never be researched.
std::optional<SkillGraphError> ValidateSkillGraph(const Skills &skills);

// Manages the skill tree: registration, graph validation, tier upgrades and the
// resource pool that pays for them.
//
// The registry is a std::map keyed by node id so iteration order is identical on every
// platform: the UI and the tests depend on that.
//
// This is library code: it writes nothing to the console. Every failure returns a
// reason, either as an UpgradeOutcome or as a message.
class ProgressionManager
{
  public:
	// Registers the nodes once ValidateSkillGraph accepts them, the message naming the skill and the
	// problem when it does not. Replaces any state built by an earlier call, including the resource
	// pool.
	bool Build(const Skills &nodes, std::string &errorMessage);

	// Tier reached by a node: 0 means locked.
	int GetCurrentTier(const std::string &nodeId) const;

	// maxTiers of a node, 0 when the node is unknown.
	int GetMaxTiers(const std::string &nodeId) const;

	// Unlocked groups: every node sharing one of these ids is locked out.
	bool IsGroupLocked(const std::string &groupId) const;

	// A node is locked out for good once a rival of its own, or of a node it requires, directly or
	// through others, has been unlocked.
	bool IsNodeLockedOut(const std::string &nodeId) const;

	// Upgrades one tier, spending resourceCostPerTier from the pool. Leaves the state
	// untouched when the upgrade is not allowed or not affordable.
	UpgradeOutcome TryUpgrade(const std::string &nodeId);

	// Resource pool: never negative.
	int GetResources() const;

	void SetResources(int amount);

	// One node as a line for the UI, for example "SkillMining tier 2/5 (cost 1/tier)".
	std::string Describe(const std::string &nodeId) const;

	// One line describing the whole tree for the UI.
	std::string Summary() const;

	// Nodes available to the UI, keyed by id, in sorted order.
	const std::map<std::string, SkillNode> &GetRegistry() const;

  private:
	// Why a node is locked out, naming the required node and the rival chosen, or none.
	std::optional<std::string> LockedOutBy(const std::string &nodeId) const;

	std::map<std::string, SkillNode> m_registry;
	std::map<std::string, int> m_unlockedTiers;

	// By exclusive group, the member unlocked, which locks the others out.
	std::map<std::string, std::string> m_chosenRivals;
	int m_resources{0};
};
} // namespace Manifest::Core
