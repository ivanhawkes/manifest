#include <manifest/content/Definitions.h>

#include <cstddef>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include <jettison/dock/Definitions.h>
#include <jettison/physics/Components.h>
#include <jettison/physics/Parts.h>
#include <jettison/reflect/Reflect.h>
#include <jettison/sim/DefinitionRegistry.h>
#include <manifest/space/Cruise.h>
#include <manifest/space/StarSystem.h>
#include <manifest/space/Types.h>


namespace Manifest::Content
{
namespace
{
using Jettison::Serialise::YamlMigrations;

constexpr Jettison::Serialise::FormatVersion kVersion1{1};


template <typename T, auto Member> std::string_view IdOf(const entt::meta_any &definition)
{
	return definition.cast<const T &>().*Member;
}


bool IsUpper(char character)
{
	return character >= 'A' && character <= 'Z';
}


bool IsLowerOrDigit(char character)
{
	return (character >= 'a' && character <= 'z') || (character >= '0' && character <= '9');
}


bool IsLower(char character)
{
	return character >= 'a' && character <= 'z';
}
} // namespace


void RegisterTypes()
{
	static const bool registered = []
	{
		Jettison::Dock::RegisterTypes();
		Jettison::Physics::RegisterTypes();
		Manifest::Space::RegisterSystemTypes();
		Manifest::Space::RegisterTypes();
		using namespace Jettison::Reflect;
		constexpr Attribute kDefined = Attribute::Saved;

		RegisterEnum<Core::TradeUnit>("Manifest.TradeUnit")
		    .Value<Core::TradeUnit::Carat>("Carat")
		    .Value<Core::TradeUnit::TroyOunce>("TroyOunce")
		    .Value<Core::TradeUnit::Kilogram>("Kilogram")
		    .Value<Core::TradeUnit::Tonne>("Tonne")
		    .Value<Core::TradeUnit::Litre>("Litre")
		    .Value<Core::TradeUnit::Kilolitre>("Kilolitre")
		    .Value<Core::TradeUnit::CubicMetre>("CubicMetre")
		    .Value<Core::TradeUnit::Barrel>("Barrel")
		    .Value<Core::TradeUnit::MMBtu>("MMBtu")
		    .Value<Core::TradeUnit::Unit>("Unit")
		    .Value<Core::TradeUnit::Sheet>("Sheet")
		    .Value<Core::TradeUnit::SquareMetre>("SquareMetre")
		    .ExpectCount(Core::kTradeUnitCount);
		RegisterEnum<Core::Container>("Manifest.Container")
		    .Value<Core::Container::Tote>("Tote")
		    .Value<Core::Container::Case>("Case");
		RegisterEnum<Core::NodeType>("Manifest.NodeType")
		    .Value<Core::NodeType::Tech>("Tech")
		    .Value<Core::NodeType::Skill>("Skill")
		    .ExpectCount(Core::kNodeTypeCount);

		// Every stat, under its enumerator's name: a hull's baseStats are keyed by it.
		[]<std::size_t... At>(std::index_sequence<At...>)
		{
			auto stats = RegisterEnum<Core::EffectStat>("Manifest.EffectStat");
			(stats.Value<Core::kStatTable[At].stat>(Core::kStatTable[At].key), ...);
		}(std::make_index_sequence<Core::kStatTable.size()>{});
		RegisterType<Core::AgeNode>("Manifest.Age")
		    .Field<&Core::AgeNode::ageId>("ageId", kDefined)
		    .Field<&Core::AgeNode::displayName>("displayName", kDefined)
		    .Field<&Core::AgeNode::description>("description", kDefined);
		RegisterType<Core::CategoryNode>("Manifest.Category")
		    .Field<&Core::CategoryNode::categoryId>("categoryId", kDefined)
		    .Field<&Core::CategoryNode::displayName>("displayName", kDefined)
		    .Field<&Core::CategoryNode::type>("type", kDefined)
		    .Field<&Core::CategoryNode::description>("description", kDefined);
		RegisterType<Core::ItemNode>("Manifest.Item")
		    .Field<&Core::ItemNode::itemId>("itemId", kDefined)
		    .Field<&Core::ItemNode::categoryId>("categoryId", kDefined)
		    .Field<&Core::ItemNode::ageId>("ageId", kDefined)
		    .Field<&Core::ItemNode::displayName>("displayName", kDefined)
		    .Field<&Core::ItemNode::description>("description", kDefined)
		    .Field<&Core::ItemNode::unitsPerCubicMetre>("unitsPerCubicMetre", kDefined)
		    .Field<&Core::ItemNode::basePrice>("basePrice", kDefined)
		    .Field<&Core::ItemNode::unitType>("unitType", kDefined)
		    .Field<&Core::ItemNode::density>("density", kDefined)
		    .Field<&Core::ItemNode::packFactor>("packFactor", kDefined)
		    .Field<&Core::ItemNode::licensed>("licensed", kDefined)
		    .Field<&Core::ItemNode::container>("container", kDefined);
		RegisterType<Core::Prerequisite>("Manifest.Prerequisite")
		    .Field<&Core::Prerequisite::nodeId>("nodeId", kDefined)
		    .Field<&Core::Prerequisite::requiredTier>("requiredTier", kDefined);
		RegisterType<Core::SkillNode>("Manifest.Skill")
		    .Field<&Core::SkillNode::skillId>("skillId", kDefined)
		    .Field<&Core::SkillNode::displayName>("displayName", kDefined)
		    .Field<&Core::SkillNode::description>("description", kDefined)
		    .Field<&Core::SkillNode::nodeType>("nodeType", kDefined)
		    .Field<&Core::SkillNode::requiredSkills>("requires", kDefined)
		    .Field<&Core::SkillNode::maxTiers>("maxTiers", kDefined)
		    .Field<&Core::SkillNode::resourceCostPerTier>("resourceCostPerTier", kDefined)
		    .Field<&Core::SkillNode::targetEffectID>("targetEffectID", kDefined)
		    .Field<&Core::SkillNode::exclusiveGroupId>("exclusiveGroupId", kDefined)
		    .Field<&Core::SkillNode::gridX>("gridX", kDefined)
		    .Field<&Core::SkillNode::gridY>("gridY", kDefined);
		RegisterType<OxygenBank>("Manifest.OxygenBank")
		    .Field<&OxygenBank::tankId>("tankId", kDefined)
		    .Field<&OxygenBank::endurance>("endurance", kDefined);
		RegisterType<OxygenTankDefinition>("Manifest.OxygenTank")
		    .Field<&OxygenTankDefinition::tankId>("tankId", kDefined)
		    .Field<&OxygenTankDefinition::oxygen>("oxygen", kDefined)
		    .Field<&OxygenTankDefinition::dryMass>("dryMass", kDefined)
		    .Field<&OxygenTankDefinition::packedVolume>("packedVolume", kDefined);
		RegisterType<ShipClassSpec>("Manifest.Hull")
		    .Field<&ShipClassSpec::hullId>("hullId", kDefined)
		    .Field<&ShipClassSpec::className>("className", kDefined)
		    .Field<&ShipClassSpec::description>("description", kDefined)
		    .Field<&ShipClassSpec::baseStats>("baseStats", kDefined)
		    .Field<&ShipClassSpec::fitableEffects>("fitableEffects", kDefined)
		    .Field<&ShipClassSpec::occupants>("occupants", kDefined)
		    .Field<&ShipClassSpec::oxygenBank>("oxygenBank", kDefined)
		    .Field<&ShipClassSpec::scrubberCartridges>("scrubberCartridges", kDefined)
		    .Field<&ShipClassSpec::pelletMagazine>("pelletMagazine", kDefined)
		    .Field<&ShipClassSpec::driveId>("driveId", kDefined)
		    .Field<&ShipClassSpec::mass>("mass", kDefined)
		    .Field<&ShipClassSpec::price>("price", kDefined);
		RegisterEnum<OfferTarget>("Manifest.OfferTarget")
		    .Value<OfferTarget::Ship>("Ship")
		    .Value<OfferTarget::Station>("Station")
		    .ExpectCount(kOfferTargetCount);
		RegisterType<OfferDefinition>("Manifest.Offer")
		    .Field<&OfferDefinition::offerId>("offerId", kDefined)
		    .Field<&OfferDefinition::skillId>("skillId", kDefined)
		    .Field<&OfferDefinition::target>("target", kDefined)
		    .Field<&OfferDefinition::cost>("cost", kDefined)
		    .Field<&OfferDefinition::goods>("goods", kDefined)
		    .Field<&OfferDefinition::maxTier>("maxTier", kDefined);
		RegisterType<NamePoolDefinition>("Manifest.NamePool")
		    .Field<&NamePoolDefinition::pool>("pool", kDefined)
		    .Field<&NamePoolDefinition::names>("names", kDefined);

		RegisterType<AgeSelection>("Manifest.AgeSelection")
		    .Field<&AgeSelection::ageId>("ageId", kDefined);
		RegisterType<ItemSelection>("Manifest.ItemSelection")
		    .Field<&ItemSelection::itemId>("itemId", kDefined);
		RegisterType<SkillSelection>("Manifest.SkillSelection")
		    .Field<&SkillSelection::skillId>("skillId", kDefined);
		RegisterType<SkillRank>("Manifest.SkillRank")
		    .Field<&SkillRank::skillId>("skillId", kDefined)
		    .Field<&SkillRank::rank>("rank", kDefined);
		RegisterType<HullSelection>("Manifest.HullSelection")
		    .Field<&HullSelection::hullId>("hullId", kDefined);
		RegisterType<DriveSelection>("Manifest.DriveSelection")
		    .Field<&DriveSelection::driveId>("driveId", kDefined);
		RegisterType<ItemTotes>("Manifest.ItemTotes")
		    .Field<&ItemTotes::itemId>("itemId", kDefined)
		    .Field<&ItemTotes::totes>("totes", kDefined);
		RegisterType<WageTaxTuning>("Manifest.WageTaxTuning")
		    .Field<&WageTaxTuning::initialBps>("initialBps", kDefined)
		    .Field<&WageTaxTuning::minBps>("minBps", kDefined)
		    .Field<&WageTaxTuning::maxBps>("maxBps", kDefined)
		    .Field<&WageTaxTuning::stepBps>("stepBps", kDefined)
		    .Field<&WageTaxTuning::reservePerPerson>("reservePerPerson", kDefined)
		    .Field<&WageTaxTuning::surplusBps>("surplusBps", kDefined);
		RegisterType<BasicIncomeTuning>("Manifest.BasicIncomeTuning")
		    .Field<&BasicIncomeTuning::most>("most", kDefined)
		    .Field<&BasicIncomeTuning::step>("step", kDefined)
		    .Field<&BasicIncomeTuning::needBelow>("needBelow", kDefined)
		    .Field<&BasicIncomeTuning::enoughAbove>("enoughAbove", kDefined)
		    .Field<&BasicIncomeTuning::reserveDays>("reserveDays", kDefined);
		RegisterType<MinimumWageTuning>("Manifest.MinimumWageTuning")
		    .Field<&MinimumWageTuning::mostBps>("mostBps", kDefined)
		    .Field<&MinimumWageTuning::stepBps>("stepBps", kDefined)
		    .Field<&MinimumWageTuning::happinessBelow>("happinessBelow", kDefined)
		    .Field<&MinimumWageTuning::raiseGainsBps>("raiseGainsBps", kDefined)
		    .Field<&MinimumWageTuning::lowerGainsBps>("lowerGainsBps", kDefined);
		RegisterType<StrikeTuning>("Manifest.StrikeTuning")
		    .Field<&StrikeTuning::gainsBps>("gainsBps", kDefined)
		    .Field<&StrikeTuning::happinessBelow>("happinessBelow", kDefined)
		    .Field<&StrikeTuning::days>("days", kDefined)
		    .Field<&StrikeTuning::restDays>("restDays", kDefined)
		    .Field<&StrikeTuning::raiseBps>("raiseBps", kDefined)
		    .Field<&StrikeTuning::mostBps>("mostBps", kDefined);
		RegisterType<EconomyTuning>("Manifest.EconomyTuning")
		    .Field<&EconomyTuning::intervalSeconds>("intervalSeconds", kDefined)
		    .Field<&EconomyTuning::wageTax>("wageTax", kDefined)
		    .Field<&EconomyTuning::basicIncome>("basicIncome", kDefined)
		    .Field<&EconomyTuning::minimumWage>("minimumWage", kDefined)
		    .Field<&EconomyTuning::strikes>("strikes", kDefined);
		RegisterType<NeedDefinition>("Manifest.Need")
		    .Field<&NeedDefinition::needId>("needId", kDefined)
		    .Field<&NeedDefinition::weight>("weight", kDefined)
		    .Field<&NeedDefinition::healthLost>("healthLost", kDefined)
		    .Field<&NeedDefinition::perThousandPerDay>("perThousandPerDay", kDefined)
		    .Field<&NeedDefinition::unit>("unit", kDefined)
		    .Field<&NeedDefinition::items>("items", kDefined);
		RegisterType<CategorySelection>("Manifest.CategorySelection")
		    .Field<&CategorySelection::categoryId>("categoryId", kDefined);
		RegisterType<DemandBucket>("Manifest.DemandBucket")
		    .Field<&DemandBucket::bucketId>("bucketId", kDefined)
		    .Field<&DemandBucket::premium>("premium", kDefined)
		    .Field<&DemandBucket::demandShare>("demandShare", kDefined)
		    .Field<&DemandBucket::categories>("categories", kDefined);
		RegisterType<PopulationClass>("Manifest.PopulationClass")
		    .Field<&PopulationClass::classId>("classId", kDefined)
		    .Field<&PopulationClass::people>("people", kDefined)
		    .Field<&PopulationClass::income>("income", kDefined)
		    .Field<&PopulationClass::wealth>("wealth", kDefined);
		RegisterType<OverworkTuning>("Manifest.OverworkTuning")
		    .Field<&OverworkTuning::maxBps>("maxBps", kDefined)
		    .Field<&OverworkTuning::happiness>("happiness", kDefined)
		    .Field<&OverworkTuning::health>("health", kDefined)
		    .Field<&OverworkTuning::workLost>("workLost", kDefined)
		    .Field<&OverworkTuning::wearyDays>("wearyDays", kDefined)
		    .Field<&OverworkTuning::restDays>("restDays", kDefined);
		RegisterType<HappinessTuning>("Manifest.HappinessTuning")
		    .Field<&HappinessTuning::spendPerDay>("spendPerDay", kDefined)
		    .Field<&HappinessTuning::saveDays>("saveDays", kDefined)
		    .Field<&HappinessTuning::wearDays>("wearDays", kDefined)
		    .Field<&HappinessTuning::newDays>("newDays", kDefined)
		    .Field<&HappinessTuning::possessions>("possessions", kDefined)
		    .Field<&HappinessTuning::somethingNew>("somethingNew", kDefined)
		    .Field<&HappinessTuning::variety>("variety", kDefined)
		    .Field<&HappinessTuning::varietyNeedId>("varietyNeedId", kDefined);
		RegisterType<ConditionTuning>("Manifest.ConditionTuning")
		    .Field<&ConditionTuning::initial>("initial", kDefined)
		    .Field<&ConditionTuning::healthPerHour>("healthPerHour", kDefined)
		    .Field<&ConditionTuning::happinessPerHour>("happinessPerHour", kDefined)
		    .Field<&ConditionTuning::healthWorkFloor>("healthWorkFloor", kDefined)
		    .Field<&ConditionTuning::happinessWorkFloor>("happinessWorkFloor", kDefined);
		RegisterType<ProductionTuning>("Manifest.ProductionTuning")
		    .Field<&ProductionTuning::batchSeconds>("batchSeconds", kDefined)
		    .Field<&ProductionTuning::wageShare>("wageShare", kDefined)
		    .Field<&ProductionTuning::recipeWageShare>("recipeWageShare", kDefined)
		    .Field<&ProductionTuning::unsoldBatches>("unsoldBatches", kDefined);
		RegisterType<LifeSupportTuning>("Manifest.LifeSupportTuning")
		    .Field<&LifeSupportTuning::oxygenKilogramsPerOccupantDay>(
		        "oxygenKilogramsPerOccupantDay", kDefined)
		    .Field<&LifeSupportTuning::cartridgeOccupantDays>("cartridgeOccupantDays", kDefined)
		    .Field<&LifeSupportTuning::oxygenItemId>("oxygenItemId", kDefined)
		    .Field<&LifeSupportTuning::cartridgeItemId>("cartridgeItemId", kDefined)
		    .Field<&LifeSupportTuning::exchangeSeconds>("exchangeSeconds", kDefined)
		    .Field<&LifeSupportTuning::exchangeFee>("exchangeFee", kDefined)
		    .Field<&LifeSupportTuning::recyclerShares>("recyclerShares", kDefined);
		RegisterType<FuelTuning>("Manifest.FuelTuning")
		    .Field<&FuelTuning::tankTonnesPerTonne>("tankTonnesPerTonne", kDefined)
		    .Field<&FuelTuning::occupantKilograms>("occupantKilograms", kDefined)
		    .Field<&FuelTuning::reactionMassItemId>("reactionMassItemId", kDefined)
		    .Field<&FuelTuning::thrustSharesBps>("thrustSharesBps", kDefined)
		    .Field<&FuelTuning::legAllowanceSeconds>("legAllowanceSeconds", kDefined)
		    .Field<&FuelTuning::magazineFillShare>("magazineFillShare", kDefined);
		RegisterType<HandicapTuning>("Manifest.HandicapTuning")
		    .Field<&HandicapTuning::dockedHours>("dockedHours", kDefined)
		    .Field<&HandicapTuning::choosingHours>("choosingHours", kDefined)
		    .Field<&HandicapTuning::biddingHours>("biddingHours", kDefined)
		    .Field<&HandicapTuning::lotShare>("lotShare", kDefined);
		RegisterType<ScoutingTuning>("Manifest.ScoutingTuning")
		    .Field<&ScoutingTuning::idleHours>("idleHours", kDefined)
		    .Field<&ScoutingTuning::oldReportHours>("oldReportHours", kDefined)
		    .Field<&ScoutingTuning::mostDays>("mostDays", kDefined)
		    .Field<&ScoutingTuning::againDays>("againDays", kDefined)
		    .Field<&ScoutingTuning::costShare>("costShare", kDefined);
		RegisterType<AutopilotTuning>("Manifest.AutopilotTuning")
		    .Field<&AutopilotTuning::goodTradeShare>("goodTradeShare", kDefined)
		    .Field<&AutopilotTuning::haulersPerGood>("haulersPerGood", kDefined)
		    .Field<&AutopilotTuning::cutLossHours>("cutLossHours", kDefined)
		    .Field<&AutopilotTuning::volumeWeight>("volumeWeight", kDefined)
		    .Field<&AutopilotTuning::margins>("margins", kDefined)
		    .Field<&AutopilotTuning::players>("players", kDefined)
		    .Field<&AutopilotTuning::world>("world", kDefined)
		    .Field<&AutopilotTuning::routeIdleHours>("routeIdleHours", kDefined)
		    .Field<&AutopilotTuning::scouting>("scouting", kDefined);
		RegisterType<LicenceTuning>("Manifest.LicenceTuning")
		    .Field<&LicenceTuning::feeCredits>("feeCredits", kDefined);
		RegisterType<RegionPriceTuning>("Manifest.RegionPriceTuning")
		    .Field<&RegionPriceTuning::creditsPerPersonRank>("creditsPerPersonRank", kDefined)
		    .Field<&RegionPriceTuning::mostUnhappyDiscount>("mostUnhappyDiscount", kDefined)
		    .Field<&RegionPriceTuning::portfolioGrowth>("portfolioGrowth", kDefined);
		RegisterType<LobbyTuning>("Manifest.LobbyTuning")
		    .Field<&LobbyTuning::perPersonDay>("perPersonDay", kDefined)
		    .Field<&LobbyTuning::termDays>("termDays", kDefined)
		    .Field<&LobbyTuning::resistHappiness>("resistHappiness", kDefined);
		RegisterType<CompanyTuning>("Manifest.CompanyTuning")
		    .Field<&CompanyTuning::startingCredits>("startingCredits", kDefined)
		    .Field<&CompanyTuning::foundingPrice>("foundingPrice", kDefined)
		    .Field<&CompanyTuning::starterGateShare>("starterGateShare", kDefined)
		    .Field<&CompanyTuning::regionPrice>("regionPrice", kDefined)
		    .Field<&CompanyTuning::npcReserveTimes>("npcReserveTimes", kDefined)
		    .Field<&CompanyTuning::expansionCooldownDays>("expansionCooldownDays", kDefined)
		    .Field<&CompanyTuning::mostShips>("mostShips", kDefined)
		    .Field<&CompanyTuning::lobby>("lobby", kDefined);
		RegisterType<MarketTuning>("Manifest.MarketTuning")
		    .Field<&MarketTuning::listingFeeBps>("listingFeeBps", kDefined)
		    .Field<&MarketTuning::orderLifeSeconds>("orderLifeSeconds", kDefined)
		    .Field<&MarketTuning::salesWindowSeconds>("salesWindowSeconds", kDefined)
		    .Field<&MarketTuning::reportDelaySeconds>("reportDelaySeconds", kDefined)
		    .Field<&MarketTuning::farReportDelaySeconds>("farReportDelaySeconds", kDefined)
		    .Field<&MarketTuning::consignmentFeePerToteDay>("consignmentFeePerToteDay", kDefined)
		    .Field<&MarketTuning::consignmentMarketTotes>("consignmentMarketTotes", kDefined)
		    .Field<&MarketTuning::consignmentCompanyTotes>("consignmentCompanyTotes", kDefined)
		    .Field<&MarketTuning::reportPrice>("reportPrice", kDefined)
		    .Field<&MarketTuning::forwardMarginBps>("forwardMarginBps", kDefined)
		    .Field<&MarketTuning::forwardMostDays>("forwardMostDays", kDefined)
		    .Field<&MarketTuning::auctionDays>("auctionDays", kDefined)
		    .Field<&MarketTuning::auctionReserveBps>("auctionReserveBps", kDefined)
		    .Field<&MarketTuning::auctionRaiseBps>("auctionRaiseBps", kDefined)
		    .Field<&MarketTuning::loanMostDays>("loanMostDays", kDefined);
		RegisterType<ClassChargesTuning>("Manifest.ClassChargesTuning")
		    .Field<&ClassChargesTuning::padClass>("padClass", kDefined)
		    .Field<&ClassChargesTuning::dockingFee>("dockingFee", kDefined)
		    .Field<&ClassChargesTuning::berthFeePerHour>("berthFeePerHour", kDefined);
		RegisterType<PricingTuning>("Manifest.PricingTuning")
		    .Field<&PricingTuning::raiseAboveBps>("raiseAboveBps", kDefined)
		    .Field<&PricingTuning::lowerBelowBps>("lowerBelowBps", kDefined)
		    .Field<&PricingTuning::stepBps>("stepBps", kDefined)
		    .Field<&PricingTuning::minLevelBps>("minLevelBps", kDefined)
		    .Field<&PricingTuning::maxLevelBps>("maxLevelBps", kDefined);
		RegisterType<ChargesTuning>("Manifest.ChargesTuning")
		    .Field<&ChargesTuning::padClasses>("padClasses", kDefined)
		    .Field<&ChargesTuning::berthFeePerOccupantHour>("berthFeePerOccupantHour", kDefined)
		    .Field<&ChargesTuning::arrearsRateBps>("arrearsRateBps", kDefined)
		    .Field<&ChargesTuning::maxArrearsRateBps>("maxArrearsRateBps", kDefined)
		    .Field<&ChargesTuning::seizureGraceDays>("seizureGraceDays", kDefined)
		    .Field<&ChargesTuning::pricing>("pricing", kDefined);
		RegisterType<CreditTuning>("Manifest.CreditTuning")
		    .Field<&CreditTuning::repayShareBps>("repayShareBps", kDefined)
		    .Field<&CreditTuning::defaultShareBps>("defaultShareBps", kDefined)
		    .Field<&CreditTuning::graceDays>("graceDays", kDefined)
		    .Field<&CreditTuning::claimPerPerson>("claimPerPerson", kDefined)
		    .Field<&CreditTuning::npcShareBps>("npcShareBps", kDefined);
		RegisterType<BrokerTuning>("Manifest.BrokerTuning")
		    .Field<&BrokerTuning::treasury>("treasury", kDefined)
		    .Field<&BrokerTuning::spreadBps>("spreadBps", kDefined);
		RegisterType<ConcessionTuning>("Manifest.ConcessionTuning")
		    .Field<&ConcessionTuning::termHours>("termHours", kDefined);
		RegisterType<CorruptionBandTuning>("Manifest.CorruptionBandTuning")
		    .Field<&CorruptionBandTuning::cleanBelow>("cleanBelow", kDefined)
		    .Field<&CorruptionBandTuning::lowBelow>("lowBelow", kDefined)
		    .Field<&CorruptionBandTuning::moderateBelow>("moderateBelow", kDefined)
		    .Field<&CorruptionBandTuning::highBelow>("highBelow", kDefined);
		RegisterType<ExtractionTuning>("Manifest.ExtractionTuning")
		    .Field<&ExtractionTuning::inputs>("inputs", kDefined)
		    .Field<&ExtractionTuning::upkeep>("upkeep", kDefined)
		    .Field<&ExtractionTuning::totesPerHour>("totesPerHour", kDefined)
		    .Field<&ExtractionTuning::workers>("workers", kDefined)
		    .Field<&ExtractionTuning::wagePerWorkerHour>("wagePerWorkerHour", kDefined)
		    .Field<&ExtractionTuning::robotItem>("robotItem", kDefined)
		    .Field<&ExtractionTuning::workersPerRobot>("workersPerRobot", kDefined);
		RegisterType<NeedRelief>("Manifest.NeedRelief")
		    .Field<&NeedRelief::needId>("needId", kDefined)
		    .Field<&NeedRelief::share>("share", kDefined);
		RegisterType<TerraformStage>("Manifest.TerraformStage")
		    .Field<&TerraformStage::stageId>("stageId", kDefined)
		    .Field<&TerraformStage::days>("days", kDefined)
		    .Field<&TerraformStage::inputsPerDay>("inputsPerDay", kDefined)
		    .Field<&TerraformStage::relief>("relief", kDefined)
		    .Field<&TerraformStage::growth>("growth", kDefined);
		RegisterType<CapitalTuning>("Manifest.CapitalTuning")
		    .Field<&CapitalTuning::employer>("employer", kDefined)
		    .Field<&CapitalTuning::households>("households", kDefined)
		    .Field<&CapitalTuning::broker>("broker", kDefined);
		RegisterType<MarketEntry>("Manifest.MarketEntry")
		    .Field<&MarketEntry::itemId>("itemId", kDefined)
		    .Field<&MarketEntry::regionId>("regionId", kDefined)
		    .Field<&MarketEntry::production>("production", kDefined)
		    .Field<&MarketEntry::demand>("demand", kDefined)
		    .Field<&MarketEntry::recipeId>("recipeId", kDefined)
		    .Field<&MarketEntry::stock>("stock", kDefined);
		RegisterEnum<WorldKind>("Manifest.WorldKind")
		    .Value<WorldKind::Developed>("Developed")
		    .Value<WorldKind::Undeveloped>("Undeveloped")
		    .Value<WorldKind::Ruined>("Ruined")
		    .Value<WorldKind::Resource>("Resource")
		    .ExpectCount(kWorldKindCount);
		RegisterType<ColonyWorld>("Manifest.ColonyWorld")
		    .Field<&ColonyWorld::kind>("kind", kDefined)
		    .Field<&ColonyWorld::weight>("weight", kDefined)
		    .Field<&ColonyWorld::treasury>("treasury", kDefined)
		    .Field<&ColonyWorld::market>("market", kDefined);
		RegisterType<ColonyTuning>("Manifest.ColonyTuning")
		    .Field<&ColonyTuning::inputs>("inputs", kDefined)
		    .Field<&ColonyTuning::founders>("founders", kDefined)
		    .Field<&ColonyTuning::settlerItem>("settlerItem", kDefined)
		    .Field<&ColonyTuning::growthPerDay>("growthPerDay", kDefined)
		    .Field<&ColonyTuning::emigrationFloor>("emigrationFloor", kDefined)
		    .Field<&ColonyTuning::terraforming>("terraforming", kDefined)
		    .Field<&ColonyTuning::capital>("capital", kDefined)
		    .Field<&ColonyTuning::worlds>("worlds", kDefined)
		    .Field<&ColonyTuning::deposit>("deposit", kDefined)
		    .Field<&ColonyTuning::chargeBps>("chargeBps", kDefined)
		    .Field<&ColonyTuning::deadlineDays>("deadlineDays", kDefined)
		    .Field<&ColonyTuning::failDays>("failDays", kDefined)
		    .Field<&ColonyTuning::shortShare>("shortShare", kDefined)
		    .Field<&ColonyTuning::portGraceDays>("portGraceDays", kDefined);
		RegisterType<ExpeditionTuning>("Manifest.ExpeditionTuning")
		    .Field<&ExpeditionTuning::services>("services", kDefined)
		    .Field<&ExpeditionTuning::mobilisationBps>("mobilisationBps", kDefined)
		    .Field<&ExpeditionTuning::contingencyBps>("contingencyBps", kDefined)
		    .Field<&ExpeditionTuning::inputs>("inputs", kDefined)
		    .Field<&ExpeditionTuning::workDays>("workDays", kDefined)
		    .Field<&ExpeditionTuning::ftlMultiple>("ftlMultiple", kDefined)
		    .Field<&ExpeditionTuning::pacing>("pacing", kDefined)
		    .Field<&ExpeditionTuning::leastLightYears>("leastLightYears", kDefined)
		    .Field<&ExpeditionTuning::commissioningHours>("commissioningHours", kDefined)
		    .Field<&ExpeditionTuning::laneSecondsPerLightYear>("laneSecondsPerLightYear", kDefined)
		    .Field<&ExpeditionTuning::crossing>("crossing", kDefined)
		    .Field<&ExpeditionTuning::crossingLightYears>("crossingLightYears", kDefined)
		    .Field<&ExpeditionTuning::deadlineDays>("deadlineDays", kDefined)
		    .Field<&ExpeditionTuning::priorityPremium>("priorityPremium", kDefined)
		    .Field<&ExpeditionTuning::publicEquipment>("publicEquipment", kDefined);
		RegisterType<MoongateTuning>("Manifest.MoongateTuning")
		    .Field<&MoongateTuning::services>("services", kDefined)
		    .Field<&MoongateTuning::inputs>("inputs", kDefined);
		RegisterType<FrontierTuning>("Manifest.FrontierTuning")
		    .Field<&FrontierTuning::peoplePerShip>("peoplePerShip", kDefined)
		    .Field<&FrontierTuning::intervalDays>("intervalDays", kDefined)
		    .Field<&FrontierTuning::edgeLightYears>("edgeLightYears", kDefined)
		    .Field<&FrontierTuning::mostPlanets>("mostPlanets", kDefined)
		    .Field<&FrontierTuning::mostSystems>("mostSystems", kDefined)
		    .Field<&FrontierTuning::deposits>("deposits", kDefined);
		RegisterType<ProcurementTuning>("Manifest.ProcurementTuning")
		    .Field<&ProcurementTuning::performanceSecurityRate>("performanceSecurityRate", kDefined)
		    .Field<&ProcurementTuning::minBidDays>("minBidDays", kDefined)
		    .Field<&ProcurementTuning::maxBidDays>("maxBidDays", kDefined)
		    .Field<&ProcurementTuning::minDeliveryDays>("minDeliveryDays", kDefined)
		    .Field<&ProcurementTuning::maxDeliveryDays>("maxDeliveryDays", kDefined)
		    .Field<&ProcurementTuning::aiBidDays>("aiBidDays", kDefined)
		    .Field<&ProcurementTuning::aiDeliveryDays>("aiDeliveryDays", kDefined)
		    .Field<&ProcurementTuning::maxOpenTenders>("maxOpenTenders", kDefined)
		    .Field<&ProcurementTuning::maxBids>("maxBids", kDefined)
		    .Field<&ProcurementTuning::keptClosed>("keptClosed", kDefined)
		    .Field<&ProcurementTuning::untakenDays>("untakenDays", kDefined)
		    .Field<&ProcurementTuning::mostBudgetTimes>("mostBudgetTimes", kDefined)
		    .Field<&ProcurementTuning::corruption>("corruption", kDefined)
		    .Field<&ProcurementTuning::maxInfluenceShare>("maxInfluenceShare", kDefined)
		    .Field<&ProcurementTuning::corruptionBands>("corruptionBands", kDefined);
		RegisterEnum<FacilityKind>("Manifest.FacilityKind")
		    .Value<FacilityKind::Workshop>("Workshop")
		    .Value<FacilityKind::CoalPlant>("CoalPlant")
		    .Value<FacilityKind::GasPlant>("GasPlant")
		    .Value<FacilityKind::SolarFarm>("SolarFarm")
		    .Value<FacilityKind::Smelter>("Smelter")
		    .Value<FacilityKind::SteelMill>("SteelMill")
		    .Value<FacilityKind::ChemicalPlant>("ChemicalPlant")
		    .Value<FacilityKind::Refinery>("Refinery")
		    .Value<FacilityKind::PolysiliconPlant>("PolysiliconPlant")
		    .Value<FacilityKind::ChipFab>("ChipFab")
		    .Value<FacilityKind::ElectronicsFactory>("ElectronicsFactory")
		    .Value<FacilityKind::BatteryFactory>("BatteryFactory")
		    .Value<FacilityKind::TurbineWorks>("TurbineWorks")
		    .Value<FacilityKind::RobotFactory>("RobotFactory")
		    .Value<FacilityKind::ServerFarm>("ServerFarm")
		    .Value<FacilityKind::AiLab>("AiLab")
		    .Value<FacilityKind::NuclearPlant>("NuclearPlant")
		    .Value<FacilityKind::WindFarm>("WindFarm")
		    .Value<FacilityKind::GridBattery>("GridBattery")
		    .Value<FacilityKind::FusionPlant>("FusionPlant")
		    .Value<FacilityKind::Remediation>("Remediation")
		    .ExpectCount(kFacilityKindCount);
		RegisterType<ProjectDefinition>("Manifest.Project")
		    .Field<&ProjectDefinition::projectId>("projectId", kDefined)
		    .Field<&ProjectDefinition::requiredSkills>("requires", kDefined)
		    .Field<&ProjectDefinition::facility>("facility", kDefined)
		    .Field<&ProjectDefinition::capability>("capability", kDefined)
		    .Field<&ProjectDefinition::inputs>("inputs", kDefined)
		    .Field<&ProjectDefinition::workDays>("workDays", kDefined)
		    .Field<&ProjectDefinition::priorityPremium>("priorityPremium", kDefined)
		    .Field<&ProjectDefinition::unlocksRecipe>("unlocksRecipe", kDefined)
		    .Field<&ProjectDefinition::teachesSkill>("teachesSkill", kDefined)
		    .Field<&ProjectDefinition::buildsPort>("buildsPort", kDefined)
		    .Field<&ProjectDefinition::builds>("builds", kDefined)
		    .Field<&ProjectDefinition::rank>("rank", kDefined)
		    .Field<&ProjectDefinition::lotCredits>("lotCredits", kDefined);
		RegisterType<PowerPlant>("Manifest.PowerPlant")
		    .Field<&PowerPlant::kind>("kind", kDefined)
		    .Field<&PowerPlant::megawatts>("megawatts", kDefined)
		    .Field<&PowerPlant::fuelItem>("fuelItem", kDefined)
		    .Field<&PowerPlant::fuelTotesPerMegawattDay>("fuelTotesPerMegawattDay", kDefined)
		    .Field<&PowerPlant::stores>("stores", kDefined);
		RegisterType<PowerTuning>("Manifest.PowerTuning")
		    .Field<&PowerTuning::plants>("plants", kDefined)
		    .Field<&PowerTuning::householdWatts>("householdWatts", kDefined)
		    .Field<&PowerTuning::industryWattsPerCredit>("industryWattsPerCredit", kDefined)
		    .Field<&PowerTuning::poweredWork>("poweredWork", kDefined)
		    .Field<&PowerTuning::unpoweredWork>("unpoweredWork", kDefined)
		    .Field<&PowerTuning::happiness>("happiness", kDefined)
		    .Field<&PowerTuning::buildAt>("buildAt", kDefined)
		    .Field<&PowerTuning::fuelDays>("fuelDays", kDefined);
		RegisterType<ComputeTuning>("Manifest.ComputeTuning")
		    .Field<&ComputeTuning::farmCompute>("farmCompute", kDefined)
		    .Field<&ComputeTuning::farmMegawatts>("farmMegawatts", kDefined)
		    .Field<&ComputeTuning::labMegawatts>("labMegawatts", kDefined)
		    .Field<&ComputeTuning::computePerThousand>("computePerThousand", kDefined)
		    .Field<&ComputeTuning::worn>("worn", kDefined)
		    .Field<&ComputeTuning::wearDays>("wearDays", kDefined)
		    .Field<&ComputeTuning::capabilityDays>("capabilityDays", kDefined)
		    .Field<&ComputeTuning::automation>("automation", kDefined)
		    .Field<&ComputeTuning::research>("research", kDefined);
		RegisterType<FacilitySelection>("Manifest.FacilitySelection")
		    .Field<&FacilitySelection::kind>("kind", kDefined);
		RegisterType<RankedSkill>("Manifest.RankedSkill")
		    .Field<&RankedSkill::skillId>("skillId", kDefined)
		    .Field<&RankedSkill::items>("items", kDefined)
		    .Field<&RankedSkill::facilities>("facilities", kDefined)
		    .Field<&RankedSkill::outputPerRank>("outputPerRank", kDefined)
		    .Field<&RankedSkill::happinessPerRank>("happinessPerRank", kDefined);
		RegisterType<RemediationTuning>("Manifest.RemediationTuning")
		    .Field<&RemediationTuning::output>("output", kDefined)
		    .Field<&RemediationTuning::items>("items", kDefined);
		RegisterType<RanksTuning>("Manifest.RanksTuning")
		    .Field<&RanksTuning::upkeepDays>("upkeepDays", kDefined)
		    .Field<&RanksTuning::keptDays>("keptDays", kDefined)
		    .Field<&RanksTuning::upkeepFloor>("upkeepFloor", kDefined)
		    .Field<&RanksTuning::climbKept>("climbKept", kDefined)
		    .Field<&RanksTuning::upkeepMarkup>("upkeepMarkup", kDefined)
		    .Field<&RanksTuning::recyclingSkill>("recyclingSkill", kDefined)
		    .Field<&RanksTuning::recycledItems>("recycledItems", kDefined)
		    .Field<&RanksTuning::recycled>("recycled", kDefined)
		    .Field<&RanksTuning::skills>("skills", kDefined);
		RegisterType<RecipeDefinition>("Manifest.Recipe")
		    .Field<&RecipeDefinition::recipeId>("recipeId", kDefined)
		    .Field<&RecipeDefinition::inputs>("inputs", kDefined)
		    .Field<&RecipeDefinition::outputs>("outputs", kDefined)
		    .Field<&RecipeDefinition::facility>("facility", kDefined)
		    .Field<&RecipeDefinition::drawTimes>("drawTimes", kDefined)
		    .Field<&RecipeDefinition::skillId>("skillId", kDefined);
		RegisterType<HealthFine>("Manifest.HealthFine")
		    .Field<&HealthFine::belowHealth>("belowHealth", kDefined)
		    .Field<&HealthFine::fineBps>("fineBps", kDefined);
		RegisterType<FinesTuning>("Manifest.FinesTuning")
		    .Field<&FinesTuning::overrideMaxBps>("overrideMaxBps", kDefined);
		RegisterType<RaidTuning>("Manifest.RaidTuning")
		    .Field<&RaidTuning::chanceBps>("chanceBps", kDefined)
		    .Field<&RaidTuning::creditsPerBps>("creditsPerBps", kDefined)
		    .Field<&RaidTuning::mostChanceBps>("mostChanceBps", kDefined)
		    .Field<&RaidTuning::leastShareBps>("leastShareBps", kDefined)
		    .Field<&RaidTuning::mostShareBps>("mostShareBps", kDefined);
		RegisterType<InsuranceTuning>("Manifest.InsuranceTuning")
		    .Field<&InsuranceTuning::coverBps>("coverBps", kDefined)
		    .Field<&InsuranceTuning::loadingBps>("loadingBps", kDefined)
		    .Field<&InsuranceTuning::mostLoadingBps>("mostLoadingBps", kDefined)
		    .Field<&InsuranceTuning::reserve>("reserve", kDefined);
		RegisterType<BookingsTuning>("Manifest.BookingsTuning")
		    .Field<&BookingsTuning::arrivalHours>("arrivalHours", kDefined)
		    .Field<&BookingsTuning::queueHours>("queueHours", kDefined)
		    .Field<&BookingsTuning::serviceHours>("serviceHours", kDefined)
		    .Field<&BookingsTuning::priorityBps>("priorityBps", kDefined)
		    .Field<&BookingsTuning::maxPriorityBps>("maxPriorityBps", kDefined);
		RegisterType<PortOperationTuning>("Manifest.PortOperationTuning")
		    .Field<&PortOperationTuning::bidDays>("bidDays", kDefined)
		    .Field<&PortOperationTuning::termDays>("termDays", kDefined)
		    .Field<&PortOperationTuning::security>("security", kDefined);
		RegisterType<PortTuning>("Manifest.PortTuning")
		    .Field<&PortTuning::cost>("cost", kDefined)
		    .Field<&PortTuning::mobilisationBps>("mobilisationBps", kDefined)
		    .Field<&PortTuning::deadlineDays>("deadlineDays", kDefined)
		    .Field<&PortTuning::workDays>("workDays", kDefined)
		    .Field<&PortTuning::inputs>("inputs", kDefined)
		    .Field<&PortTuning::publicAfterDays>("publicAfterDays", kDefined)
		    .Field<&PortTuning::operation>("operation", kDefined);
		RegisterType<HaulageTuning>("Manifest.HaulageTuning")
		    .Field<&HaulageTuning::handlingBps>("handlingBps", kDefined)
		    .Field<&HaulageTuning::mostHandlingBps>("mostHandlingBps", kDefined)
		    .Field<&HaulageTuning::crewBps>("crewBps", kDefined)
		    .Field<&HaulageTuning::haulBps>("haulBps", kDefined)
		    .Field<&HaulageTuning::mostHaulBps>("mostHaulBps", kDefined)
		    .Field<&HaulageTuning::headroom>("headroom", kDefined)
		    .Field<&HaulageTuning::leastTotesPerHour>("leastTotesPerHour", kDefined)
		    .Field<&HaulageTuning::pantryHours>("pantryHours", kDefined);
		RegisterType<StationTuning>("Manifest.StationTuning")
		    .Field<&StationTuning::operatorShareBps>("operatorShareBps", kDefined)
		    .Field<&StationTuning::leastShareBps>("leastShareBps", kDefined)
		    .Field<&StationTuning::mostShareBps>("mostShareBps", kDefined)
		    .Field<&StationTuning::shareStepBps>("shareStepBps", kDefined)
		    .Field<&StationTuning::refitDiscountBps>("refitDiscountBps", kDefined)
		    .Field<&StationTuning::resaleBps>("resaleBps", kDefined);
		RegisterType<GateFareTuning>("Manifest.GateFareTuning")
		    .Field<&GateFareTuning::minBps>("minBps", kDefined)
		    .Field<&GateFareTuning::stargateMaxBps>("stargateMaxBps", kDefined)
		    .Field<&GateFareTuning::moongateMaxBps>("moongateMaxBps", kDefined)
		    .Field<&GateFareTuning::tollTaxBps>("tollTaxBps", kDefined);
		RegisterType<DamageTuning>("Manifest.DamageTuning")
		    .Field<&DamageTuning::safeSpeed>("safeSpeed", kDefined)
		    .Field<&DamageTuning::creditsPerTonneSpeedSquared>("creditsPerTonneSpeedSquared", kDefined);
		RegisterType<RescueTuning>("Manifest.RescueTuning")
		    .Field<&RescueTuning::dockingFees>("dockingFees", kDefined)
		    .Field<&RescueTuning::accelerationMilliG>("accelerationMilliG", kDefined)
		    .Field<&RescueTuning::airDays>("airDays", kDefined)
		    .Field<&RescueTuning::fuelShare>("fuelShare", kDefined);
		RegisterType<SocialTuning>("Manifest.SocialTuning")
		    .Field<&SocialTuning::start>("start", kDefined)
		    .Field<&SocialTuning::most>("most", kDefined)
		    .Field<&SocialTuning::driftBps>("driftBps", kDefined)
		    .Field<&SocialTuning::leastCredits>("leastCredits", kDefined)
		    .Field<&SocialTuning::restDays>("restDays", kDefined)
		    .Field<&SocialTuning::smuggling>("smuggling", kDefined)
		    .Field<&SocialTuning::freightFailed>("freightFailed", kDefined)
		    .Field<&SocialTuning::freightDelivered>("freightDelivered", kDefined)
		    .Field<&SocialTuning::tenderFailed>("tenderFailed", kDefined)
		    .Field<&SocialTuning::tenderDelivered>("tenderDelivered", kDefined)
		    .Field<&SocialTuning::loanDefaulted>("loanDefaulted", kDefined)
		    .Field<&SocialTuning::loanRepaid>("loanRepaid", kDefined)
		    .Field<&SocialTuning::override>("override", kDefined)
		    .Field<&SocialTuning::passengersFailed>("passengersFailed", kDefined)
		    .Field<&SocialTuning::passengersBrought>("passengersBrought", kDefined);
		RegisterType<PassengerTuning>("Manifest.PassengerTuning")
		    .Field<&PassengerTuning::mostWaiting>("mostWaiting", kDefined)
		    .Field<&PassengerTuning::hoursBetween>("hoursBetween", kDefined)
		    .Field<&PassengerTuning::waitHours>("waitHours", kDefined)
		    .Field<&PassengerTuning::sizes>("sizes", kDefined)
		    .Field<&PassengerTuning::planetWeight>("planetWeight", kDefined)
		    .Field<&PassengerTuning::systemWeight>("systemWeight", kDefined)
		    .Field<&PassengerTuning::beyondWeight>("beyondWeight", kDefined)
		    .Field<&PassengerTuning::farePerPerson>("farePerPerson", kDefined)
		    .Field<&PassengerTuning::farePerHour>("farePerHour", kDefined)
		    .Field<&PassengerTuning::householdBps>("householdBps", kDefined)
		    .Field<&PassengerTuning::dueHours>("dueHours", kDefined)
		    .Field<&PassengerTuning::dueTimes>("dueTimes", kDefined)
		    .Field<&PassengerTuning::lateHours>("lateHours", kDefined)
		    .Field<&PassengerTuning::airSpareDays>("airSpareDays", kDefined);
		RegisterType<CustomsTuning>("Manifest.CustomsTuning")
		    .Field<&CustomsTuning::hullCubicMetres>("hullCubicMetres", kDefined)
		    .Field<&CustomsTuning::hullBps>("hullBps", kDefined)
		    .Field<&CustomsTuning::contrabandBps>("contrabandBps", kDefined)
		    .Field<&CustomsTuning::mostBps>("mostBps", kDefined)
		    .Field<&CustomsTuning::fineBps>("fineBps", kDefined)
		    .Field<&CustomsTuning::wantedMarkup>("wantedMarkup", kDefined);
		RegisterType<TuningDefinition>("Manifest.Tuning")
		    .Field<&TuningDefinition::economy>("economy", kDefined)
		    .Field<&TuningDefinition::needs>("needs", kDefined)
		    .Field<&TuningDefinition::optionalGoods>("optionalGoods", kDefined)
		    .Field<&TuningDefinition::condition>("condition", kDefined)
		    .Field<&TuningDefinition::classes>("classes", kDefined)
		    .Field<&TuningDefinition::happiness>("happiness", kDefined)
		    .Field<&TuningDefinition::overwork>("overwork", kDefined)
		    .Field<&TuningDefinition::power>("power", kDefined)
		    .Field<&TuningDefinition::compute>("compute", kDefined)
		    .Field<&TuningDefinition::production>("production", kDefined)
		    .Field<&TuningDefinition::lifeSupport>("lifeSupport", kDefined)
		    .Field<&TuningDefinition::fuel>("fuel", kDefined)
		    .Field<&TuningDefinition::autopilot>("autopilot", kDefined)
		    .Field<&TuningDefinition::company>("company", kDefined)
		    .Field<&TuningDefinition::licence>("licence", kDefined)
		    .Field<&TuningDefinition::healthFines>("healthFines", kDefined)
		    .Field<&TuningDefinition::fines>("fines", kDefined)
		    .Field<&TuningDefinition::gateFares>("gateFares", kDefined)
		    .Field<&TuningDefinition::damage>("damage", kDefined)
		    .Field<&TuningDefinition::rescue>("rescue", kDefined)
		    .Field<&TuningDefinition::social>("social", kDefined)
		    .Field<&TuningDefinition::customs>("customs", kDefined)
		    .Field<&TuningDefinition::passengers>("passengers", kDefined)
		    .Field<&TuningDefinition::market>("market", kDefined)
		    .Field<&TuningDefinition::charges>("charges", kDefined)
		    .Field<&TuningDefinition::credit>("credit", kDefined)
		    .Field<&TuningDefinition::bookings>("bookings", kDefined)
		    .Field<&TuningDefinition::raids>("raids", kDefined)
		    .Field<&TuningDefinition::insurance>("insurance", kDefined)
		    .Field<&TuningDefinition::ports>("ports", kDefined)
		    .Field<&TuningDefinition::stations>("stations", kDefined)
		    .Field<&TuningDefinition::brokers>("brokers", kDefined)
		    .Field<&TuningDefinition::concessions>("concessions", kDefined)
		    .Field<&TuningDefinition::extraction>("extraction", kDefined)
		    .Field<&TuningDefinition::haulage>("haulage", kDefined)
		    .Field<&TuningDefinition::colony>("colony", kDefined)
		    .Field<&TuningDefinition::expeditions>("expeditions", kDefined)
		    .Field<&TuningDefinition::frontier>("frontier", kDefined)
		    .Field<&TuningDefinition::moongates>("moongates", kDefined)
		    .Field<&TuningDefinition::procurement>("procurement", kDefined)
		    .Field<&TuningDefinition::projects>("projects", kDefined)
		    .Field<&TuningDefinition::ranks>("ranks", kDefined)
		    .Field<&TuningDefinition::remediation>("remediation", kDefined)
		    .Field<&TuningDefinition::recipes>("recipes", kDefined);
		RegisterType<CruiseModel>("Manifest.CruiseModel")
		    .Field<&CruiseModel::manned>("manned", kDefined)
		    .Field<&CruiseModel::unmanned>("unmanned", kDefined);
		RegisterType<OverrideDefinition>("Manifest.Override")
		    .Field<&OverrideDefinition::fineCredits>("fineCredits", kDefined)
		    .Field<&OverrideDefinition::health>("health", kDefined)
		    .Field<&OverrideDefinition::happiness>("happiness", kDefined);
		RegisterType<DriveDefinition>("Manifest.Drive")
		    .Field<&DriveDefinition::driveId>("driveId", kDefined)
		    .Field<&DriveDefinition::exhaustKms>("exhaustKms", kDefined)
		    .Field<&DriveDefinition::pelletItemId>("pelletItemId", kDefined)
		    .Field<&DriveDefinition::pelletMilligramsPerTonneKms>(
		        "pelletMilligramsPerTonneKms", kDefined)
		    .Field<&DriveDefinition::curveExponent>("curveExponent", kDefined)
		    .Field<&DriveDefinition::exclusionRadius>("exclusionRadius", kDefined)
		    .Field<&DriveDefinition::cruise>("cruise", kDefined)
		    .Field<&DriveDefinition::bodyExclusionRadius>("bodyExclusionRadius", kDefined)
		    .Field<&DriveDefinition::override>("override", kDefined);
		RegisterType<GameModeDefinition>("Manifest.GameMode")
		    .Field<&GameModeDefinition::ages>("ages", kDefined)
		    .Field<&GameModeDefinition::items>("items", kDefined)
		    .Field<&GameModeDefinition::skills>("skills", kDefined)
		    .Field<&GameModeDefinition::hulls>("hulls", kDefined)
		    .Field<&GameModeDefinition::drives>("drives", kDefined)
		    .Field<&GameModeDefinition::cruise>("cruise", kDefined);

		RegisterEnum<OrganisationKind>("Manifest.OrganisationKind")
		    .Value<OrganisationKind::Polity>("Polity")
		    .Value<OrganisationKind::Corporation>("Corporation")
		    .ExpectCount(kOrganisationKindCount);
		RegisterType<SystemDefinition>("Manifest.System")
		    .Field<&SystemDefinition::systemId>("systemId", kDefined)
		    .Field<&SystemDefinition::displayName>("displayName", kDefined)
		    .Field<&SystemDefinition::position>("position", kDefined);
		RegisterType<LaneDefinition>("Manifest.Lane")
		    .Field<&LaneDefinition::laneId>("laneId", kDefined)
		    .Field<&LaneDefinition::fromPlanetId>("fromPlanetId", kDefined)
		    .Field<&LaneDefinition::fromGate>("fromGate", kDefined)
		    .Field<&LaneDefinition::toPlanetId>("toPlanetId", kDefined)
		    .Field<&LaneDefinition::toGate>("toGate", kDefined)
		    .Field<&LaneDefinition::transitSeconds>("transitSeconds", kDefined);
		RegisterType<PlanetDefinition>("Manifest.Planet")
		    .Field<&PlanetDefinition::planetId>("planetId", kDefined)
		    .Field<&PlanetDefinition::systemId>("systemId", kDefined)
		    .Field<&PlanetDefinition::displayName>("displayName", kDefined)
		    .Field<&PlanetDefinition::gateOperatorId>("gateOperatorId", kDefined);
		RegisterType<CivilisationDefinition>("Manifest.Civilisation")
		    .Field<&CivilisationDefinition::civilisationId>("civilisationId", kDefined)
		    .Field<&CivilisationDefinition::displayName>("displayName", kDefined)
		    .Field<&CivilisationDefinition::ageId>("ageId", kDefined);
		RegisterType<OrganisationDefinition>("Manifest.Organisation")
		    .Field<&OrganisationDefinition::organisationId>("organisationId", kDefined)
		    .Field<&OrganisationDefinition::kind>("kind", kDefined)
		    .Field<&OrganisationDefinition::displayName>("displayName", kDefined)
		    .Field<&OrganisationDefinition::bans>("bans", kDefined);
		RegisterType<FacilityDefinition>("Manifest.Facility")
		    .Field<&FacilityDefinition::facilityId>("facilityId", kDefined)
		    .Field<&FacilityDefinition::kind>("kind", kDefined)
		    .Field<&FacilityDefinition::operational>("operational", kDefined);
		RegisterType<ProjectSelection>("Manifest.ProjectSelection")
		    .Field<&ProjectSelection::projectId>("projectId", kDefined);
		RegisterType<RegionDefinition>("Manifest.Region")
		    .Field<&RegionDefinition::regionId>("regionId", kDefined)
		    .Field<&RegionDefinition::planetId>("planetId", kDefined)
		    .Field<&RegionDefinition::kind>("kind", kDefined)
		    .Field<&RegionDefinition::civilisationId>("civilisationId", kDefined)
		    .Field<&RegionDefinition::governorId>("governorId", kDefined)
		    .Field<&RegionDefinition::population>("population", kDefined)
		    .Field<&RegionDefinition::householdFunds>("householdFunds", kDefined)
		    .Field<&RegionDefinition::publicFunds>("publicFunds", kDefined)
		    .Field<&RegionDefinition::employerFunds>("employerFunds", kDefined)
		    .Field<&RegionDefinition::health>("health", kDefined)
		    .Field<&RegionDefinition::happiness>("happiness", kDefined)
		    .Field<&RegionDefinition::skills>("skills", kDefined)
		    .Field<&RegionDefinition::facilities>("facilities", kDefined)
		    .Field<&RegionDefinition::projects>("projects", kDefined)
		    .Field<&RegionDefinition::corruption>("corruption", kDefined)
		    .Field<&RegionDefinition::frontier>("frontier", kDefined)
		    .Field<&RegionDefinition::deposits>("deposits", kDefined);
		RegisterType<RegionSelection>("Manifest.RegionSelection")
		    .Field<&RegionSelection::regionId>("regionId", kDefined);
		RegisterType<VenueDefinition>("Manifest.Venue")
		    .Field<&VenueDefinition::venueId>("venueId", kDefined)
		    .Field<&VenueDefinition::systemId>("systemId", kDefined)
		    .Field<&VenueDefinition::planetId>("planetId", kDefined)
		    .Field<&VenueDefinition::operatorId>("operatorId", kDefined)
		    .Field<&VenueDefinition::site>("site", kDefined)
		    .Field<&VenueDefinition::isPublic>("public", kDefined)
		    .Field<&VenueDefinition::operational>("operational", kDefined)
		    .Field<&VenueDefinition::layout>("layout", kDefined)
		    .Field<&VenueDefinition::lifeSupportCapacity>("lifeSupportCapacity", kDefined)
		    .Field<&VenueDefinition::haulersPerGood>("haulersPerGood", kDefined)
		    .Field<&VenueDefinition::upgrades>("upgrades", kDefined)
		    .Field<&VenueDefinition::regions>("regions", kDefined)
		    .Field<&VenueDefinition::market>("market", kDefined);
		RegisterType<GrantDefinition>("Manifest.Grant")
		    .Field<&GrantDefinition::grantId>("grantId", kDefined)
		    .Field<&GrantDefinition::hullId>("hullId", kDefined)
		    .Field<&GrantDefinition::venueId>("venueId", kDefined)
		    .Field<&GrantDefinition::price>("price", kDefined);
		RegisterType<TraderDefinition>("Manifest.Trader")
		    .Field<&TraderDefinition::principalId>("principalId", kDefined)
		    .Field<&TraderDefinition::displayName>("displayName", kDefined)
		    .Field<&TraderDefinition::companyName>("companyName", kDefined);
		RegisterType<VenueSelection>("Manifest.VenueSelection")
		    .Field<&VenueSelection::venueId>("venueId", kDefined);
		RegisterType<OpenShare>("Manifest.OpenShare")
		    .Field<&OpenShare::least>("least", kDefined)
		    .Field<&OpenShare::most>("most", kDefined);
		RegisterType<ScenarioDefinition>("Manifest.Scenario")
		    .Field<&ScenarioDefinition::gameMode>("gameMode", kDefined)
		    .Field<&ScenarioDefinition::starterHull>("starterHull", kDefined)
		    .Field<&ScenarioDefinition::starterVenue>("starterVenue", kDefined)
		    .Field<&ScenarioDefinition::starterVenues>("starterVenues", kDefined)
		    .Field<&ScenarioDefinition::items>("items", kDefined)
		    .Field<&ScenarioDefinition::systems>("systems", kDefined)
		    .Field<&ScenarioDefinition::planets>("planets", kDefined)
		    .Field<&ScenarioDefinition::lanes>("lanes", kDefined)
		    .Field<&ScenarioDefinition::tollPerLightYear>("tollPerLightYear", kDefined)
		    .Field<&ScenarioDefinition::moongateSecondsPerAu>("moongateSecondsPerAu", kDefined)
		    .Field<&ScenarioDefinition::moongateTollPerAu>("moongateTollPerAu", kDefined)
		    .Field<&ScenarioDefinition::raids>("raids", kDefined)
		    .Field<&ScenarioDefinition::passengers>("passengers", kDefined)
		    .Field<&ScenarioDefinition::lending>("lending", kDefined)
		    .Field<&ScenarioDefinition::brokerTreasury>("brokerTreasury", kDefined)
		    .Field<&ScenarioDefinition::openShare>("openShare", kDefined)
		    .Field<&ScenarioDefinition::civilisations>("civilisations", kDefined)
		    .Field<&ScenarioDefinition::organisations>("organisations", kDefined)
		    .Field<&ScenarioDefinition::regions>("regions", kDefined)
		    .Field<&ScenarioDefinition::venues>("venues", kDefined)
		    .Field<&ScenarioDefinition::traders>("traders", kDefined)
		    .Field<&ScenarioDefinition::grants>("grants", kDefined);
		return true;
	}();
	(void)registered;
}


std::span<const DefinitionType> DefinitionTypes()
{
	// Built after registration, since a meta_type is resolved from it.
	static const std::vector<DefinitionType> types = []
	{
		RegisterTypes();
		return std::vector<DefinitionType>{
		    {YamlMigrations{"Manifest.Age", kVersion1}, "defs/ages", entt::resolve<Core::AgeNode>(),
		     &IdOf<Core::AgeNode, &Core::AgeNode::ageId>},
		    {YamlMigrations{"Manifest.Category", kVersion1}, "defs/categories",
		     entt::resolve<Core::CategoryNode>(),
		     &IdOf<Core::CategoryNode, &Core::CategoryNode::categoryId>},
		    {YamlMigrations{"Manifest.Item", kVersion1}, "defs/items", entt::resolve<Core::ItemNode>(),
		     &IdOf<Core::ItemNode, &Core::ItemNode::itemId>},
		    {YamlMigrations{"Manifest.Skill", kVersion1}, "defs/skills",
		     entt::resolve<Core::SkillNode>(), &IdOf<Core::SkillNode, &Core::SkillNode::skillId>},
		    {YamlMigrations{"Manifest.Hull", kVersion1}, "defs/hulls", entt::resolve<ShipClassSpec>(),
		     &IdOf<ShipClassSpec, &ShipClassSpec::hullId>},
		    {YamlMigrations{"Manifest.OxygenTank", kVersion1}, "defs/oxygen-tanks",
		     entt::resolve<OxygenTankDefinition>(),
		     &IdOf<OxygenTankDefinition, &OxygenTankDefinition::tankId>},
		    {YamlMigrations{"Manifest.Drive", kVersion1}, "defs/drive-classes",
		     entt::resolve<DriveDefinition>(), &IdOf<DriveDefinition, &DriveDefinition::driveId>},
		    {YamlMigrations{"Manifest.Offer", kVersion1}, "defs/offers",
		     entt::resolve<OfferDefinition>(), &IdOf<OfferDefinition, &OfferDefinition::offerId>},
		    {Jettison::Dock::BerthClassMigrations(), "defs/pads",
		     entt::resolve<Jettison::Dock::BerthClassDefinition>(), nullptr},
		    {Jettison::Dock::VehicleMigrations(), "defs/dock-hulls",
		     entt::resolve<Jettison::Dock::VehicleDefinition>(), nullptr},
		    {YamlMigrations{"Physics.PartsDefinition", {Jettison::Physics::kPartsVersion}},
		     Jettison::Physics::kPartsDirectory, entt::resolve<Jettison::Physics::PartsDefinition>(),
		     nullptr},
		    {Jettison::Dock::PlatformMigrations(), "defs/stations",
		     entt::resolve<Jettison::Dock::PlatformLayout>(), nullptr},
		    {YamlMigrations{"Space.CruiseDrive", kVersion1}, "defs/drives",
		     entt::resolve<Manifest::Space::CruiseDrive>(), nullptr},
		    {YamlMigrations{"Space.StarSystem", {Manifest::Space::kStarSystemFormatVersion}},
		     "defs/systems", entt::resolve<Manifest::Space::StarSystem>(), nullptr},
		    {YamlMigrations{"Manifest.NamePool", kVersion1}, "defs/name-pools",
		     entt::resolve<NamePoolDefinition>(), &IdOf<NamePoolDefinition, &NamePoolDefinition::pool>},
		    {YamlMigrations{"Manifest.GameMode", kVersion1}, "defs/game-modes",
		     entt::resolve<GameModeDefinition>(), nullptr},
		    {YamlMigrations{"Manifest.Tuning", kVersion1}, "defs/tuning",
		     entt::resolve<TuningDefinition>(), nullptr},
		    {YamlMigrations{"Manifest.Scenario", kVersion1}, "defs/scenarios",
		     entt::resolve<ScenarioDefinition>(), nullptr},
		};
	}();
	return types;
}


std::string RegistryName(std::string_view id)
{
	std::string name;
	name.reserve(id.size() + 4);
	for (std::size_t index = 0; index < id.size(); ++index)
	{
		const char character = id[index];
		if (index > 0 && IsUpper(character))
		{
			const char previous = id[index - 1];
			const bool runEnds = IsUpper(previous) && index + 1 < id.size() && IsLower(id[index + 1]);
			if (IsLowerOrDigit(previous) || runEnds)
				name += '-';
		}
		name += IsUpper(character) ? static_cast<char>(character - 'A' + 'a') : character;
	}
	return name;
}


void LoadDefinitions(Jettison::Sim::DefinitionRegistry &registry, std::span<const DefinitionType> types)
{
	RegisterTypes();
	for (const DefinitionType &definition : types)
	{
		registry.Load(definition.type, definition.directory, definition.migrations);
		if (definition.id == nullptr)
			continue;
		for (const std::string &name : registry.Names(definition.type))
		{
			const std::string_view id = definition.id(*registry.Find(definition.type, name));
			if (RegistryName(id) != name)
				throw Jettison::Serialise::FormatError{std::format(
				    "Definitions: {}/{}.yaml holds {} '{}', whose file would be {}.yaml",
				    definition.directory, name, definition.migrations.Format(), id, RegistryName(id))};
		}
	}
}
} // namespace Manifest::Content
