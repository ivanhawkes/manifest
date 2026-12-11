#include "TestHelpers.h"

#include <string>
#include <vector>

#include <manifest/config/SimulationConfig.h>
#include <manifest/progression/ProgressionManager.h>


namespace
{
Manifest::Core::SkillNode MakeSkill(
    const std::string &id, int maxTiers = 1, int cost = 1, const std::string &exclusive = {},
    std::vector<Manifest::Core::Prerequisite> prerequisites = {})
{
	Manifest::Core::SkillNode node;
	node.skillId = id;
	node.displayName = id;
	node.nodeType = Manifest::Core::NodeType::Skill;
	node.maxTiers = maxTiers;
	node.resourceCostPerTier = cost;
	node.exclusiveGroupId = exclusive;
	node.requiredSkills = std::move(prerequisites);

	return node;
}


Manifest::Core::Prerequisite Needs(const std::string &id, int tier = 1)
{
	Manifest::Core::Prerequisite prerequisite;
	prerequisite.nodeId = id;
	prerequisite.requiredTier = tier;

	return prerequisite;
}
} // namespace


TEST_CASE("build_rejects_broken_nodes")
{
	Manifest::Core::ProgressionManager progression;
	std::string errorMessage;

	CHECK(!progression.Build({MakeSkill("")}, errorMessage));
	MANIFEST_CHECK_CONTAINS(errorMessage, "skillId is required");

	CHECK(!progression.Build({MakeSkill("SkillMining", 0)}, errorMessage));
	MANIFEST_CHECK_CONTAINS(errorMessage, "maxTiers must be at least 1");

	CHECK(!progression.Build({MakeSkill("SkillMining", 3, -1)}, errorMessage));
	MANIFEST_CHECK_CONTAINS(errorMessage, "resourceCostPerTier must not be below 0");

	CHECK(
	    !progression.Build({MakeSkill("SkillMining", 3, 1, {}, {Needs("SkillMining")})}, errorMessage));
	MANIFEST_CHECK_CONTAINS(errorMessage, "cycle: SkillMining -> SkillMining");

	CHECK(!progression.Build(
	    {MakeSkill("SkillSmelting"), MakeSkill("SkillMining", 3, 1, {}, {Needs("SkillSmelting", 0)})},
	    errorMessage));
	MANIFEST_CHECK_CONTAINS(errorMessage, "asks for tier 0, of 1");

	CHECK(!progression.Build({MakeSkill("SkillMining"), MakeSkill("SkillMining")}, errorMessage));
	MANIFEST_CHECK_CONTAINS(errorMessage, "skillId is given twice");
	CHECK(progression.GetRegistry().empty());

	// The tree takes a free tier; content holds the authored skills to one point.
	CHECK(progression.Build({MakeSkill("SkillMining", 3, 0)}, errorMessage));
}


TEST_CASE("build_reports_unknown_prerequisite")
{
	Manifest::Core::ProgressionManager progression;
	std::string errorMessage;

	CHECK(
	    !progression.Build({MakeSkill("SkillSmelting", 3, 1, {}, {Needs("Bellowing")})}, errorMessage));
	MANIFEST_CHECK_CONTAINS(errorMessage, "SkillSmelting");
	MANIFEST_CHECK_CONTAINS(errorMessage, "'Bellowing' names no skill");
}


TEST_CASE("build_detects_a_prerequisite_cycle")
{
	Manifest::Core::ProgressionManager progression;
	std::string errorMessage;

	const Manifest::Core::Skills nodes = {
	    MakeSkill("SkillSmelting", 3, 1, {}, {Needs("SkillMetalworking")}),
	    MakeSkill("SkillMetalworking", 3, 1, {}, {Needs("SkillSmelting")}),
	};

	CHECK(!progression.Build(nodes, errorMessage));
	MANIFEST_CHECK_CONTAINS(errorMessage, "cycle");

	// The walk follows the order the nodes are given, so the reported cycle path starts at the
	// first of them.
	MANIFEST_CHECK_CONTAINS(errorMessage, "SkillSmelting -> SkillMetalworking -> SkillSmelting");
}


TEST_CASE("build_rejects_a_tier_that_cannot_be_reached")
{
	Manifest::Core::ProgressionManager progression;
	std::string errorMessage;

	// Smelting asks for tier 4 of Mining, which only reaches tier 2.
	const Manifest::Core::Skills nodes = {
	    MakeSkill("SkillMining", 2),
	    MakeSkill("SkillSmelting", 3, 1, {}, {Needs("SkillMining", 4)}),
	};

	CHECK(!progression.Build(nodes, errorMessage));
	MANIFEST_CHECK_CONTAINS(errorMessage, "asks for tier 4, of 2");
}


TEST_CASE("build_rejects_a_prerequisite_that_competes_with_its_node")
{
	Manifest::Core::ProgressionManager progression;
	std::string errorMessage;

	// Pharmaceuticals requires Herbalism and competes with it in MedicinePath, so the
	// branch can never be researched.
	const Manifest::Core::Skills nodes = {
	    MakeSkill("SkillHerbalism", 4, 1, "MedicinePath"),
	    MakeSkill("SkillPharmaceuticals", 3, 1, "MedicinePath", {Needs("SkillHerbalism", 2)}),
	};

	CHECK(!progression.Build(nodes, errorMessage));
	MANIFEST_CHECK_CONTAINS(errorMessage, "MedicinePath");
	MANIFEST_CHECK_CONTAINS(errorMessage, "can never be researched");
}


TEST_CASE("build_rejects_a_rival_reached_through_a_chain")
{
	Manifest::Core::ProgressionManager progression;
	std::string errorMessage;

	// Fencing needs insurance, which needs the tribunal, which needs the warrant: buying the warrant
	// locks fencing out, so fencing can never be researched.
	const Manifest::Core::Skills nodes = {
	    MakeSkill("SkillWarrant", 1, 1, "CleanStanding"),
	    MakeSkill("SkillTribunal", 1, 1, {}, {Needs("SkillWarrant")}),
	    MakeSkill("SkillInsurance", 1, 1, {}, {Needs("SkillTribunal")}),
	    MakeSkill("SkillFencing", 1, 1, "CleanStanding", {Needs("SkillInsurance")}),
	};

	CHECK(!progression.Build(nodes, errorMessage));
	MANIFEST_CHECK_CONTAINS(errorMessage, "skill 'SkillFencing'");
	MANIFEST_CHECK_CONTAINS(errorMessage, "'SkillWarrant' of exclusive group 'CleanStanding'");
}


TEST_CASE("build_rejects_a_skill_joining_two_rivals")
{
	Manifest::Core::ProgressionManager progression;
	std::string errorMessage;

	// Amnesty is in no group, but its two branches need rivals of one.
	const Manifest::Core::Skills nodes = {
	    MakeSkill("SkillWarrant", 1, 1, "CleanStanding"),
	    MakeSkill("SkillStanding", 1, 1, "CleanStanding"),
	    MakeSkill("SkillPardon", 1, 1, {}, {Needs("SkillWarrant")}),
	    MakeSkill("SkillRansom", 1, 1, {}, {Needs("SkillStanding")}),
	    MakeSkill("SkillAmnesty", 1, 1, {}, {Needs("SkillPardon"), Needs("SkillRansom")}),
	};

	CHECK(!progression.Build(nodes, errorMessage));
	MANIFEST_CHECK_CONTAINS(errorMessage, "skill 'SkillAmnesty'");
	MANIFEST_CHECK_CONTAINS(errorMessage, "'SkillWarrant' and 'SkillStanding'");
}


TEST_CASE("build_accepts_shared_prerequisites_and_rivals_on_their_own_branches")
{
	Manifest::Core::ProgressionManager progression;
	std::string errorMessage;

	// The charter is under both rivals and reached twice by insurance; each rival heads a branch the
	// other does not touch.
	const Manifest::Core::Skills nodes = {
	    MakeSkill("SkillCharter"),
	    MakeSkill("SkillWarrant", 1, 1, "CleanStanding", {Needs("SkillCharter")}),
	    MakeSkill("SkillStanding", 1, 1, "CleanStanding", {Needs("SkillCharter")}),
	    MakeSkill("SkillTribunal", 1, 1, {}, {Needs("SkillWarrant"), Needs("SkillCharter")}),
	    MakeSkill("SkillInsurance", 1, 1, {}, {Needs("SkillTribunal"), Needs("SkillCharter")}),
	    MakeSkill("SkillRansom", 1, 1, {}, {Needs("SkillStanding")}),
	};

	CHECK(progression.Build(nodes, errorMessage));
	CHECK(errorMessage.empty());
}


TEST_CASE("tiers_stop_at_maxTiers")
{
	Manifest::Core::ProgressionManager progression;
	std::string errorMessage;

	CHECK(progression.Build({MakeSkill("SkillMining", 2, 1)}, errorMessage));
	progression.SetResources(100);

	CHECK_EQ(progression.GetCurrentTier("SkillMining"), 0);
	CHECK_EQ(progression.TryUpgrade("SkillMining").result, Manifest::Core::UpgradeResult::Success);
	CHECK_EQ(progression.GetCurrentTier("SkillMining"), 1);
	CHECK_EQ(progression.TryUpgrade("SkillMining").result, Manifest::Core::UpgradeResult::Success);
	CHECK_EQ(progression.GetCurrentTier("SkillMining"), 2);
	CHECK_EQ(progression.TryUpgrade("SkillMining").result, Manifest::Core::UpgradeResult::MaxTier);
	CHECK_EQ(progression.GetCurrentTier("SkillMining"), 2);
	CHECK_EQ(progression.GetMaxTiers("SkillMining"), 2);
	CHECK_EQ(progression.GetMaxTiers("Nope"), 0);
	CHECK_EQ(progression.TryUpgrade("Nope").result, Manifest::Core::UpgradeResult::UnknownNode);
}


TEST_CASE("prerequisites_gate_the_upgrade")
{
	Manifest::Core::ProgressionManager progression;
	std::string errorMessage;

	const Manifest::Core::Skills nodes = {
	    MakeSkill("SkillMining", 5, 1),
	    MakeSkill("SkillSmelting", 4, 1, {}, {Needs("SkillMining", 2)}),
	};

	CHECK(progression.Build(nodes, errorMessage));
	progression.SetResources(100);

	CHECK_EQ(
	    progression.TryUpgrade("SkillSmelting").result, Manifest::Core::UpgradeResult::Prerequisites);
	MANIFEST_CHECK_CONTAINS(
	    progression.TryUpgrade("SkillSmelting").reason, "requires tier 2 of 'SkillMining'");

	CHECK_EQ(progression.TryUpgrade("SkillMining").result, Manifest::Core::UpgradeResult::Success);
	CHECK_EQ(
	    progression.TryUpgrade("SkillSmelting").result, Manifest::Core::UpgradeResult::Prerequisites);

	CHECK_EQ(progression.TryUpgrade("SkillMining").result, Manifest::Core::UpgradeResult::Success);
	CHECK_EQ(progression.TryUpgrade("SkillSmelting").result, Manifest::Core::UpgradeResult::Success);
	CHECK_EQ(progression.GetCurrentTier("SkillSmelting"), 1);
}


TEST_CASE("exclusive_group_locks_out_the_rivals")
{
	Manifest::Core::ProgressionManager progression;
	std::string errorMessage;

	const Manifest::Core::Skills nodes = {
	    MakeSkill("SkillAgriculture", 5, 1),
	    MakeSkill("SkillAnimalHusbandry", 4, 1, "FoodSourcePath", {Needs("SkillAgriculture")}),
	    MakeSkill("SkillFoodProcessing", 4, 1, "FoodSourcePath", {Needs("SkillAgriculture")}),
	};

	CHECK(progression.Build(nodes, errorMessage));
	progression.SetResources(100);

	CHECK_EQ(progression.TryUpgrade("SkillAgriculture").result, Manifest::Core::UpgradeResult::Success);
	CHECK_EQ(
	    progression.TryUpgrade("SkillAnimalHusbandry").result, Manifest::Core::UpgradeResult::Success);

	CHECK(progression.IsGroupLocked("FoodSourcePath"));
	CHECK(progression.IsNodeLockedOut("SkillFoodProcessing"));
	CHECK_EQ(
	    progression.TryUpgrade("SkillFoodProcessing").result,
	    Manifest::Core::UpgradeResult::ExclusiveLock);
	MANIFEST_CHECK_CONTAINS(progression.TryUpgrade("SkillFoodProcessing").reason, "locked out");

	// A node already unlocked keeps upgrading: only the first tier of a rival is blocked.
	CHECK_EQ(
	    progression.TryUpgrade("SkillAnimalHusbandry").result, Manifest::Core::UpgradeResult::Success);
	CHECK_EQ(progression.GetCurrentTier("SkillAnimalHusbandry"), 2);
	CHECK_EQ(progression.GetCurrentTier("SkillFoodProcessing"), 0);
}


TEST_CASE("resources_are_spent_and_needed")
{
	Manifest::Core::ProgressionManager progression;
	std::string errorMessage;

	CHECK(progression.Build({MakeSkill("SkillMining", 5, 3)}, errorMessage));

	progression.SetResources(2);
	CHECK_EQ(
	    progression.TryUpgrade("SkillMining").result,
	    Manifest::Core::UpgradeResult::InsufficientResources);
	CHECK_EQ(progression.GetResources(), 2);
	MANIFEST_CHECK_CONTAINS(progression.TryUpgrade("SkillMining").reason, "costs 3 resources");

	progression.SetResources(7);
	CHECK_EQ(progression.TryUpgrade("SkillMining").result, Manifest::Core::UpgradeResult::Success);
	CHECK_EQ(progression.GetResources(), 4);

	progression.SetResources(-5);
	CHECK_EQ(progression.GetResources(), 0);
}


TEST_CASE("a_failed_upgrade_leaves_the_state_alone")
{
	Manifest::Core::ProgressionManager progression;
	std::string errorMessage;

	const Manifest::Core::Skills nodes = {
	    MakeSkill("SkillMining", 5, 2),
	    MakeSkill("SkillSmelting", 4, 2, {}, {Needs("SkillMining", 3)}),
	};

	CHECK(progression.Build(nodes, errorMessage));
	progression.SetResources(10);

	CHECK_EQ(
	    progression.TryUpgrade("SkillSmelting").result, Manifest::Core::UpgradeResult::Prerequisites);
	CHECK_EQ(progression.GetCurrentTier("SkillSmelting"), 0);
	CHECK_EQ(progression.GetResources(), 10);

	MANIFEST_CHECK_CONTAINS(progression.TryUpgrade("Nope").reason, "no skill 'Nope'");
	CHECK_EQ(progression.GetResources(), 10);
}


TEST_CASE("build_replaces_the_previous_tree")
{
	Manifest::Core::ProgressionManager progression;
	std::string errorMessage;

	CHECK(progression.Build({MakeSkill("SkillMining", 5, 1)}, errorMessage));
	progression.SetResources(10);
	CHECK_EQ(progression.TryUpgrade("SkillMining").result, Manifest::Core::UpgradeResult::Success);

	CHECK(progression.Build({MakeSkill("SkillLumber", 5, 1)}, errorMessage));
	CHECK_EQ(progression.GetCurrentTier("SkillMining"), 0);
	CHECK(!progression.GetRegistry().contains("SkillMining"));
	CHECK(progression.GetRegistry().contains("SkillLumber"));
	CHECK_EQ(progression.GetResources(), 0);
	CHECK_EQ(progression.GetRegistry().size(), std::size_t(1));
}


TEST_CASE("iteration_order_is_sorted")
{
	Manifest::Core::ProgressionManager progression;
	std::string errorMessage;

	const Manifest::Core::Skills nodes = {
	    MakeSkill("SkillResearch", 5, 1),
	    MakeSkill("SkillAgriculture", 5, 1),
	    MakeSkill("SkillMining", 5, 1),
	};

	CHECK(progression.Build(nodes, errorMessage));

	std::vector<std::string> ids;
	for (const auto &[id, node] : progression.GetRegistry())
		ids.push_back(id);
	CHECK_EQ(ids.size(), std::size_t(3));
	CHECK_EQ(ids[0], std::string("SkillAgriculture"));
	CHECK_EQ(ids[1], std::string("SkillMining"));
	CHECK_EQ(ids[2], std::string("SkillResearch"));
}


TEST_CASE("text_for_the_user_interface")
{
	Manifest::Core::ProgressionManager progression;
	std::string errorMessage;

	const Manifest::Core::Skills nodes = {
	    MakeSkill("SkillMining", 5, 1),
	    MakeSkill("SkillSmelting", 4, 2, "CraftsPath", {Needs("SkillMining", 2)}),
	};

	CHECK(progression.Build(nodes, errorMessage));
	progression.SetResources(9);
	CHECK_EQ(progression.TryUpgrade("SkillMining").result, Manifest::Core::UpgradeResult::Success);

	MANIFEST_CHECK_CONTAINS(progression.Describe("SkillSmelting"), "SkillSmelting tier 0/4");
	MANIFEST_CHECK_CONTAINS(progression.Describe("SkillSmelting"), "requires SkillMining 2");
	MANIFEST_CHECK_CONTAINS(progression.Describe("SkillSmelting"), "rival group CraftsPath");
	MANIFEST_CHECK_CONTAINS(progression.Describe("Nope"), "no skill 'Nope'");

	MANIFEST_CHECK_CONTAINS(progression.Summary(), "2 nodes");
	MANIFEST_CHECK_CONTAINS(progression.Summary(), "1 unlocked");
	MANIFEST_CHECK_CONTAINS(progression.Summary(), "resources 8");
}
