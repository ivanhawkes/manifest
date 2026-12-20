#include <manifest/progression/ProgressionManager.h>

#include <algorithm>
#include <format>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <jettison/core/Text.h>


namespace Manifest::Core
{
namespace
{
enum class Visit
{
	Unvisited,
	Visiting,
	Visited
};


// The walk ValidateSkillGraph makes over the prerequisites, depth first, each skill finished after
// the skills it requires.
struct GraphWalk
{
	const Skills &skills;
	const std::map<std::string, std::size_t, std::less<>> &records;
	std::vector<Visit> states;
	std::vector<std::size_t> stack;

	// The member of an exclusive group a skill reaches, and the skill after it on the way there: the
	// prerequisite it is reached through, or the member itself from its own record.
	struct Reached
	{
		std::size_t member;
		std::size_t next;
	};

	// Per finished skill: the one member of each exclusive group it reaches, itself included.
	std::vector<std::map<std::string, Reached, std::less<>>> rivals;
};


// Adds the skills on the way from a finished skill to the member it reaches, both included, those
// there already left as they are.
void AddPath(
    const GraphWalk &walk, std::size_t record, const std::string &group,
    std::vector<std::size_t> &records)
{
	for (;;)
	{
		if (std::ranges::find(records, record) == records.end())
			records.push_back(record);
		const GraphWalk::Reached &reached = walk.rivals[record].find(group)->second;
		if (reached.member == record)
			return;
		record = reached.next;
	}
}


// A skill still on the stack closes a cycle; a group reached through two members is a conflict, found
// at the skill that joins them, since the skills it requires were finished before it.
std::optional<SkillGraphError> Walk(GraphWalk &walk, std::size_t record)
{
	walk.states[record] = Visit::Visiting;
	walk.stack.push_back(record);

	const SkillNode &skill = walk.skills[record];
	std::map<std::string, GraphWalk::Reached, std::less<>> reached;
	if (!skill.exclusiveGroupId.empty())
		reached.emplace(skill.exclusiveGroupId, GraphWalk::Reached{record, record});

	for (const Prerequisite &prerequisite : skill.requiredSkills)
	{
		const std::size_t target = walk.records.find(prerequisite.nodeId)->second;
		if (walk.states[target] == Visit::Visiting)
		{
			std::vector<std::size_t> cycle(std::ranges::find(walk.stack, target), walk.stack.end());
			std::vector<std::string> path;
			path.reserve(cycle.size() + 1);
			for (const std::size_t member : cycle)
				path.push_back(walk.skills[member].skillId);
			path.push_back(prerequisite.nodeId);
			return SkillGraphError{
			    std::move(cycle), "requires",
			    std::format("form a prerequisite cycle: {}", Jettison::Core::Join(path, " -> "))};
		}

		if (walk.states[target] == Visit::Unvisited)
			if (std::optional<SkillGraphError> error = Walk(walk, target))
				return error;

		for (const auto &[group, rival] : walk.rivals[target])
		{
			const auto [held, added] = reached.emplace(group, GraphWalk::Reached{rival.member, target});
			if (added || held->second.member == rival.member)
				continue;
			std::vector<std::size_t> records{record};
			if (held->second.member != record)
				AddPath(walk, held->second.next, group, records);
			AddPath(walk, target, group, records);
			return SkillGraphError{
			    std::move(records), "requires",
			    std::format(
			        "reach both '{}' and '{}' of exclusive group '{}': it can never be researched",
			        walk.skills[held->second.member].skillId, walk.skills[rival.member].skillId,
			        group)};
		}
	}

	walk.stack.pop_back();
	walk.states[record] = Visit::Visited;
	walk.rivals[record] = std::move(reached);

	return std::nullopt;
}
} // namespace


std::optional<SkillGraphError> ValidateSkillGraph(const Skills &skills)
{
	std::map<std::string, std::size_t, std::less<>> records;
	for (std::size_t record = 0; record < skills.size(); ++record)
	{
		const SkillNode &skill = skills[record];
		if (skill.skillId.empty())
			return SkillGraphError{{record}, "skillId", "is required"};
		if (const auto [first, added] = records.emplace(skill.skillId, record); !added)
			return SkillGraphError{{record, first->second}, "skillId", "is given twice"};
		if (skill.maxTiers < 1)
			return SkillGraphError{{record}, "maxTiers", "must be at least 1"};
		if (skill.resourceCostPerTier < 0)
			return SkillGraphError{{record}, "resourceCostPerTier", "must not be below 0"};
	}

	for (std::size_t record = 0; record < skills.size(); ++record)
		for (const Prerequisite &prerequisite : skills[record].requiredSkills)
		{
			const auto target = records.find(prerequisite.nodeId);
			if (target == records.end())
				return SkillGraphError{
				    {record}, "requires", std::format("'{}' names no skill", prerequisite.nodeId)};
			const int reach = skills[target->second].maxTiers;
			if (prerequisite.requiredTier < 1 || prerequisite.requiredTier > reach)
				return SkillGraphError{
				    {record, target->second},
				    "requires",
				    std::format(
				        "'{}' asks for tier {}, of {}", prerequisite.nodeId, prerequisite.requiredTier,
				        reach)};
		}

	GraphWalk walk{
	    .skills = skills,
	    .records = records,
	    .states = std::vector<Visit>(skills.size(), Visit::Unvisited),
	    .stack = {},
	    .rivals = std::vector<std::map<std::string, GraphWalk::Reached, std::less<>>>(skills.size())};
	for (std::size_t record = 0; record < skills.size(); ++record)
		if (walk.states[record] == Visit::Unvisited)
			if (std::optional<SkillGraphError> error = Walk(walk, record))
				return error;

	return std::nullopt;
}


bool ProgressionManager::Build(const Skills &nodes, std::string &errorMessage)
{
	errorMessage.clear();

	m_registry.clear();
	m_unlockedTiers.clear();
	m_chosenRivals.clear();
	m_resources = 0;

	if (const std::optional<SkillGraphError> error = ValidateSkillGraph(nodes))
	{
		errorMessage = std::format(
		    "skill '{}': {} {}.", nodes[error->records.front()].skillId, error->field, error->problem);
		return false;
	}

	for (const SkillNode &node : nodes)
		m_registry.emplace(node.skillId, node);

	return true;
}


int ProgressionManager::GetCurrentTier(const std::string &nodeId) const
{
	const auto entry = m_unlockedTiers.find(nodeId);

	return entry != m_unlockedTiers.end() ? entry->second : 0;
}


int ProgressionManager::GetMaxTiers(const std::string &nodeId) const
{
	const auto entry = m_registry.find(nodeId);

	return entry != m_registry.end() ? entry->second.maxTiers : 0;
}


bool ProgressionManager::IsGroupLocked(const std::string &groupId) const
{
	return m_chosenRivals.contains(groupId);
}


bool ProgressionManager::IsNodeLockedOut(const std::string &nodeId) const
{
	return LockedOutBy(nodeId).has_value();
}


std::optional<std::string> ProgressionManager::LockedOutBy(const std::string &nodeId) const
{
	if (!m_registry.contains(nodeId))
		return std::nullopt;

	// The node, then all it requires, nearest first. An unlocked one stays upgradeable, as does all it
	// was unlocked by.
	std::vector<std::string> required{nodeId};
	for (std::size_t at = 0; at < required.size(); ++at)
	{
		const SkillNode &node = m_registry.find(required[at])->second;
		if (GetCurrentTier(node.skillId) > 0)
			continue;
		if (const auto chosen = m_chosenRivals.find(node.exclusiveGroupId);
		    chosen != m_chosenRivals.end())
			return std::format(
			    "{}its rival '{}' of exclusive group '{}' was chosen",
			    at == 0 ? "" : std::format("it needs '{}', and ", node.skillId), chosen->second,
			    chosen->first);
		for (const Prerequisite &prerequisite : node.requiredSkills)
			if (std::ranges::find(required, prerequisite.nodeId) == required.end())
				required.push_back(prerequisite.nodeId);
	}
	return std::nullopt;
}


UpgradeOutcome ProgressionManager::TryUpgrade(const std::string &nodeId)
{
	const auto entry = m_registry.find(nodeId);
	if (entry == m_registry.end())
		return {UpgradeResult::UnknownNode, std::format("no skill '{}' in the tree.", nodeId)};

	const SkillNode &node = entry->second;
	const int currentTier = GetCurrentTier(nodeId);

	if (currentTier >= node.maxTiers)
		return {
		    UpgradeResult::MaxTier,
		    std::format("already at tier {} of {}.", node.maxTiers, node.skillId)};

	if (const std::optional<std::string> lock = LockedOutBy(nodeId))
		return {UpgradeResult::ExclusiveLock, std::format("locked out: {}.", *lock)};

	for (const auto &prerequisite : node.requiredSkills)
		if (GetCurrentTier(prerequisite.nodeId) < prerequisite.requiredTier)
			return {
			    UpgradeResult::Prerequisites,
			    std::format(
			        "requires tier {} of '{}'.", prerequisite.requiredTier, prerequisite.nodeId)};

	if (node.resourceCostPerTier > m_resources)
		return {
		    UpgradeResult::InsufficientResources,
		    std::format(
		        "costs {} resources, only {} available.", node.resourceCostPerTier, m_resources)};

	m_resources -= node.resourceCostPerTier;

	const int tier = currentTier + 1;
	m_unlockedTiers[nodeId] = tier;

	// The first tier of a node locks out every rival in its exclusive group.
	if (tier == 1 && !node.exclusiveGroupId.empty())
		m_chosenRivals.emplace(node.exclusiveGroupId, nodeId);

	return {};
}


int ProgressionManager::GetResources() const
{
	return m_resources;
}


void ProgressionManager::SetResources(int amount)
{
	m_resources = std::max(0, amount);
}


std::string ProgressionManager::Describe(const std::string &nodeId) const
{
	const auto entry = m_registry.find(nodeId);
	if (entry == m_registry.end())
	{
		return "no skill '" + nodeId + "' in the tree.";
	}

	const SkillNode &node = entry->second;

	std::ostringstream line;
	line << node.skillId << " tier " << GetCurrentTier(nodeId) << "/" << node.maxTiers << " cost "
	     << node.resourceCostPerTier << "/tier";

	if (!node.requiredSkills.empty())
	{
		line << " requires";
		for (const auto &prerequisite : node.requiredSkills)
		{
			line << " " << prerequisite.nodeId << " " << prerequisite.requiredTier;
		}
	}

	if (const std::optional<std::string> lock = LockedOutBy(nodeId))
	{
		line << " [locked out: " << *lock << "]";
	}
	else if (!node.exclusiveGroupId.empty())
	{
		line << " [rival group " << node.exclusiveGroupId << "]";
	}

	return line.str();
}


std::string ProgressionManager::Summary() const
{
	int unlockedNodes = 0;
	int tiers = 0;

	for (const auto &entry : m_unlockedTiers)
	{
		if (entry.second > 0)
		{
			++unlockedNodes;
		}

		tiers += entry.second;
	}

	std::ostringstream line;
	line << m_registry.size() << " nodes, " << unlockedNodes << " unlocked, " << tiers
	     << " tiers, resources " << m_resources << ", locked groups";

	if (m_chosenRivals.empty())
	{
		line << " none";
	}
	else
	{
		for (const auto &[group, chosen] : m_chosenRivals)
		{
			line << " " << group;
		}
	}

	return line.str();
}


const std::map<std::string, SkillNode> &ProgressionManager::GetRegistry() const
{
	return m_registry;
}
} // namespace Manifest::Core
