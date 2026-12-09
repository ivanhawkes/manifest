#include "TestHelpers.h"

#include <algorithm>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

#include <jettison/vfs/Mount.h>

#include <manifest/content/Content.h>
#include <manifest/effects/EffectCatalogue.h>
#include <manifest/effects/ShipStats.h>
#include <manifest/types/EffectTypes.h>

namespace
{
using namespace Manifest::Core;


// The long-haul trader of data/ships/hulls.yaml, read from the staged package.
const ShipClassSpec &LongHaulTrader()
{
	static const ShipClassSpec trader = []
	{
		const Jettison::Vfs::Mount source{"manifest", MANIFEST_MOD_DIRECTORY};
		const Manifest::Content::ContentSet content =
		    Manifest::Content::LoadContent({&source, 1}, "manifest");
		const auto found =
		    std::ranges::find(content.hulls, std::string{"HullTraderLongHaul"}, &ShipClassSpec::hullId);
		if (found == content.hulls.end())
			throw std::runtime_error{"the staged content has no HullTraderLongHaul"};
		return *found;
	}();
	return trader;
}


// The 54 effects the shipped tree asks for: every non-null targetEffectID in
// data/skill-tree, in the order the files list them. The tree names the effects, the
// catalogue says what a tier of each is worth, and this is the list the two are
// checked against.
const std::vector<std::string> &ShippedEffectIds()
{
	static const std::vector<std::string> ids = {
	    "AdmiraltyWarrant",
	    "AttitudeControl",
	    "BoardingParties",
	    "CargoHolds",
	    "CargoInsurance",
	    "ClaimRefinery",
	    "ClosedLoop",
	    "ComputerNavigation",
	    "ComputerTrader",
	    "Convoy",
	    "Countermeasures",
	    "CrewTraining",
	    "DamageControl",
	    "DeepSurvey",
	    "DockingLicence",
	    "Drydock",
	    "Education",
	    "EmissionsControl",
	    "EngineThrust",
	    "EscortWing",
	    "ExclusiveClaim",
	    "FencingNetwork",
	    "FuelBunkers",
	    "GunFront",
	    "GunRear",
	    "HabitatDomes",
	    "LaserFront",
	    "LaserRear",
	    "LifeSupport",
	    "ManoeuvringJets",
	    "MiningClaim",
	    "ModularHulls",
	    "PiratePardon",
	    "PirateStanding",
	    "PublicMedicine",
	    "RaiderHulls",
	    "RansomExchange",
	    "RefitDocks",
	    "RouteWard",
	    "SafeHarbours",
	    "SalvageRig",
	    "SensorCommercial",
	    "SensorFireControl",
	    "SensorLongRange",
	    "ShieldFront",
	    "ShieldRear",
	    "ShieldSide",
	    "SparesLockers",
	    "StealthCoating",
	    "TerraformAtmosphere",
	    "TerraformBiosphere",
	    "TradeTribunal",
	    "WardenPatrol",
	    "YardOutfitting",
	};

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
	EffectDefinition definition;

	definition.effectId = effectId;
	definition.domain = domain;
	definition.displayName = effectId;
	definition.description = effectId;
	definition.modifiers = {{stat, op, perTier}};

	return definition;
}
} // namespace


TEST_CASE("the_shipped_tree_and_the_shipped_catalogue_agree")
{
	const EffectCatalogue catalogue = EffectCatalogue::Default();
	std::string errorMessage;

	// The join: the tree names the effects by id and says nothing about what a tier is
	// worth, the catalogue says the numbers and nothing about the tree. Every effect the
	// tree names is defined, in the six stores, and lands on the store its own domain names.
	for (const std::string &effectId : ShippedEffectIds())
	{
		const EffectDefinition *definition = catalogue.Find(effectId);

		REQUIRE(definition != nullptr);
		CHECK(catalogue.Has(effectId));
		CHECK(definition->modifiers.size() >= 1u);

		for (const EffectModifier &modifier : definition->modifiers)
			CHECK_EQ(StatDomain(modifier.stat), definition->domain);
	}

	CHECK_EQ(ShippedEffectsIn(catalogue, EffectDomain::Ship).size(), 25u);
	CHECK_EQ(ShippedEffectsIn(catalogue, EffectDomain::Yard).size(), 4u);
	CHECK_EQ(ShippedEffectsIn(catalogue, EffectDomain::Route).size(), 4u);
	CHECK_EQ(ShippedEffectsIn(catalogue, EffectDomain::Survey).size(), 4u);
	CHECK_EQ(ShippedEffectsIn(catalogue, EffectDomain::Market).size(), 11u);
	CHECK_EQ(ShippedEffectsIn(catalogue, EffectDomain::Body).size(), 6u);
	CHECK(catalogue.Validate(errorMessage));
	CHECK(!catalogue.Has("DroneDefense"));

	// A catalogue is built and checked: an empty id, an effect with no modifier, a
	// modifier of zero, a stat of another domain and a duplicate id are all refused,
	// because the join between an effect and its store is what this layer exists to check.
	EffectCatalogue custom;

	CHECK(!custom.Register(
	    Effect("", EffectDomain::Ship, EffectOperator::Add, EffectStat::ShieldFront, 10.0),
	    errorMessage));
	CHECK(!custom.Register(
	    EffectDefinition{"NoModifier", EffectDomain::Ship, "No Modifier", "", {}}, errorMessage));
	CHECK(!custom.Register(
	    Effect("ZeroTier", EffectDomain::Ship, EffectOperator::Add, EffectStat::ShieldFront, 0.0),
	    errorMessage));
	CHECK(!custom.Register(
	    Effect("WrongDomain", EffectDomain::Market, EffectOperator::Add, EffectStat::ShieldFront, 10.0),
	    errorMessage));
	MANIFEST_CHECK_CONTAINS(errorMessage, "Shield Front");
	CHECK(custom.Register(
	    Effect("DroneDefense", EffectDomain::Ship, EffectOperator::Add, EffectStat::ShieldFront, 10.0),
	    errorMessage));
	CHECK(!custom.Register(
	    Effect("DroneDefense", EffectDomain::Ship, EffectOperator::Add, EffectStat::ShieldFront, 20.0),
	    errorMessage));
	CHECK_EQ(custom.Find("DroneDefense")->modifiers[0].perTier, 10.0);
	CHECK(custom.Validate(errorMessage));
	CHECK(!custom.Find("Nope"));
	CHECK(!custom.Has("Nope"));

	// A build replaces what the catalogue held, and a build that fails leaves it empty.
	CHECK(custom.Build(
	    {Effect("DroneDefense", EffectDomain::Ship, EffectOperator::Add, EffectStat::ShieldFront, 10.0),
	     Effect(
	         "WardenDrones", EffectDomain::Route, EffectOperator::Add, EffectStat::RouteRiskPremium,
	         -4.0)},
	    errorMessage));
	CHECK(custom.Has("DroneDefense"));
	CHECK_EQ(custom.Find("WardenDrones")->domain, EffectDomain::Route);
	CHECK(!custom.Build(
	    {Effect("Broken", EffectDomain::Route, EffectOperator::Add, EffectStat::ShieldFront, 10.0)},
	    errorMessage));
	CHECK(!custom.Has("DroneDefense"));
}


TEST_CASE("an_effect_reads_the_domain_of_the_store_it_lands_on")
{
	const EffectCatalogue catalogue = EffectCatalogue::Default();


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
	CHECK_EQ(StatDomain(AllEffectStats()[0]), EffectDomain::Ship);

	for (EffectStat stat : AllEffectStats())
		CHECK(
		    (StatDomain(stat) == EffectDomain::Ship || StatDomain(stat) == EffectDomain::Yard ||
		     StatDomain(stat) == EffectDomain::Route || StatDomain(stat) == EffectDomain::Survey ||
		     StatDomain(stat) == EffectDomain::Market || StatDomain(stat) == EffectDomain::Body));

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
	for (EffectStat stat : AllEffectStats())
	{
		const std::string name = StatName(stat);

		CHECK(name.find("EffectStat") == std::string::npos);
		CHECK(name != "Unknown Stat");
		CHECK(!name.empty());
	}

	CHECK_EQ(std::string(StatName(EffectStat::ShieldFront)), std::string("Shield Front"));
	CHECK_EQ(std::string(StatUnit(EffectStat::ShieldFront)), std::string("MW"));
	CHECK_EQ(std::string(StatUnit(EffectStat::MarketRiskPremium)), std::string("bps"));
	CHECK_EQ(std::string(StatUnit(EffectStat::RouteRiskPremium)), std::string("bps"));
	CHECK_EQ(std::string(StatUnit(EffectStat::SensorLongRange)), std::string("km"));
	CHECK_EQ(std::string(StatUnit(EffectStat::CargoVolume)), std::string("totes"));
	CHECK_EQ(std::string(StatUnit(EffectStat::SurveyRange)), std::string("AU"));
	CHECK_EQ(std::string(StatUnit(EffectStat::BodyHabitatCapacity)), std::string("world units"));
	CHECK_EQ(std::string(DescribeEffectDomain(EffectDomain::Market)), std::string("Market"));
	CHECK_EQ(std::string(DescribeEffectOperator(EffectOperator::Add)), std::string("add"));
	MANIFEST_CHECK_CONTAINS(
	    DescribeEffectModifier({EffectStat::MarketRiskPremium, EffectOperator::Add, -12.0}),
	    "Market Risk");
	CHECK_EQ(AllEffectStats().size(), 46u);
}


TEST_CASE("an_effect_applies_the_way_its_operator_says")
{
	// What a tier buys, and how a stat starts when nothing has written it: the three
	// operators, the tier count, and the empty table.
	std::map<EffectStat, double> stats;

	MANIFEST_CHECK_NEAR(ReadEffectStat(stats, EffectStat::CargoVolume), 0.0, 1e-9);
	CHECK(stats.find(EffectStat::CargoVolume) == stats.end());

	ApplyEffectModifiers(stats, {EffectStat::CargoVolume, EffectOperator::Add, 300.0}, 3);
	MANIFEST_CHECK_NEAR(ReadEffectStat(stats, EffectStat::CargoVolume), 900.0, 1e-9);
	ApplyEffectModifiers(stats, {EffectStat::CargoVolume, EffectOperator::Add, 300.0}, 1);
	MANIFEST_CHECK_NEAR(ReadEffectStat(stats, EffectStat::CargoVolume), 1200.0, 1e-9);

	// A multiplier is a share of what the stat already is: a bay of 1,200 that grows by
	// half the bay twice more is 2,400, and a stat the table has never seen starts at
	// 0.0, so a share of nothing is nothing, which is what a habitat dome built on a
	// world with no capacity is worth.
	ApplyEffectModifiers(stats, {EffectStat::CargoVolume, EffectOperator::Multiply, 0.5}, 2);
	MANIFEST_CHECK_NEAR(ReadEffectStat(stats, EffectStat::CargoVolume), 2400.0, 1e-9);
	ApplyEffectModifiers(stats, {EffectStat::CrewTraining, EffectOperator::Multiply, 0.25}, 2);
	MANIFEST_CHECK_NEAR(ReadEffectStat(stats, EffectStat::CrewTraining), 0.0, 1e-9);

	// A set caps: whatever the tier count, the stat is the number, which is what a stat
	// that caps means, and the set leaves the stat for an Add after it to move.
	ApplyEffectModifiers(stats, {EffectStat::CargoVolume, EffectOperator::Set, 100.0}, 4);
	MANIFEST_CHECK_NEAR(ReadEffectStat(stats, EffectStat::CargoVolume), 100.0, 1e-9);
	ApplyEffectModifiers(stats, {EffectStat::CargoVolume, EffectOperator::Set, 55.0}, 1);
	MANIFEST_CHECK_NEAR(ReadEffectStat(stats, EffectStat::CargoVolume), 55.0, 1e-9);
	ApplyEffectModifiers(stats, {EffectStat::CargoVolume, EffectOperator::Add, -5.0}, 1);
	MANIFEST_CHECK_NEAR(ReadEffectStat(stats, EffectStat::CargoVolume), 50.0, 1e-9);
	CHECK_EQ(stats.size(), 2u);

	// The same modifiers on the same table reach the same numbers in the same order:
	// the determinism the whole layer is built on, and the read-out of the two tables
	// says the same words.
	std::map<EffectStat, double> mirror;

	ApplyEffectModifiers(mirror, {EffectStat::CargoVolume, EffectOperator::Add, 300.0}, 3);
	ApplyEffectModifiers(mirror, {EffectStat::CargoVolume, EffectOperator::Add, 300.0}, 1);
	ApplyEffectModifiers(mirror, {EffectStat::CargoVolume, EffectOperator::Multiply, 0.5}, 2);
	ApplyEffectModifiers(mirror, {EffectStat::CargoVolume, EffectOperator::Set, 100.0}, 4);
	ApplyEffectModifiers(mirror, {EffectStat::CargoVolume, EffectOperator::Set, 55.0}, 1);
	ApplyEffectModifiers(mirror, {EffectStat::CargoVolume, EffectOperator::Add, -5.0}, 1);
	ApplyEffectModifiers(mirror, {EffectStat::CrewTraining, EffectOperator::Multiply, 0.25}, 2);
	CHECK(stats == mirror);
	CHECK(DescribeEffectStats(stats) == DescribeEffectStats(mirror));

	// The read-out: the stats the table carries, in the order of the enum, with the
	// name, the value and the unit of each, and the stats it does not carry left out.
	const std::string described = DescribeEffectStats(stats);

	MANIFEST_CHECK_CONTAINS(described, "Cargo Volume");
	MANIFEST_CHECK_CONTAINS(described, "totes");
	MANIFEST_CHECK_CONTAINS(described, "Crew Training");
	CHECK(described.find("Shield Front") == std::string::npos);
	CHECK(DescribeEffectStats(std::map<EffectStat, double>{}).empty());

	// A hull's stats apply the operators the catalogue gives: an Add is a step a tier at a
	// time, a Multiply is a share of the hull's own base, and a Set is the number whatever
	// the tiers. The stats it does not move are its base.
	EffectCatalogue catalogue;
	std::string errorMessage;

	CHECK(catalogue.Build(
	    {Effect("ShieldFront", EffectDomain::Ship, EffectOperator::Add, EffectStat::ShieldFront, 60.0),
	     Effect(
	         "ShieldSide", EffectDomain::Ship, EffectOperator::Multiply, EffectStat::ShieldSide, 0.5),
	     Effect("ShieldRear", EffectDomain::Ship, EffectOperator::Set, EffectStat::ShieldRear, 1200.0)},
	    errorMessage));

	const ShipClassSpec &trader = LongHaulTrader();
	const std::map<EffectStat, double> hull = ShipStats(
	    catalogue, trader.baseStats, {{"ShieldFront", 2}, {"ShieldSide", 2}, {"ShieldRear", 3}});

	MANIFEST_CHECK_NEAR(hull.at(EffectStat::ShieldFront), 120.0 + 2 * 60.0, 1e-9);
	MANIFEST_CHECK_NEAR(hull.at(EffectStat::ShieldSide), 80.0 * 2.0, 1e-9);
	MANIFEST_CHECK_NEAR(hull.at(EffectStat::ShieldRear), 1200.0, 1e-9);
	MANIFEST_CHECK_NEAR(hull.at(EffectStat::CargoVolume), 7200.0, 1e-9);

	// No system is the base, and an effect the catalogue does not define buys nothing.
	CHECK(ShipStats(catalogue, trader.baseStats, {}) == trader.baseStats);
	CHECK(ShipStats(catalogue, trader.baseStats, {{"DroneDefense", 3}}) == trader.baseStats);

	// The effects apply in sorted effect id order, so a share is of what the effects before
	// it left: ScreenShare doubles the 120 MW base, then ScreenStep adds its 60.
	EffectCatalogue ordered;

	CHECK(ordered.Build(
	    {Effect("ScreenStep", EffectDomain::Ship, EffectOperator::Add, EffectStat::ShieldFront, 60.0),
	     Effect(
	         "ScreenShare", EffectDomain::Ship, EffectOperator::Multiply, EffectStat::ShieldFront,
	         0.5)},
	    errorMessage));
	MANIFEST_CHECK_NEAR(
	    ShipStats(ordered, trader.baseStats, {{"ScreenStep", 1}, {"ScreenShare", 2}})
	        .at(EffectStat::ShieldFront),
	    120.0 * 2.0 + 60.0, 1e-9);

	// The shipped catalogue: a tier of a shield bank is 60 MW of forward screen.
	MANIFEST_CHECK_NEAR(
	    ShipStats(EffectCatalogue::Default(), trader.baseStats, {{"ShieldFront", 2}})
	        .at(EffectStat::ShieldFront),
	    240.0, 1e-9);
}
