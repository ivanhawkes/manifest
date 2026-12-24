#include "TestHelpers.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <format>
#include <iostream>
#include <map>
#include <numeric>
#include <ranges>
#include <regex>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include <jettison/vfs/FileSystem.h>
#include <jettison/vfs/Mount.h>

#include <manifest/client/SkillTree.h>
#include <manifest/config/NamePools.h>
#include <manifest/config/SimulationConfig.h>
#include <manifest/content/Content.h>
#include <manifest/progression/ProgressionManager.h>
#include <manifest/sim/Simulation.h>
#include <manifest/types/Pricing.h>


namespace
{
// The staged package, passed by CMake.
std::string contentSource;


std::vector<std::string> Ids(const Manifest::Core::Items &items)
{
	std::vector<std::string> ids;

	for (const auto &item : items)
	{
		ids.push_back(item.itemId);
	}

	return ids;
}


bool HasDuplicates(const std::vector<std::string> &values)
{
	std::vector<std::string> sorted = values;
	std::sort(sorted.begin(), sorted.end());

	return std::adjacent_find(sorted.begin(), sorted.end()) != sorted.end();
}


// The tree a node belongs to. A node id runs namespace marker, tree and node: the
// yard drydock is SkillYardDrydock, the gate of the Space Colonisation Age is
// AgeSpaceColonisation, so the tree is the run after the marker, up to its own first
// capital.
std::string TreeLabel(const std::string &nodeId)
{
	const std::size_t markerEnd = nodeId.find_first_of("A-Z");

	if (markerEnd == std::string::npos)
	{
		return nodeId;
	}

	std::string marker = nodeId.substr(0, markerEnd);
	const std::string rest = nodeId.substr(markerEnd);

	if (marker != "Skill" && marker != "Age")
	{
		return marker;
	}

	const std::size_t treeEnd = rest.find_first_of("A-Z");

	return treeEnd == std::string::npos ? rest : rest.substr(0, treeEnd);
}


// The content set of a game mode, loaded once.
const Manifest::Content::ContentSet &Load(const std::string &mode)
{
	static std::map<std::string, Manifest::Content::ContentSet> loaded;
	if (!loaded.contains(mode))
	{
		const Jettison::Vfs::Mount source{"manifest", contentSource};
		loaded.emplace(mode, Manifest::Content::LoadContent({&source, 1}, mode));
	}
	return loaded.at(mode);
}


Manifest::Core::Ages LoadAges()
{
	return Load("manifest").ages;
}


Manifest::Core::Categories LoadCategories()
{
	return Load("manifest").categories;
}


Manifest::Core::GameModeNode LoadGameMode(const std::string &mode)
{
	return Load(mode).gameMode;
}
} // namespace


TEST_CASE("ages_load_from_the_generated_document")
{
	const Manifest::Core::Ages ages = LoadAges();

	// A merge that quietly truncates is the failure mode of the pipeline: the external
	// tool is yq, and an upstream change to how it folds the stream of source files, or a
	// file dropped from the list it reads, can leave a whole section out. A truncated game
	// must not be allowed to pass as a small one, so the scale of the shipped data is
	// asserted here.
	CHECK(ages.size() >= 12);

	std::vector<std::string> ids;
	for (const auto &age : ages)
	{
		CHECK(!age.ageId.empty());
		CHECK(!age.displayName.empty());
		ids.push_back(age.ageId);
	}

	CHECK(!HasDuplicates(ids));
}


TEST_CASE("categories_load_from_the_generated_document")
{
	const Manifest::Core::Categories categories = LoadCategories();

	CHECK(categories.size() >= 40);

	std::vector<std::string> ids;
	for (const auto &category : categories)
	{
		CHECK(!category.categoryId.empty());
		CHECK(!category.displayName.empty());
		CHECK(!category.type.empty());
		CHECK(!category.description.empty());
		ids.push_back(category.categoryId);
	}

	CHECK(!HasDuplicates(ids));
}


TEST_CASE("every_item_in_the_full_game_mode_has_a_price")
{
	const Manifest::Core::GameModeNode manifest = LoadGameMode("manifest");

	CHECK(manifest.items.size() >= 80);

	CHECK(!HasDuplicates(Ids(manifest.items)));

	for (const auto &item : manifest.items)
	{
		CHECK(!item.itemId.empty());
		CHECK(!item.displayName.empty());
		CHECK(item.unitType.has_value());

		// A price the trade model cannot parse is worse than a load failure, because the
		// good is silently priced at nothing. A zero price is a free good in the data, so
		// the field has to be a number: it does not have to be positive.
		static const std::regex numberPattern(R"( *[0-9]+(\.[0-9]+)? *)");
		CHECK(std::regex_match(item.basePrice, numberPattern));
		const auto price = Manifest::Core::Decimal::TryParse(item.basePrice);
		REQUIRE(price.has_value());
		CHECK(Manifest::Core::BasePrice(item.basePrice) == *price);
		CHECK(*price >= 0);
	}
}


// C04's goods (docs/history/stage-2-content-plan.md): the four food grains beside their seeds, the
// household's medical supplies beside the specialised medicines, LPG, and the life-support consumables
// in their own category.
TEST_CASE("the_household_and_life_support_goods_are_distinct_manifest_mode_items")
{
	using Manifest::Core::TradeUnit;
	const Manifest::Core::GameModeNode manifest = LoadGameMode("manifest");
	const auto find = [&](const std::string &itemId) -> const Manifest::Core::ItemNode *
	{
		const auto found = std::ranges::find(manifest.items, itemId, &Manifest::Core::ItemNode::itemId);
		return found == manifest.items.end() ? nullptr : &*found;
	};

	for (const char *grain : {"ItemWheat", "ItemBarley", "ItemOats", "ItemRice"})
	{
		CAPTURE(grain);
		const Manifest::Core::ItemNode *pGrain = find(grain);
		REQUIRE(pGrain != nullptr);
		CHECK(pGrain->categoryId == "CategoryConsumables");
		CHECK(pGrain->unitType == TradeUnit::Tonne);
	}

	// The seeds keep their own prices, both by the tonne: a food grain is not a renamed seed.
	for (const char *seed : {"ItemWheatSeeds", "ItemBarleySeeds", "ItemOatSeeds", "ItemRiceSeeds"})
	{
		CAPTURE(seed);
		const Manifest::Core::ItemNode *pSeed = find(seed);
		REQUIRE(pSeed != nullptr);
		CHECK(pSeed->categoryId == "CategorySeeds");
		CHECK(pSeed->unitType == TradeUnit::Tonne);
	}

	const struct
	{
		const char *itemId;
		const char *categoryId;
		TradeUnit unit;
	} goods[] = {
	    {"ItemBasicMedicalSupplies", "CategoryMedicalEquipment", TradeUnit::Kilogram},
	    {"ItemAntibiotics", "CategoryMedicine", TradeUnit::Kilogram},
	    {"ItemLPG", "CategoryFuels", TradeUnit::Tonne},
	    {"ItemReactionMass", "CategoryFuels", TradeUnit::Kilogram},
	    {"ItemFusionPellets", "CategoryFuels", TradeUnit::Kilogram},
	    {"ItemDeuteriumPellets", "CategoryFuels", TradeUnit::Kilogram},
	    {"ItemOxygen", "CategoryLifeSupport", TradeUnit::Kilogram},
	    {"ItemCarbonScrubberCartridge", "CategoryLifeSupport", TradeUnit::Unit},
	    {"ItemDrinkingWater", "CategoryWater", TradeUnit::Kilolitre},
	};
	for (const auto &good : goods)
	{
		CAPTURE(good.itemId);
		const Manifest::Core::ItemNode *pGood = find(good.itemId);
		REQUIRE(pGood != nullptr);
		CHECK(pGood->categoryId == good.categoryId);
		CHECK(pGood->unitType == good.unit);
	}

	// A cartridge is counted by piece, so its packed count fixes its mass: 41 kg, 16 to the cube.
	const Manifest::Core::ItemNode &cartridge = *find("ItemCarbonScrubberCartridge");
	const double cubeMass = cartridge.density * 1000.0 * cartridge.packFactor;
	CHECK(cubeMass / cartridge.unitsPerCubicMetre == doctest::Approx(41.0).epsilon(0.01));

	// The drives' fuels (D-108), by the kilogram, of the Space Age: reaction mass, water ice at 1,000
	// kg to the cubic metre packed at 0.9, 112.5 kg a tote; the torch's pellets and the hauler's
	// deuterium 100 kg to the cube, 12.5 a tote.
	for (const auto &[itemId, tote, price] :
	     {std::tuple{"ItemReactionMass", 112.5, "0.25"},
	      {"ItemFusionPellets", 12.5, "1200"},
	      {"ItemDeuteriumPellets", 12.5, "60"}})
	{
		CAPTURE(itemId);
		const Manifest::Core::ItemNode &fuel = *find(itemId);
		CHECK(fuel.density * 1000.0 * fuel.packFactor == doctest::Approx(fuel.unitsPerCubicMetre));
		CHECK(fuel.unitsPerCubicMetre / 8.0 == doctest::Approx(tote));
		CHECK(fuel.ageId == "AgeSpace");
		CHECK(fuel.basePrice == price);
	}
}


// C04's hulls (D-059): the long-haul trader moved to data unchanged, and the two small hulls
// with only their selected values, the rest left unset.
TEST_CASE("the_hulls_carry_their_selected_values_and_leave_the_rest_unset")
{
	using Manifest::Content::ShipClassSpec;
	using Manifest::Core::EffectStat;
	const std::vector<ShipClassSpec> &hulls = Load("manifest").hulls;
	const auto find = [&](const std::string &hullId) -> const ShipClassSpec &
	{
		const auto found = std::ranges::find(hulls, hullId, &ShipClassSpec::hullId);
		REQUIRE(found != hulls.end());
		return *found;
	};

	const ShipClassSpec &trader = find("HullTraderLongHaul");
	CHECK(trader.baseStats.size() == 25);
	CHECK(trader.baseStats.at(EffectStat::CargoVolume) == 7200.0);
	CHECK(trader.baseStats.at(EffectStat::TraderComputer) == 1.5);
	CHECK(trader.fitableEffects.size() == 25);
	CHECK(trader.occupants == 6);
	CHECK(trader.oxygenTanks == std::vector<double>{200.0, 200.0});
	CHECK_FALSE(trader.mass.has_value());

	const ShipClassSpec &starter = find("HullLoneTraderStarter");
	CHECK(
	    starter.baseStats == std::map<EffectStat, double>{
	                             {EffectStat::CargoVolume, 160.0}, {EffectStat::FuelCapacity, 4.0}});
	CHECK(starter.occupants == 1);
	CHECK(starter.oxygenTanks == std::vector<double>{10.0, 10.0, 10.0});
	CHECK(starter.scrubberCartridges == 1);
	CHECK(starter.pelletMagazine == 12.5);
	CHECK(
	    starter.fitableEffects ==
	    std::vector<std::string>{"CargoHolds", "FuelBunkers", "LifeSupport", "AlgaeRecycler"});
	CHECK(starter.mass == 20000.0);

	const ShipClassSpec &freighter = find("HullFreighterMedium");
	CHECK(
	    freighter.baseStats ==
	    std::map<EffectStat, double>{
	        {EffectStat::CargoVolume, 4000.0}, {EffectStat::FuelCapacity, 400.0}});
	CHECK(freighter.occupants == 4);
	CHECK(freighter.oxygenTanks == std::vector<double>{200.0, 200.0});
	CHECK(freighter.pelletMagazine == 100.0);
	CHECK(freighter.mass == 2.5e6);
	CHECK(freighter.driveId == "DriveHaulerFusion");
	CHECK(starter.driveId == "DriveTorch");

	// The hauler's rates are the plan's (D-108): 3% of light speed, 0.111 kg of reaction mass and
	// 40 mg of deuterium a tonne-km/s, 0.3 g sustained and 0.6 g for 6 hours, 1,000 km from a station.
	const Manifest::Content::DriveDefinition &hauler =
	    Load("manifest").driveClasses.at("DriveHaulerFusion");
	CHECK(1000.0 / hauler.exhaustKms.value_or(0.0) == doctest::Approx(0.111).epsilon(0.002));
	CHECK(hauler.pelletMilligramsPerTonneKms == 40.0);
	CHECK(hauler.exclusionRadius == 1.0e6);
	REQUIRE(hauler.cruise.has_value());
	CHECK(hauler.cruise->manned == hauler.cruise->unmanned);
	CHECK(hauler.cruise->manned.sustainedAcceleration == doctest::Approx(0.3 * 9.80665));
	CHECK(hauler.cruise->manned.boostAcceleration == doctest::Approx(0.6 * 9.80665));
	CHECK(hauler.cruise->manned.boostSeconds == 21600.0f);

	const ShipClassSpec &compact = find("HullCompactSingle");
	CHECK(
	    compact.baseStats ==
	    std::map<EffectStat, double>{{EffectStat::CargoVolume, 32.0}, {EffectStat::FuelCapacity, 1.5}});
	CHECK(compact.occupants == 1);
	CHECK(compact.oxygenTanks == std::vector<double>{200.0, 200.0});
	CHECK(compact.mass == 8000.0);
	CHECK(compact.pelletMagazine == 12.5);

	// Its scrubber's four months are its endurance, its oxygen lasting longer; and nothing it takes
	// adds to its hold (D-044).
	const auto &lifeSupport = Load("manifest").tuning.lifeSupport;
	REQUIRE(compact.oxygenBank.has_value());
	CHECK(
	    compact.oxygenBank->endurance ==
	    compact.scrubberCartridges.value_or(0) * lifeSupport.cartridgeOccupantDays);
	CHECK(400.0 / lifeSupport.oxygenKilogramsPerOccupantDay > compact.oxygenBank->endurance);
	CHECK(
	    compact.fitableEffects ==
	    std::vector<std::string>{"FuelBunkers", "LifeSupport", "AlgaeRecycler"});
}


// What a dry dock sells (D-208): the hulls of the mode with a price, the cheapest first, every hull no
// drive or crew is selected for left out.
TEST_CASE("the_hulls_for_sale_are_the_modes_with_a_price")
{
	const Manifest::Content::ContentSet &content = Load("manifest");
	CHECK(
	    content.hullsForSale ==
	    std::vector<std::string>{
	        "HullCompactSingle", "HullLoneTraderStarter", "HullFreighterMedium", "HullPulseCarrier"});
	CHECK(Manifest::Content::FindHull(content, "HullLoneTraderStarter")->price == 60'000);
	CHECK(Manifest::Content::FindHull(content, "HullFreighterMedium")->price == 400'000);
	CHECK(Manifest::Content::FindHull(content, "HullPulseCarrier")->price == 6'000'000);
	CHECK(Manifest::Content::FindHull(content, "HullCompactSingle")->price == 35'000);
	CHECK(content.tuning.company.startingCredits < 35'000);
	CHECK(
	    Load("astralis").hullsForSale ==
	    std::vector<std::string>{"HullCompactSingle", "HullLoneTraderStarter"});
}


// Every hull's oxygen bank by L07's rule: standard tanks for its occupants' endurance, never fewer than
// two, the starter's of its own cylinders; a larger bank for a larger crew.
TEST_CASE("each_hulls_oxygen_bank_is_its_crews_endurance_in_tanks")
{
	const Manifest::Content::ContentSet &content = Load("manifest");
	const double rate = content.tuning.lifeSupport.oxygenKilogramsPerOccupantDay;
	std::map<std::string, std::pair<std::string, std::size_t>> banks;
	for (const Manifest::Content::ShipClassSpec &hull : content.hulls)
	{
		CAPTURE(hull.hullId);
		CHECK(hull.oxygenBank.has_value() == hull.oxygenTanks.has_value());
		if (!hull.oxygenBank)
			continue;
		const double tank = hull.oxygenBank->tankId == "TankOxygenStandard" ? 200.0 : 10.0;
		const double needed = hull.occupants.value_or(0) * hull.oxygenBank->endurance * rate;
		REQUIRE(hull.oxygenTanks.has_value());
		CHECK(
		    hull.oxygenTanks->size() ==
		    std::max<std::size_t>(2, static_cast<std::size_t>(std::ceil(needed / tank))));
		for (const double capacity : *hull.oxygenTanks)
			CHECK(capacity == tank);
		CHECK(static_cast<double>(hull.oxygenTanks->size()) * tank >= needed);
		banks.emplace(hull.hullId, std::pair{hull.oxygenBank->tankId, hull.oxygenTanks->size()});
	}
	CHECK(
	    banks == std::map<std::string, std::pair<std::string, std::size_t>>{
	                 {"HullCompactSingle", {"TankOxygenStandard", 2}},
	                 {"HullFreighterMedium", {"TankOxygenStandard", 2}},
	                 {"HullLoneTraderStarter", {"TankOxygenCylinder", 3}},
	                 {"HullPulseCarrier", {"TankOxygenStandard", 6}},
	                 {"HullTraderLongHaul", {"TankOxygenStandard", 2}}});
}


// T4's balance inputs against the plans' own worked examples (docs/economy.md, "Tuning";
// docs/governance.md, "A tender's life"): the data carries the numbers, the prose the arithmetic.
TEST_CASE("the_balance_tuning_reproduces_the_plans_worked_examples")
{
	using Manifest::Core::TradeUnit;
	const Manifest::Content::TuningDefinition &tuning = Load("manifest").tuning;
	const double intervalsPerDay = 86400.0 / tuning.economy.intervalSeconds;
	CHECK(intervalsPerDay == 1440.0);

	// A 100-credit wage payment: 90 to households, 10 to the treasury, as every region starts, within
	// a governor's bounds of none to half.
	CHECK(100 * tuning.economy.wageTax.initialBps / 10'000 == 10);
	CHECK(tuning.economy.wageTax.minBps == 0);
	CHECK(tuning.economy.wageTax.maxBps == 5000);

	REQUIRE(tuning.needs.size() == 5);
	const auto need = [&](const std::string &needId) -> const Manifest::Content::NeedDefinition &
	{
		const auto found =
		    std::ranges::find(tuning.needs, needId, &Manifest::Content::NeedDefinition::needId);
		REQUIRE(found != tuning.needs.end());
		return *found;
	};
	const auto daily = [](const Manifest::Content::NeedDefinition &need, double people)
	{ return need.perThousandPerDay * people / 1000.0; };
	const auto &food = need("NeedStapleFood");
	CHECK(daily(food, 25000.0) == doctest::Approx(12.5));
	CHECK(daily(food, 25000.0) / intervalsPerDay == doctest::Approx(0.00868056).epsilon(1e-5));
	CHECK(food.unit == TradeUnit::Tonne);
	CHECK(food.items.size() == 8);

	// 75,000 litres, in kilolitres.
	const auto &water = need("NeedDrinkingWater");
	CHECK(daily(water, 25000.0) * 1000.0 == doctest::Approx(75000.0));
	CHECK(water.unit == TradeUnit::Kilolitre);
	REQUIRE(water.items.size() == 1);
	CHECK(water.items[0].itemId == "ItemDrinkingWater");
	const auto &medical = need("NeedBasicMedicalSupplies");
	CHECK(daily(medical, 25000.0) == doctest::Approx(125.0));

	// 50 g of salt a head a day, and a bar of soap a month.
	const auto &salt = need("NeedSalt");
	CHECK(daily(salt, 25000.0) == doctest::Approx(1.25));
	const auto &hygiene = need("NeedHygiene");
	CHECK(daily(hygiene, 25000.0) == doctest::Approx(750.0));
	for (const auto &each : tuning.needs)
	{
		CHECK(each.weight == (each.needId == "NeedHygiene" ? 0.5 : 1.0));

		// None of it takes 16 points of health, so none of any leaves 20 (D-141).
		CHECK(each.healthLost == 16.0);
	}

	// Everyday optional goods at up to 20% over their price, luxuries at 5% and half their demand.
	REQUIRE(tuning.optionalGoods.size() == 2);
	CHECK(tuning.optionalGoods[0].premium == doctest::Approx(0.2));
	CHECK(tuning.optionalGoods[0].demandShare == 1.0);
	CHECK(tuning.optionalGoods[1].premium == doctest::Approx(0.05));
	CHECK(tuning.optionalGoods[1].demandShare == 0.5);

	// Happiness moves twice as fast as health.
	const auto &condition = tuning.condition;
	CHECK(condition.happinessPerHour == doctest::Approx(2.0 * condition.healthPerHour));

	// The worst health takes 35% of a region's production, the worst happiness half.
	CHECK(condition.healthWorkFloor == doctest::Approx(0.65));
	CHECK(condition.happinessWorkFloor == doctest::Approx(0.5));

	// The starter's 30 kg of oxygen and one cartridge cover one occupant for 30 days each.
	CHECK(30.0 / tuning.lifeSupport.oxygenKilogramsPerOccupantDay == 30.0);
	CHECK(tuning.lifeSupport.cartridgeOccupantDays == 30.0);
	CHECK(tuning.concessions.termHours == 72.0);

	// A 10,000-credit offer locks a 1,000-credit bond.
	CHECK(10000.0 * tuning.procurement.performanceSecurityRate == doctest::Approx(1000.0));

	// The Bronze project takes 9 totes of copper and 1 of tin and 7 days' work, and each batch after
	// it 9 and 1 into 10 of bronze (D-101).
	const auto totes = [](const auto &counts)
	{
		std::vector<std::pair<std::string, std::uint64_t>> result;
		result.reserve(counts.size());
		for (const auto &entry : counts)
			result.emplace_back(entry.itemId, entry.totes);
		return result;
	};
	using Totes = std::vector<std::pair<std::string, std::uint64_t>>;
	REQUIRE(tuning.projects.size() == 99);

	// L85's public port: a company's port's goods, its operation run for a term of a month.
	const auto port =
	    std::ranges::find_if(tuning.projects, [](const auto &project) { return project.buildsPort; });
	REQUIRE(port != tuning.projects.end());
	CHECK(port->projectId == "ProjectPublicPort");
	CHECK(totes(port->inputs) == totes(tuning.ports.inputs));
	CHECK(tuning.ports.operation.termDays == 30);
	CHECK(tuning.projects[0].unlocksRecipe == "RecipeBronze");

	// D-110's guild, queued before Bronze where smelting is not known.
	CHECK(tuning.projects[1].projectId == "ProjectSmeltersGuild");
	CHECK(tuning.projects[1].teachesSkill == "SkillSmelting");
	CHECK(tuning.projects[1].inputs.size() == 1);
	CHECK(tuning.projects[1].workDays == 3);
	CHECK(tuning.projects[0].workDays == 7);
	CHECK(tuning.projects[0].priorityPremium == 0.5);

	// D-101's windows and bounds.
	const Manifest::Content::ProcurementTuning &procurement = tuning.procurement;
	CHECK(procurement.minBidDays == 1);
	CHECK(procurement.maxBidDays == 7);
	CHECK(procurement.minDeliveryDays == 1);
	CHECK(procurement.maxDeliveryDays == 60);
	CHECK(procurement.aiBidDays == 1);
	CHECK(procurement.aiDeliveryDays == 14);
	CHECK(procurement.maxOpenTenders == 16);
	CHECK(procurement.maxBids == 32);
	CHECK(procurement.keptClosed == 16);
	CHECK(procurement.untakenDays == 1);
	CHECK(totes(tuning.projects[0].inputs) == Totes{{"ItemCopper", 9}, {"ItemTin", 1}});
	REQUIRE(tuning.recipes.size() == 34);
	CHECK(totes(tuning.recipes[0].inputs) == Totes{{"ItemCopper", 9}, {"ItemTin", 1}});
	CHECK(totes(tuning.recipes[0].outputs) == Totes{{"ItemBronze", 10}});
}


TEST_CASE("every_item_carries_its_age_and_category_link")
{
	// Generation reads item.ageId to bound what a world can make and item.categoryId to
	// weight what it wants. The two links of an item are plain-text ids in the item file -
	// the ageId of an age in base/ages.yaml, the categoryId of a category in
	// trade-items/categories.yaml - and the merge carries them into the shipped document:
	// an item that lost them leaves every world a producer of every good, and a universe
	// with no shortages is a universe with no trade.
	const Manifest::Core::Ages ages = LoadAges();
	const Manifest::Core::Categories categories = LoadCategories();
	const Manifest::Core::GameModeNode manifest = LoadGameMode("manifest");

	std::vector<std::string> ageIds;
	for (const auto &age : ages)
	{
		ageIds.push_back(age.ageId);
	}

	std::vector<std::string> categoryIds;
	for (const auto &category : categories)
	{
		categoryIds.push_back(category.categoryId);
	}

	CHECK(manifest.items.size() >= 80);

	for (const auto &item : manifest.items)
	{
		CHECK(!item.ageId.empty());
		CHECK(!item.categoryId.empty());

		CHECK(std::find(ageIds.begin(), ageIds.end(), item.ageId) != ageIds.end());
		CHECK(std::find(categoryIds.begin(), categoryIds.end(), item.categoryId) != categoryIds.end());
	}
}


TEST_CASE("the_id_of_a_definition_names_the_kind_of_thing_it_is")
{
	// Every id is prefixed with the kind of thing it names: Age for an age, Category for
	// a category, Item for a good, Skill for a node of the tree. A reference in a
	// require, a game mode or the link of an item therefore says which table it points
	// into, and one word can name a craft and a shelf of goods at once without the two
	// tables colliding. The ages drop the old Age postfix for the prefix, so no id ends
	// with the word it starts with.
	const Manifest::Core::Ages ages = LoadAges();
	const Manifest::Core::Categories categories = LoadCategories();
	const Manifest::Core::GameModeNode manifest = LoadGameMode("manifest");

	std::vector<std::string> ageIds;
	for (const auto &age : ages)
	{
		CHECK(age.ageId.rfind("Age", 0) == 0);
		CHECK(age.ageId.rfind("Age") != age.ageId.size() - 3);
		ageIds.push_back(age.ageId);
	}

	std::vector<std::string> names = ageIds;

	std::vector<std::string> categoryIds;
	for (const auto &category : categories)
	{
		CHECK(category.categoryId.rfind("Category", 0) == 0);
		categoryIds.push_back(category.categoryId);
		names.push_back(category.categoryId);
	}

	const std::vector<std::string> itemIds = Ids(manifest.items);
	for (const std::string &itemId : itemIds)
	{
		CHECK(itemId.rfind("Item", 0) == 0);
		names.push_back(itemId);
	}

	std::vector<std::string> skillIds;
	for (const auto &skill : manifest.skills)
	{
		// The gate of an age carries the ageId of the age it opens, so the gate is the
		// one name the tree shares with another table, and it is shared by design.
		const bool isGate = std::find(ageIds.begin(), ageIds.end(), skill.skillId) != ageIds.end();

		CHECK((isGate ? skill.skillId.rfind("Age", 0) == 0 : skill.skillId.rfind("Skill", 0) == 0));
		skillIds.push_back(skill.skillId);

		if (!isGate)
		{
			names.push_back(skill.skillId);
		}
	}

	// One name, one kind of thing: the same word is never an age, a category, a good and
	// a node in turn, so a reference needs no lookup to say what it resolves to.
	CHECK(names.size() >= 200);
	CHECK(!HasDuplicates(names));

	// The words the data reuses across the tables are the test of the rule: one word
	// works a bench and stacks a pallet, and the two ids never meet.
	for (const std::string &word : {"Pharmaceuticals", "Polymers", "Textiles"})
	{
		CHECK(std::find(skillIds.begin(), skillIds.end(), "Skill" + word) != skillIds.end());
		CHECK(
		    std::find(categoryIds.begin(), categoryIds.end(), "Category" + word) != categoryIds.end());
	}

	for (const std::string &word : {"Electronics", "Machinery"})
	{
		CHECK(std::find(itemIds.begin(), itemIds.end(), "Item" + word) != itemIds.end());
		CHECK(
		    std::find(categoryIds.begin(), categoryIds.end(), "Category" + word) != categoryIds.end());
	}
}


TEST_CASE("nulls_in_the_skill_data_never_arrive_as_the_word_null")
{
	// yaml-cpp renders a null as the scalar text "null". If that ever reaches the
	// skill tree, every skill lands in an exclusive group named "null" and buying one
	// skill locks out all the others.
	const Manifest::Core::GameModeNode manifest = LoadGameMode("manifest");

	CHECK(manifest.skills.size() >= 85);

	for (const auto &skill : manifest.skills)
	{
		CHECK(skill.exclusiveGroupId != "null");
		CHECK(skill.exclusiveGroupId != "Null");
		CHECK(skill.exclusiveGroupId != "NULL");
		CHECK(skill.exclusiveGroupId != "~");

		CHECK(skill.targetEffectID != "null");
		CHECK(skill.targetEffectID != "~");

		CHECK(!skill.skillId.empty());
		CHECK(!skill.displayName.empty());

		// The depth is a property of the design, not of the loader: a skill with no
		// maxTiers defaults to one tier, which flattens every branch into a single
		// click. A merge that dropped the field would pass the graph checks and leave a
		// tree with nothing to research, so the depth is asserted here. The one-tier
		// nodes are the Tech gates: an age gate has one tier by design, so the check on
		// depth is a check on the Skill nodes, the crafts and the ship systems.
		if (skill.nodeType == Manifest::Core::NodeType::Tech)
		{
			CHECK_EQ(skill.maxTiers, 1);
		}
		else
		{
			CHECK(skill.maxTiers >= 3);
		}

		CHECK(skill.resourceCostPerTier >= 0);
	}
}


TEST_CASE("the_age_gates_are_the_ages")
{
	// Every age has one gate, the gate carries the age's own ageId as its skillId, and the gates
	// form the age ladder: each gate requires the gate of the age before it, and the
	// first gate in age order is the only one with nothing under it.
	const Manifest::Core::Ages ages = LoadAges();
	const Manifest::Core::GameModeNode manifest = LoadGameMode("manifest");

	std::map<std::string, Manifest::Core::SkillNode> gates;
	for (const auto &skill : manifest.skills)
	{
		if (skill.nodeType == Manifest::Core::NodeType::Tech)
		{
			gates[skill.skillId] = skill;
		}
	}

	CHECK_EQ(gates.size(), ages.size());

	int gatesWithNoPrerequisite = 0;
	for (const Manifest::Core::AgeNode &age : ages)
	{
		const auto gate = gates.find(age.ageId);
		CHECK(gate != gates.end());

		if (gate == gates.end())
		{
			continue;
		}

		CHECK_EQ(gate->second.maxTiers, 1);

		if (gate->second.requiredSkills.empty())
		{
			++gatesWithNoPrerequisite;
			continue;
		}

		// The gate sits on the gate of the age before it, one tier deep, so the ladder
		// of gates is the ladder of ages in the same order.
		CHECK_EQ(gate->second.requiredSkills.size(), std::size_t(1));
		CHECK_EQ(gate->second.requiredSkills[0].requiredTier, 1);
		CHECK(gates.find(gate->second.requiredSkills[0].nodeId) != gates.end());
	}

	CHECK_EQ(gatesWithNoPrerequisite, 1);
}


TEST_CASE("the_ship_systems_are_worth_the_trip")
{
	// The long-haul trader: three shield arcs, two gun arcs, two laser arcs, the drive
	// and the thrusters that spend it, the mast that sees, the holds, the bunkers, the
	// salvage rig and the air the crew breathes, the coating and the emissions that keep
	// the ship out of the return, and the crew, their repair skill and their spares. Every
	// one of them has three tiers, because a ship that has fitted a shield bank, a bigger
	// nozzle, a hotter bell, a snappier pair of jets, a wider dish, a deeper hold or a
	// better repair party can always fit more of it, and none of them is in an exclusive
	// group: a trader who can afford a forward and an aft screen fits both, and the tree
	// has to say so.
	const Manifest::Core::GameModeNode manifest = LoadGameMode("manifest");

	const std::vector<std::string> shipSystems = {
	    "SkillShipShieldsFront",     "SkillShipShieldsSide",        "SkillShipShieldsRear",
	    "SkillShipGunsFront",        "SkillShipGunsRear",           "SkillShipLasersFront",
	    "SkillShipLasersRear",       "SkillShipNavigationComputer", "SkillShipTraderAI",
	    "SkillShipEngineThrust",     "SkillShipManoeuvringJets",    "SkillShipAttitudeControl",
	    "SkillShipSensorLongRange",  "SkillShipSensorFireControl",  "SkillShipSensorCommercial",
	    "SkillShipCargoHolds",       "SkillShipFuelBunkers",        "SkillShipSalvageRig",
	    "SkillShipLifeSupport",      "SkillShipAlgaeRecycler",      "SkillShipStealthCoating",
	    "SkillShipEmissionsControl", "SkillShipCountermeasures",    "SkillShipCrewTraining",
	    "SkillShipDamageControl",    "SkillShipSparesLockers",
	};

	std::map<std::string, Manifest::Core::SkillNode> ship;
	for (const auto &skill : manifest.skills)
	{
		if (skill.skillId.rfind("SkillShip", 0) == 0)
		{
			ship[skill.skillId] = skill;
		}
	}

	CHECK_EQ(ship.size(), shipSystems.size());

	for (const std::string &systemId : shipSystems)
	{
		const auto system = ship.find(systemId);
		CHECK(system != ship.end());

		if (system == ship.end())
		{
			continue;
		}

		CHECK_EQ(system->second.maxTiers, 3);
		CHECK_EQ(system->second.nodeType, Manifest::Core::NodeType::Skill);
		CHECK(system->second.exclusiveGroupId.empty());
		CHECK(!system->second.targetEffectID.empty());
		CHECK(system->second.resourceCostPerTier >= 1);
	}
}


TEST_CASE("the_standing_trees_are_in_the_game")
{
	// The trees a civilisation stands: the yards that build and mend, the lanes that
	// keep a route open, the survey and the claims it stakes, the habitats and the
	// weather, the pirate arts, the law, the trade services and the demand side. Each
	// node is a tier-deep capability with an effect to drive, every prerequisite names a
	// node the tree has, and the links that cross trees - the refinery on the Smelting
	// craft, the biosphere on the Agriculture craft, the insurance on the tribunal - are
	// the point of the whole shape: a tree that stands alone is a list, not a tree.
	const Manifest::Core::GameModeNode manifest = LoadGameMode("manifest");

	const std::vector<std::string> standingTrees = {
	    "SkillYardDrydock",           "SkillYardOutfitting",     "SkillYardModularHulls",
	    "SkillYardRefitDocks",        "SkillLaneConvoy",         "SkillLaneEscortWing",
	    "SkillLaneRouteWard",         "SkillLaneWardenPatrol",   "SkillSurveyDeepRange",
	    "SkillClaimMining",           "SkillClaimRefinery",      "SkillClaimExclusive",
	    "SkillHabitatDomes",          "SkillHabitatClosedLoop",  "SkillTerraformAtmosphere",
	    "SkillTerraformBiosphere",    "SkillPirateRaiderHulls",  "SkillPirateBoardingParties",
	    "SkillPirateRansomExchange",  "SkillPirateSafeHarbours", "SkillLawAdmiraltyWarrant",
	    "SkillLawPiratePardon",       "SkillLawTribunal",        "SkillLawPirateStanding",
	    "SkillTradeDockingLicence",   "SkillTradeInsurance",     "SkillTradeFencingNetwork",
	    "SkillServicePublicMedicine", "SkillServiceEducation",   "SkillYardWarehousing",
	};

	std::map<std::string, Manifest::Core::SkillNode> nodes;
	for (const auto &skill : manifest.skills)
	{
		nodes[skill.skillId] = skill;
	}

	std::size_t crossTreeLinks = 0;

	for (const std::string &nodeId : standingTrees)
	{
		const auto node = nodes.find(nodeId);
		CHECK(node != nodes.end());

		if (node == nodes.end())
		{
			continue;
		}

		CHECK_EQ(node->second.maxTiers, 3);
		CHECK_EQ(node->second.nodeType, Manifest::Core::NodeType::Skill);
		CHECK(!node->second.targetEffectID.empty());
		CHECK(node->second.resourceCostPerTier >= 1);

		for (const auto &prerequisite : node->second.requiredSkills)
		{
			CHECK(nodes.find(prerequisite.nodeId) != nodes.end());

			if (nodes.find(prerequisite.nodeId) == nodes.end())
			{
				continue;
			}

			// A prerequisite outside the node's own tree is the link that makes the
			// shape a tree: the yard that needs the age gate, the claim that needs the
			// craft, the insurance that needs the bench.
			const std::string left = TreeLabel(nodeId);
			const std::string right = TreeLabel(prerequisite.nodeId);
			if (left != right)
			{
				++crossTreeLinks;
			}
		}
	}

	// The cross-tree links are the design, so the count is asserted and not admired:
	// a tree that stops linking is a set of lists, and the suite notices.
	CHECK(crossTreeLinks >= 8);
}


TEST_CASE("one_clean_choice_locks_the_rest_of_the_standing")
{
	// CleanStanding is the one exclusive group in the shipped data, and it is the
	// reason the mechanic exists: an admiralty warrant, a standing among the crews and
	// a fence are one reputation, spent three ways. Buy one and the other two are shut,
	// so the tree has to be built, bought from a pool, and read back.
	const Manifest::Core::GameModeNode manifest = LoadGameMode("manifest");

	const std::vector<std::string> members = {
	    "SkillLawAdmiraltyWarrant",
	    "SkillLawPirateStanding",
	    "SkillTradeFencingNetwork",
	};

	Manifest::Core::ProgressionManager progression;
	std::string errorMessage;
	CHECK(progression.Build(manifest.skills, errorMessage));

	for (const std::string &member : members)
	{
		const auto node = progression.GetRegistry().find(member);
		CHECK(node != progression.GetRegistry().end());

		if (node == progression.GetRegistry().end())
		{
			continue;
		}

		CHECK_EQ(node->second.exclusiveGroupId, std::string("CleanStanding"));

		// A member may never require a rival of its own group: the validator rejects
		// that shape, and the shipped tree has to survive the validator.
		for (const auto &prerequisite : node->second.requiredSkills)
		{
			const auto other = progression.GetRegistry().find(prerequisite.nodeId);
			CHECK(
			    (other == progression.GetRegistry().end() ||
			     other->second.exclusiveGroupId != std::string("CleanStanding")));
		}
	}

	progression.SetResources(30);

	CHECK_EQ(
	    progression.TryUpgrade("SkillLawAdmiraltyWarrant").result,
	    Manifest::Core::UpgradeResult::Success);
	CHECK(progression.IsGroupLocked("CleanStanding"));
	CHECK(progression.IsNodeLockedOut("SkillLawPirateStanding"));
	CHECK(progression.IsNodeLockedOut("SkillTradeFencingNetwork"));
	CHECK_EQ(
	    progression.TryUpgrade("SkillLawPirateStanding").result,
	    Manifest::Core::UpgradeResult::ExclusiveLock);

	// The warrant is the root the tribunal hangs off, and the tribunal is not in the
	// group: the choice shuts the rivals out, it does not pull the branch under them.
	CHECK(!progression.IsNodeLockedOut("SkillLawTribunal"));
	CHECK_EQ(progression.TryUpgrade("SkillLawTribunal").result, Manifest::Core::UpgradeResult::Success);
	CHECK(progression.GetCurrentTier("SkillLawTribunal") >= 1);
}


TEST_CASE("a_rival_choice_shuts_the_branches_that_need_the_other")
{
	// Insurance needs the tribunal, which needs the warrant, which the standing among the crews shuts.
	const Manifest::Core::GameModeNode manifest = LoadGameMode("manifest");
	Manifest::Core::ProgressionManager progression;
	std::string errorMessage;
	REQUIRE(progression.Build(manifest.skills, errorMessage));
	progression.SetResources(30);
	REQUIRE_EQ(
	    progression.TryUpgrade("SkillTradeDockingLicence").result,
	    Manifest::Core::UpgradeResult::Success);

	// Not bought yet, but within reach.
	CHECK_EQ(
	    progression.TryUpgrade("SkillTradeInsurance").result,
	    Manifest::Core::UpgradeResult::Prerequisites);
	CHECK(!progression.IsNodeLockedOut("SkillTradeInsurance"));

	REQUIRE_EQ(
	    progression.TryUpgrade("SkillLawPirateStanding").result,
	    Manifest::Core::UpgradeResult::Success);
	const Manifest::Core::UpgradeOutcome shut = progression.TryUpgrade("SkillTradeInsurance");
	CHECK_EQ(shut.result, Manifest::Core::UpgradeResult::ExclusiveLock);
	CHECK_EQ(
	    shut.reason,
	    "locked out: it needs 'SkillLawAdmiraltyWarrant', and its rival 'SkillLawPirateStanding' of "
	    "exclusive group 'CleanStanding' was chosen.");
	CHECK(
	    progression.Describe("SkillTradeInsurance").find("[locked out: it needs") != std::string::npos);
	CHECK(progression.IsNodeLockedOut("SkillLawTribunal"));
	CHECK(!progression.IsNodeLockedOut("SkillTradeDockingLicence"));
	CHECK(!progression.IsNodeLockedOut("SkillLawPirateStanding"));
}


TEST_CASE("the_skill_tree_is_a_valid_graph")
{
	const Manifest::Core::GameModeNode manifest = LoadGameMode("manifest");

	Manifest::Core::ProgressionManager progression;
	std::string errorMessage;

	// The whole tree must register and validate: known prerequisites, no cycles, no
	// tier above a prerequisite's reach, no branch locked out by its own rival.
	CHECK(progression.Build(manifest.skills, errorMessage));
	CHECK_EQ(progression.GetRegistry().size(), manifest.skills.size());

	// Tier capacity across the tree: every craft has to be worth researching, and the
	// total is what the player spends resources against. The age gates are one tier by
	// design, so the depth they add is not what the check is about.
	int tierCapacity = 0;
	int crafts = 0;
	int gates = 0;
	for (const auto &skill : manifest.skills)
	{
		const int tiers = progression.GetMaxTiers(skill.skillId);
		tierCapacity += tiers;

		if (skill.nodeType == Manifest::Core::NodeType::Tech)
		{
			++gates;
			continue;
		}

		++crafts;
	}

	CHECK(tierCapacity - gates >= 3 * crafts);

	// The scale, not just the ratio: the 17 crafts of skills.yaml, the 26 ship systems
	// and the 30 nodes of the yard, lane, survey, habitat, pirate, law, trade and service
	// trees, three tiers deep, above the 14 age gates. A merge that dropped a whole file
	// keeps the ratio and shortens the tree.
	CHECK(crafts >= 71);
	CHECK(gates >= 12);
	CHECK(tierCapacity >= 227);
}


TEST_CASE("every item of the tech trees' windows has its two pictures")
{
	// Every item the windows draw, taken from the trees they draw, and every kind of facility, a
	// project's or not.
	const Manifest::Content::ContentSet &content = Load("manifest");
	std::set<std::string> items;
	for (const Manifest::Client::SystemTree &tree :
	     {Manifest::Client::MakeShipTree(content), Manifest::Client::MakeStationTree(content)})
		for (const Manifest::Core::SkillNode *pSkill : tree.skills)
			items.insert(pSkill->skillId);
	for (const Manifest::Client::RegionItem &item :
	     Manifest::Client::MakeRegionTree(content, true).items)
		items.insert(item.id);
	for (std::size_t kind = 0; kind < Manifest::Content::kFacilityKindCount; ++kind)
		items.insert(
		    Manifest::Client::FacilityItem(static_cast<Manifest::Content::FacilityKind>(kind)));
	CHECK(items.contains("ProjectBronzeMetallurgy"));
	CHECK(items.contains("ProjectPublicPort"));
	REQUIRE(items.size() > Manifest::Content::kFacilityKindCount);

	// A PNG's signature and the start of its header: 96 by 96 pixels.
	constexpr std::string_view kStart{"\x89PNG\r\n\x1a\n\0\0\0\x0dIHDR\0\0\0\x60\0\0\0\x60", 24};
	Jettison::Vfs::FileSystem files;
	files.AddMount({"manifest", contentSource});
	for (const std::string &item : items)
		for (const std::string_view stage : {"start", "full"})
		{
			const std::string path = std::format("ui/manifest/icons/{}-{}.png", item, stage);
			CAPTURE(path);
			const auto picture = files.Read(path);
			REQUIRE(picture);
			CHECK(
			    std::ranges::equal(
			        *picture | std::views::take(kStart.size()), kStart, {}, {},
			        [](char expected) { return static_cast<std::byte>(expected); }));
		}
}


TEST_CASE("the_simple_game_mode_is_a_smaller_subset_of_the_full_one")
{
	const Manifest::Core::GameModeNode manifest = LoadGameMode("manifest");
	const Manifest::Core::GameModeNode astralis = LoadGameMode("astralis");

	CHECK(astralis.items.size() >= 12);
	CHECK(astralis.items.size() < manifest.items.size());
	CHECK(astralis.skills.size() >= 85);

	// The small game keeps the whole tree, so a quick match exercises the age gates and
	// the ship systems, not only the crafts.
	CHECK_EQ(astralis.skills.size(), manifest.skills.size());

	const std::vector<std::string> manifestIds = Ids(manifest.items);
	for (const std::string &id : Ids(astralis.items))
	{
		CHECK(std::find(manifestIds.begin(), manifestIds.end(), id) != manifestIds.end());
	}

	const std::vector<std::string> fullSkills = [&]()
	{
		std::vector<std::string> ids;
		for (const auto &skill : manifest.skills)
		{
			ids.push_back(skill.skillId);
		}

		return ids;
	}();

	for (const auto &skill : astralis.skills)
	{
		CHECK(std::find(fullSkills.begin(), fullSkills.end(), skill.skillId) != fullSkills.end());
	}
}


TEST_CASE("the name count is every pool's names")
{
	const Manifest::Core::UniverseNamePools pools{
	    {"latin", {"Aaron", "Bolivar", "Caius"}}, {"greek", {"Andreas", "Bessas"}}, {"norse", {}}};
	CHECK_EQ(Manifest::Core::NameCount(pools), std::size_t(5));
	CHECK_EQ(Manifest::Core::NameCount({}), std::size_t(0));
}


TEST_CASE("the_universe_names_load")
{
	const Manifest::Core::UniverseNamePools &pools = Load("manifest").names;
	CHECK(pools.size() > std::size_t(0));
	CHECK(Manifest::Core::NameCount(pools) > std::size_t(100));

	for (const auto &[pool, names] : pools)
	{
		CAPTURE(pool);
		CHECK(!names.empty());
	}
}


TEST_CASE("the_generated_data_drives_a_universe")
{
	// The end to end path the front-end uses: the staged package in, a trading
	// universe out.
	const Manifest::Core::Ages ages = LoadAges();
	const Manifest::Core::Categories categories = LoadCategories();
	const Manifest::Core::GameModeNode manifest = LoadGameMode("manifest");

	const Manifest::Core::UniverseNamePools &pools = Load("manifest").names;
	std::string errorMessage;

	Manifest::Core::GenerateOptions options;
	options.civilisationCount = 8;
	options.seed = 1;

	Manifest::Core::Simulation simulation;
	CHECK(simulation.Generate(ages, categories, manifest.items, pools, options, errorMessage));

	CHECK_EQ(simulation.GetCivilisations().size(), std::size_t(8));
	CHECK(simulation.AdvanceTick(errorMessage));
	CHECK_EQ(simulation.GetTick(), 1LL);

	const std::vector<Manifest::Core::TradeRoute> routes = simulation.PlanTrade(5);
	for (const auto &route : routes)
	{
		CHECK(route.profit > 0.0);
	}
}


TEST_CASE("the default sandbox keeps trading after its first tick")
{
	// A tick's trade moves credits from buyer to seller and loses none, so buyers can still pay well
	// after the first.
	Manifest::Core::Simulation simulation;
	std::string errorMessage;
	REQUIRE(simulation.Generate(
	    LoadAges(), LoadCategories(), LoadGameMode("manifest").items, Load("manifest").names, {},
	    errorMessage));
	const auto treasuries = [&simulation]
	{
		std::vector<long long> held;
		for (const auto &civ : simulation.GetCivilisations())
			held.push_back(civ.treasury);
		return held;
	};
	const std::vector<long long> before = treasuries();
	for (int tick = 0; tick < 10; ++tick)
		REQUIRE(simulation.AdvanceTick(errorMessage));
	const std::vector<long long> tenth = treasuries();
	CHECK(
	    std::accumulate(tenth.begin(), tenth.end(), 0LL) ==
	    std::accumulate(before.begin(), before.end(), 0LL));
	REQUIRE(simulation.AdvanceTick(errorMessage));
	CHECK(treasuries() != tenth);
}


TEST_CASE("every world the shipped pools name is found by its own name")
{
	// The Latin and Greek pools share names: at seed 9 two worlds drew Julius ten places apart.
	Manifest::Core::GenerateOptions options;
	options.civilisationCount = 500;
	options.seed = 9;
	Manifest::Core::Simulation simulation;
	std::string errorMessage;
	REQUIRE(simulation.Generate(
	    LoadAges(), LoadCategories(), LoadGameMode("manifest").items, Load("manifest").names, options,
	    errorMessage));
	for (const auto &civ : simulation.GetCivilisations())
	{
		CAPTURE(civ.name);
		CHECK(simulation.FindCivilisation(civ.name) == &civ);
	}
}


int main(int argc, char **argv)
{
	if (argc != 2)
	{
		std::cout << "Usage: " << argv[0]
		          << " <package directory or pack>\n"
		             "Stage it with: cmake --build <build-dir> --target manifest_mod\n";

		return 2;
	}

	contentSource = argv[1];

	doctest::Context context;
	return context.run();
}
