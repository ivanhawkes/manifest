#include "TestHelpers.h"

#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include <jettison/vfs/Mount.h>

#include <manifest/content/Content.h>
#include <manifest/effects/EffectCatalogue.h>
#include <manifest/effects/EffectTypes.h>
#include <manifest/effects/ShipStats.h>

namespace
{
using namespace Manifest::Core;
using Manifest::Content::ShipClassSpec;


// The staged package's manifest mode, loaded once.
const Manifest::Content::ContentSet &Staged()
{
	static const Manifest::Content::ContentSet content = []
	{
		const Jettison::Vfs::Mount source{"manifest", MANIFEST_MOD_DIRECTORY};
		return Manifest::Content::LoadContent({&source, 1}, "manifest");
	}();
	return content;
}


// The long-haul trader of data/ships/hulls.yaml, read from the staged package.
const ShipClassSpec &LongHaulTrader()
{
	const auto &hulls = Staged().hulls;
	const auto found =
	    std::ranges::find(hulls, std::string{"HullTraderLongHaul"}, &ShipClassSpec::hullId);
	if (found == hulls.end())
		throw std::runtime_error{"the staged content has no HullTraderLongHaul"};
	return *found;
}


// The effects the shipped tree asks for: every non-null targetEffectID of the staged mode's skills,
// once each, in id order.
const std::set<std::string> &ShippedEffectIds()
{
	static const std::set<std::string> ids = []
	{
		std::set<std::string> targets;
		for (const SkillNode &skill : Staged().gameMode.skills)
			if (!skill.targetEffectID.empty())
				targets.insert(skill.targetEffectID);
		return targets;
	}();
	return ids;
}


// The shipped effects of one domain, in the order ShippedEffectIds lists them.
std::vector<const EffectDefinition *> ShippedEffectsIn(
    const EffectCatalogue &catalogue, EffectDomain domain)
{
	std::vector<const EffectDefinition *> effects;

	for (const std::string &effectId : ShippedEffectIds())
	{
		const EffectDefinition *definition = catalogue.Find(effectId);

		if (definition != nullptr && definition->domain == domain)
			effects.push_back(definition);
	}

	return effects;
}


// One effect of one domain, for a catalogue of its own.
EffectDefinition Effect(
    const std::string &effectId, EffectDomain domain, EffectOperator op, EffectStat stat,
    double perTier)
{
	return EffectDefinition{effectId, domain, {{stat, op, perTier}}};
}


// Why a catalogue of the definitions is refused, empty when it is built.
std::string Refusal(const std::vector<EffectDefinition> &definitions)
{
	try
	{
		(void)EffectCatalogue{definitions};
		return {};
	}
	catch (const std::invalid_argument &error)
	{
		return error.what();
	}
}
} // namespace


TEST_CASE("the_shipped_tree_and_the_shipped_catalogue_agree")
{
	const EffectCatalogue &catalogue = EffectCatalogue::Default();

	// The join: the tree names the effects by id and says nothing about what a tier is
	// worth, the catalogue says the numbers and nothing about the tree. Every effect the
	// tree names is defined, in the six stores, and lands on the store its own domain names.
	CHECK_EQ(ShippedEffectIds().size(), 56u);
	for (const std::string &effectId : ShippedEffectIds())
	{
		const EffectDefinition *definition = catalogue.Find(effectId);

		REQUIRE_MESSAGE(definition != nullptr, effectId);
		CHECK(catalogue.Has(effectId));
		CHECK(definition->modifiers.size() >= 1u);

		for (const EffectModifier &modifier : definition->modifiers)
			CHECK_EQ(StatDomain(modifier.stat), definition->domain);
	}

	CHECK_EQ(ShippedEffectsIn(catalogue, EffectDomain::Ship).size(), 26u);
	CHECK_EQ(ShippedEffectsIn(catalogue, EffectDomain::Yard).size(), 5u);
	CHECK_EQ(ShippedEffectsIn(catalogue, EffectDomain::Route).size(), 4u);
	CHECK_EQ(ShippedEffectsIn(catalogue, EffectDomain::Survey).size(), 4u);
	CHECK_EQ(ShippedEffectsIn(catalogue, EffectDomain::Market).size(), 11u);
	CHECK_EQ(ShippedEffectsIn(catalogue, EffectDomain::Body).size(), 6u);
	CHECK(!catalogue.Has("DroneDefense"));

	// A catalogue checks each effect as it goes in: an empty id, an effect with no modifier, a
	// modifier of zero, a stat with no row, a stat of another domain and a duplicate id are all
	// refused, naming the effect, because the join between an effect and its store is what this
	// layer exists to check.
	const EffectDefinition drones =
	    Effect("DroneDefense", EffectDomain::Ship, EffectOperator::Add, EffectStat::ShieldFront, 10.0);
	MANIFEST_CHECK_CONTAINS(
	    Refusal({Effect("", EffectDomain::Ship, EffectOperator::Add, EffectStat::ShieldFront, 10.0)}),
	    "effectId is empty");
	MANIFEST_CHECK_CONTAINS(
	    Refusal({EffectDefinition{"NoModifier", EffectDomain::Ship, {}}}),
	    "'NoModifier': no modifiers");
	MANIFEST_CHECK_CONTAINS(
	    Refusal({Effect(
	        "ZeroTier", EffectDomain::Ship, EffectOperator::Add, EffectStat::ShieldFront, 0.0)}),
	    "'ZeroTier': a modifier of Shield Front is zero");
	MANIFEST_CHECK_CONTAINS(
	    Refusal({Effect("Unlisted", EffectDomain::Ship, EffectOperator::Add, EffectStat::Count, 10.0)}),
	    "'Unlisted': stat 48 has no row");
	MANIFEST_CHECK_CONTAINS(
	    Refusal({Effect(
	        "WrongDomain", EffectDomain::Market, EffectOperator::Add, EffectStat::ShieldFront, 10.0)}),
	    "'WrongDomain' is a Market effect and moves Shield Front");
	MANIFEST_CHECK_CONTAINS(
	    Refusal(
	        {drones, Effect(
	                     "DroneDefense", EffectDomain::Ship, EffectOperator::Add,
	                     EffectStat::ShieldFront, 20.0)}),
	    "'DroneDefense': the catalogue already defines it");

	const EffectCatalogue custom{
	    {drones, Effect(
	                 "WardenDrones", EffectDomain::Route, EffectOperator::Add,
	                 EffectStat::RouteRiskPremium, -4.0)}};
	CHECK_EQ(custom.Find("DroneDefense")->modifiers[0].perTier, 10.0);
	CHECK_EQ(custom.Find("WardenDrones")->domain, EffectDomain::Route);
	CHECK(!custom.Find("Nope"));
	CHECK(!custom.Has("Nope"));
}


TEST_CASE("an_effect_reads_the_domain_of_the_store_it_lands_on")
{
	const EffectCatalogue &catalogue = EffectCatalogue::Default();


	// Every stat belongs to one store, and the store is the domain of the effect that
	// moves it: the shield is the hull's, the risk of the lane is the lane's, the
	// clearance of a venue is the venue's, the throughput of a dock is the yard's, the
	// reach of a survey is the survey's, the air of a world is the world's.
	CHECK_EQ(StatDomain(EffectStat::ShieldFront), EffectDomain::Ship);
	CHECK_EQ(StatDomain(EffectStat::CargoVolume), EffectDomain::Ship);
	CHECK_EQ(StatDomain(EffectStat::MarketRiskPremium), EffectDomain::Market);
	CHECK_EQ(StatDomain(EffectStat::MarketClearance), EffectDomain::Market);
	CHECK_EQ(StatDomain(EffectStat::RouteRiskPremium), EffectDomain::Route);
	CHECK_EQ(StatDomain(EffectStat::YardDockThroughput), EffectDomain::Yard);
	CHECK_EQ(StatDomain(EffectStat::SurveyRange), EffectDomain::Survey);
	CHECK_EQ(StatDomain(EffectStat::BodyHabitatCapacity), EffectDomain::Body);
	CHECK_EQ(StatDomain(EffectStat::TerraformAtmosphere), EffectDomain::Body);
	CHECK_EQ(StatDomain(kStatTable[0].stat), EffectDomain::Ship);

	for (const StatInfo &info : kStatTable)
		CHECK(
		    (StatDomain(info.stat) == EffectDomain::Ship ||
		     StatDomain(info.stat) == EffectDomain::Yard ||
		     StatDomain(info.stat) == EffectDomain::Route ||
		     StatDomain(info.stat) == EffectDomain::Survey ||
		     StatDomain(info.stat) == EffectDomain::Market ||
		     StatDomain(info.stat) == EffectDomain::Body));

	// The catalogue names the domain of each effect the shipped tree asks for, and the
	// two spellings of the same number - the domain of the effect and the domain of its
	// stat - are the same store.
	const EffectDefinition *shield = catalogue.Find("ShieldFront");
	const EffectDefinition *licence = catalogue.Find("DockingLicence");
	const EffectDefinition *insurance = catalogue.Find("CargoInsurance");
	const EffectDefinition *safe = catalogue.Find("SafeHarbours");
	const EffectDefinition *raiders = catalogue.Find("RaiderHulls");
	const EffectDefinition *convoy = catalogue.Find("Convoy");
	const EffectDefinition *drydock = catalogue.Find("Drydock");
	const EffectDefinition *scan = catalogue.Find("DeepSurvey");
	const EffectDefinition *air = catalogue.Find("TerraformAtmosphere");

	CHECK(shield != nullptr);
	CHECK_EQ(shield->domain, EffectDomain::Ship);
	MANIFEST_CHECK_NEAR(shield->modifiers[0].perTier, 60.0, 1e-9);
	CHECK_EQ(licence->domain, EffectDomain::Market);
	CHECK_EQ(licence->modifiers.size(), 2u);
	MANIFEST_CHECK_NEAR(licence->modifiers[0].perTier, 20.0, 1e-9);
	MANIFEST_CHECK_NEAR(licence->modifiers[1].perTier, -5.0, 1e-9);
	CHECK_EQ(insurance->domain, EffectDomain::Market);
	MANIFEST_CHECK_NEAR(insurance->modifiers[0].perTier, -40.0, 1e-9);
	CHECK_EQ(safe->domain, EffectDomain::Market);
	MANIFEST_CHECK_NEAR(safe->modifiers[0].perTier, -14.0, 1e-9);
	MANIFEST_CHECK_NEAR(safe->modifiers[1].perTier, 25.0, 1e-9);
	MANIFEST_CHECK_NEAR(raiders->modifiers[0].perTier, 22.0, 1e-9);
	CHECK_EQ(convoy->domain, EffectDomain::Route);
	MANIFEST_CHECK_NEAR(convoy->modifiers[0].perTier, -12.0, 1e-9);
	CHECK_EQ(drydock->domain, EffectDomain::Yard);
	MANIFEST_CHECK_NEAR(drydock->modifiers[0].perTier, 1.0, 1e-9);
	CHECK_EQ(scan->domain, EffectDomain::Survey);
	MANIFEST_CHECK_NEAR(scan->modifiers[0].perTier, 12.0, 1e-9);
	CHECK_EQ(air->domain, EffectDomain::Body);
	MANIFEST_CHECK_NEAR(air->modifiers[0].perTier, 0.1, 1e-9);

	// The lane is one number seen four ways: the convoy, the escort, the ward and the
	// patrol all make sailing it safer, and all four land on the same stat.
	CHECK_EQ(ShippedEffectsIn(catalogue, EffectDomain::Route).size(), 4u);

	for (const EffectDefinition *definition : ShippedEffectsIn(catalogue, EffectDomain::Route))
	{
		CHECK_EQ(definition->modifiers.size(), 1u);
		CHECK_EQ(definition->modifiers[0].stat, EffectStat::RouteRiskPremium);
		CHECK(definition->modifiers[0].perTier < 0.0);
	}

	// The law, the trade offices and the wardens lower the risk of a venue, the pirates
	// raise it, and both land on the same stat: the venue's fee is the sum of what a
	// civilisation has bought on both sides of it.
	double lowered = 0.0;
	double raised = 0.0;

	for (const EffectDefinition *definition : ShippedEffectsIn(catalogue, EffectDomain::Market))
	{
		for (const EffectModifier &modifier : definition->modifiers)
		{
			if (modifier.stat != EffectStat::MarketRiskPremium)
				continue;

			if (modifier.perTier < 0.0)
				lowered += modifier.perTier;
			else
				raised += modifier.perTier;
		}
	}

	CHECK(lowered < 0.0);
	CHECK(raised > 0.0);

	// The words the UI prints: every stat has a name and the name is a phrase of words,
	// and the enum's spelling is never printed.
	for (const StatInfo &info : kStatTable)
	{
		const std::string name = StatName(info.stat);

		CHECK(name.find("EffectStat") == std::string::npos);
		CHECK(name != "Unknown Stat");
		CHECK(!name.empty());
	}

	CHECK_EQ(std::string(StatName(EffectStat::ShieldFront)), std::string("Shield Front"));
	CHECK_EQ(std::string(DescribeEffectDomain(EffectDomain::Market)), std::string("Market"));
	CHECK_EQ(kStatTable.size(), 48u);
}


TEST_CASE("an_effect_applies_the_way_its_operator_says")
{
	// A hull's stats apply the operators the catalogue gives: an Add is a step a tier at a time and a
	// Multiply a share of the hull's own base. The stats it does not move are its base.
	const EffectCatalogue catalogue{
	    {Effect("ShieldFront", EffectDomain::Ship, EffectOperator::Add, EffectStat::ShieldFront, 60.0),
	     Effect(
	         "ShieldSide", EffectDomain::Ship, EffectOperator::Multiply, EffectStat::ShieldSide, 0.5)}};

	const std::map<EffectStat, double> &base = LongHaulTrader().baseStats;
	const std::map<std::string, int> fitted{{"ShieldFront", 2}, {"ShieldSide", 2}};
	MANIFEST_CHECK_NEAR(
	    ShipStat(catalogue, base, fitted, EffectStat::ShieldFront), 120.0 + 2 * 60.0, 1e-9);
	MANIFEST_CHECK_NEAR(ShipStat(catalogue, base, fitted, EffectStat::ShieldSide), 80.0 * 2.0, 1e-9);
	MANIFEST_CHECK_NEAR(ShipStat(catalogue, base, fitted, EffectStat::CargoVolume), 7200.0, 1e-9);

	// A stat the hull does not list starts at nothing, which a step adds to and a share leaves at
	// nothing.
	CHECK(ShipStat(catalogue, {}, {{"ShieldFront", 3}}, EffectStat::ShieldFront) == 180.0);
	CHECK(ShipStat(catalogue, {}, {{"ShieldSide", 3}}, EffectStat::ShieldSide) == 0.0);

	// No system, or an effect the catalogue does not define, buys nothing.
	for (const auto &[stat, value] : base)
	{
		CHECK(ShipStat(catalogue, base, {}, stat) == value);
		CHECK(ShipStat(catalogue, base, {{"DroneDefense", 3}}, stat) == value);
	}

	// The effects apply in sorted effect id order, so a share is of what the effects before
	// it left: ScreenShare doubles the 120 MW base, then ScreenStep adds its 60.
	const EffectCatalogue ordered{
	    {Effect("ScreenStep", EffectDomain::Ship, EffectOperator::Add, EffectStat::ShieldFront, 60.0),
	     Effect(
	         "ScreenShare", EffectDomain::Ship, EffectOperator::Multiply, EffectStat::ShieldFront,
	         0.5)}};
	MANIFEST_CHECK_NEAR(
	    ShipStat(ordered, base, {{"ScreenStep", 1}, {"ScreenShare", 2}}, EffectStat::ShieldFront),
	    120.0 * 2.0 + 60.0, 1e-9);

	// The shipped catalogue: a tier of a shield bank is 60 MW of forward screen.
	MANIFEST_CHECK_NEAR(
	    ShipStat(EffectCatalogue::Default(), base, {{"ShieldFront", 2}}, EffectStat::ShieldFront),
	    240.0, 1e-9);
}
