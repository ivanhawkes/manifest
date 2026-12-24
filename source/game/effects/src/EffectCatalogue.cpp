#include <manifest/effects/EffectCatalogue.h>

#include <algorithm>
#include <cstddef>
#include <format>
#include <stdexcept>
#include <string>
#include <utility>


namespace Manifest::Core
{
namespace
{
EffectDefinition MakeEffect(
    std::string effectId, EffectDomain domain, std::vector<EffectModifier> modifiers)
{
	EffectDefinition definition;
	definition.effectId = std::move(effectId);
	definition.domain = domain;
	definition.modifiers = std::move(modifiers);

	return definition;
}


// A modifier that adds perTier of the stat for every tier bought. The numbers below
// are the scaffold's working figures, chosen so that three tiers of a system move the
// stat by a half to a third of its base value: a shield bank at tier 3 is a screen
// worth half again, not a new ship.
EffectModifier Add(EffectStat stat, double perTier)
{
	EffectModifier modifier;
	modifier.stat = stat;
	modifier.op = EffectOperator::Add;
	modifier.perTier = perTier;

	return modifier;
}


EffectModifier Multiply(EffectStat stat, double perTier)
{
	EffectModifier modifier;
	modifier.stat = stat;
	modifier.op = EffectOperator::Multiply;
	modifier.perTier = perTier;

	return modifier;
}


// The effects every node in the shipped tree asks for, by domain. The ids are the
// `targetEffectID` strings of data/skill-tree, spelled there and here, and content's check of
// every targetEffectID is the check that the two spellings agree.
std::vector<EffectDefinition> ShipEffectDefinitions()
{
	const EffectDomain ship = EffectDomain::Ship;

	return {
	    MakeEffect("ShieldFront", ship, {Add(EffectStat::ShieldFront, 60.0)}),
	    MakeEffect("ShieldSide", ship, {Add(EffectStat::ShieldSide, 45.0)}),
	    MakeEffect("ShieldRear", ship, {Add(EffectStat::ShieldRear, 35.0)}),
	    MakeEffect("GunFront", ship, {Add(EffectStat::GunFront, 12.0)}),
	    MakeEffect("GunRear", ship, {Add(EffectStat::GunRear, 8.0)}),
	    MakeEffect("LaserFront", ship, {Add(EffectStat::LaserFront, 6.0)}),
	    MakeEffect("LaserRear", ship, {Add(EffectStat::LaserRear, 4.0)}),
	    MakeEffect("EngineThrust", ship, {Add(EffectStat::DriveThrust, 140.0)}),
	    MakeEffect("ManoeuvringJets", ship, {Add(EffectStat::ManoeuvreJets, 24.0)}),
	    MakeEffect("AttitudeControl", ship, {Add(EffectStat::AttitudeControl, 7.0)}),
	    MakeEffect("SensorLongRange", ship, {Add(EffectStat::SensorLongRange, 1500.0)}),
	    MakeEffect("SensorFireControl", ship, {Add(EffectStat::SensorFireControl, 300.0)}),
	    MakeEffect("SensorCommercial", ship, {Add(EffectStat::SensorCommercial, 600.0)}),
	    MakeEffect("ComputerNavigation", ship, {Add(EffectStat::NavigationComputer, 1.5)}),
	    MakeEffect("ComputerTrader", ship, {Add(EffectStat::TraderComputer, 1.2)}),
	    MakeEffect("CargoHolds", ship, {Add(EffectStat::CargoVolume, 2400.0)}),
	    MakeEffect("FuelBunkers", ship, {Add(EffectStat::FuelCapacity, 18.0)}),
	    MakeEffect("SalvageRig", ship, {Add(EffectStat::SalvageCapacity, 10.0)}),
	    MakeEffect("LifeSupport", ship, {Add(EffectStat::LifeSupportDays, 15.0)}),
	    MakeEffect("AlgaeRecycler", ship, {Add(EffectStat::AlgaeRecycler, 1.0)}),
	    MakeEffect("StealthCoating", ship, {Add(EffectStat::StealthRating, 0.15)}),
	    MakeEffect("EmissionsControl", ship, {Add(EffectStat::EmissionsControl, 0.12)}),
	    MakeEffect("Countermeasures", ship, {Add(EffectStat::Countermeasures, 0.12)}),
	    MakeEffect("CrewTraining", ship, {Multiply(EffectStat::CrewTraining, 0.15)}),
	    MakeEffect("DamageControl", ship, {Multiply(EffectStat::DamageControl, 0.15)}),
	    MakeEffect("SparesLockers", ship, {Multiply(EffectStat::SparesCapacity, 0.12)}),
	};
}


std::vector<EffectDefinition> YardEffectDefinitions()
{
	const EffectDomain yard = EffectDomain::Yard;

	return {
	    MakeEffect("Drydock", yard, {Add(EffectStat::YardDockThroughput, 1.0)}),
	    MakeEffect("YardOutfitting", yard, {Add(EffectStat::YardFitSlots, 1.0)}),
	    MakeEffect("ModularHulls", yard, {Add(EffectStat::YardModularHullSlots, 1.0)}),
	    MakeEffect("RefitDocks", yard, {Add(EffectStat::YardRefitSlots, 1.0)}),
	    MakeEffect("YardWarehousing", yard, {Add(EffectStat::YardWarehouses, 1.0)}),
	};
}


std::vector<EffectDefinition> RouteEffectDefinitions()
{
	const EffectDomain route = EffectDomain::Route;

	// The four lane effects move one stat: the risk of sailing a lane. A convoy is
	// the cheapest way to buy it and buys the most, a warden patrol is the dearest
	// way and buys the least, and the numbers say so.
	return {
	    MakeEffect("Convoy", route, {Add(EffectStat::RouteRiskPremium, -12.0)}),
	    MakeEffect("EscortWing", route, {Add(EffectStat::RouteRiskPremium, -9.0)}),
	    MakeEffect("RouteWard", route, {Add(EffectStat::RouteRiskPremium, -7.0)}),
	    MakeEffect("WardenPatrol", route, {Add(EffectStat::RouteRiskPremium, -5.0)}),
	};
}


std::vector<EffectDefinition> SurveyEffectDefinitions()
{
	const EffectDomain survey = EffectDomain::Survey;

	return {
	    MakeEffect("DeepSurvey", survey, {Add(EffectStat::SurveyRange, 12.0)}),
	    MakeEffect("MiningClaim", survey, {Add(EffectStat::ClaimCount, 2.0)}),
	    MakeEffect("ClaimRefinery", survey, {Add(EffectStat::RefineryThroughput, 150.0)}),
	    MakeEffect("ExclusiveClaim", survey, {Add(EffectStat::ClaimExclusivity, 1.0)}),
	};
}


std::vector<EffectDefinition> MarketEffectDefinitions()
{
	const EffectDomain market = EffectDomain::Market;

	// Market effects move the numbers a marketplace prices by. Signed: the law, the
	// trade offices and the wardens lower the risk of trading at a venue, the pirates
	// raise it, and both land on MarketRiskPremium, so the venue's fee is the sum of
	// what a civilisation has bought on both sides of it.
	return {
	    MakeEffect(
	        "DockingLicence", market,
	        {Add(EffectStat::MarketClearance, 20.0), Add(EffectStat::MarketRiskPremium, -5.0)}),
	    MakeEffect(
	        "CargoInsurance", market,
	        {Add(EffectStat::MarketInsurance, -40.0), Add(EffectStat::MarketRiskPremium, -10.0)}),
	    MakeEffect(
	        "FencingNetwork", market,
	        {Add(EffectStat::MarketFenceShare, 0.15), Add(EffectStat::MarketRiskPremium, 8.0)}),
	    MakeEffect(
	        "AdmiraltyWarrant", market,
	        {Add(EffectStat::MarketClearance, 5.0), Add(EffectStat::MarketRiskPremium, -15.0)}),
	    MakeEffect("PiratePardon", market, {Add(EffectStat::MarketRiskPremium, -12.0)}),
	    MakeEffect(
	        "PirateStanding", market,
	        {Add(EffectStat::MarketRiskPremium, -6.0), Add(EffectStat::MarketFenceShare, 0.05)}),
	    MakeEffect(
	        "TradeTribunal", market,
	        {Add(EffectStat::MarketRiskPremium, -9.0), Add(EffectStat::MarketDepth, 40.0)}),
	    MakeEffect(
	        "SafeHarbours", market,
	        {Add(EffectStat::MarketRiskPremium, -14.0), Add(EffectStat::MarketDepth, 25.0)}),
	    MakeEffect("RaiderHulls", market, {Add(EffectStat::MarketRiskPremium, 22.0)}),
	    MakeEffect(
	        "BoardingParties", market,
	        {Add(EffectStat::MarketRiskPremium, 18.0), Add(EffectStat::MarketFenceShare, 0.1)}),
	    MakeEffect(
	        "RansomExchange", market,
	        {Add(EffectStat::MarketInsurance, 25.0), Add(EffectStat::MarketRiskPremium, 6.0)}),
	};
}


std::vector<EffectDefinition> BodyEffectDefinitions()
{
	const EffectDomain body = EffectDomain::Body;

	return {
	    MakeEffect("HabitatDomes", body, {Multiply(EffectStat::BodyHabitatCapacity, 0.25)}),
	    MakeEffect("ClosedLoop", body, {Add(EffectStat::BodyRecyclingLoop, 0.15)}),
	    MakeEffect("TerraformAtmosphere", body, {Add(EffectStat::TerraformAtmosphere, 0.1)}),
	    MakeEffect("TerraformBiosphere", body, {Add(EffectStat::TerraformBiosphere, 0.08)}),
	    MakeEffect("PublicMedicine", body, {Add(EffectStat::MedicineCoverage, 0.25)}),
	    MakeEffect("Education", body, {Add(EffectStat::EducationCoverage, 0.25)}),
	};
}
} // namespace


EffectCatalogue::EffectCatalogue(const std::vector<EffectDefinition> &definitions)
{
	for (const auto &definition : definitions)
		Register(definition);
}


void EffectCatalogue::Register(const EffectDefinition &definition)
{
	if (definition.effectId.empty())
		throw std::invalid_argument{
		    "Effect: the effectId is empty; a targetEffectID never names an empty id"};

	if (definition.modifiers.empty())
		throw std::invalid_argument{std::format(
		    "Effect '{}': no modifiers; an effect that moves no stat does nothing",
		    definition.effectId)};

	for (const auto &modifier : definition.modifiers)
	{
		if (static_cast<std::size_t>(modifier.stat) >= kStatTable.size())
			throw std::invalid_argument{std::format(
			    "Effect '{}': stat {} has no row in kStatTable", definition.effectId,
			    static_cast<std::size_t>(modifier.stat))};

		if (modifier.perTier == 0.0)
			throw std::invalid_argument{std::format(
			    "Effect '{}': a modifier of {} is zero per tier; a tier of an effect has to be worth "
			    "something",
			    definition.effectId, StatName(modifier.stat))};

		// The mix that says the effect and the stat were written by two people who
		// never spoke: a Market effect moving a shield stat is a typo, not a design.
		if (StatDomain(modifier.stat) != definition.domain)
			throw std::invalid_argument{std::format(
			    "Effect '{}' is a {} effect and moves {}, a {} stat", definition.effectId,
			    DescribeEffectDomain(definition.domain), StatName(modifier.stat),
			    DescribeEffectDomain(StatDomain(modifier.stat)))};
	}

	if (!m_registry.emplace(definition.effectId, definition).second)
		throw std::invalid_argument{
		    std::format("Effect '{}': the catalogue already defines it", definition.effectId)};
}


bool EffectCatalogue::Has(const std::string &effectId) const
{
	return m_registry.find(effectId) != m_registry.end();
}


const EffectDefinition *EffectCatalogue::Find(const std::string &effectId) const
{
	const auto entry = m_registry.find(effectId);

	return entry != m_registry.end() ? &entry->second : nullptr;
}


const EffectCatalogue &EffectCatalogue::Default()
{
	static const EffectCatalogue catalogue = []
	{
		std::vector<EffectDefinition> definitions;
		for (const auto &group :
		     {ShipEffectDefinitions(), YardEffectDefinitions(), RouteEffectDefinitions(),
		      SurveyEffectDefinitions(), MarketEffectDefinitions(), BodyEffectDefinitions()})
			definitions.insert(definitions.end(), group.begin(), group.end());
		return EffectCatalogue{definitions};
	}();

	return catalogue;
}
} // namespace Manifest::Core
