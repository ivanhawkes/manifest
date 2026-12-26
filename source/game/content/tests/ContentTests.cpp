#include "TestHelpers.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <format>
#include <initializer_list>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <jettison/dock/Definitions.h>
#include <jettison/reflect/Reflect.h>
#include <jettison/serialise/Archive.h>
#include <jettison/sim/DefinitionRegistry.h>
#include <jettison/transit/Profile.h>
#include <jettison/vfs/FileSystem.h>
#include <manifest/space/Cruise.h>

#include <manifest/config/SimulationConfig.h>
#include <manifest/content/Content.h>
#include <manifest/content/ContentIdentity.h>
#include <manifest/content/Definitions.h>
#include <manifest/content/Growth.h>
#include <manifest/content/PadPoles.h>

using namespace Manifest::Content;
using Jettison::Serialise::FormatError;

namespace
{
const std::filesystem::path kModDirectory{MANIFEST_MOD_DIRECTORY};


// A registry over the staged content, with any overlay mounted above it. The file system outlives
// the registry, which reads through it.
struct Loaded
{
	explicit Loaded(const std::filesystem::path &content, const std::filesystem::path &overlay = {})
	{
		files.AddMount({"base", content});
		if (!overlay.empty())
			files.AddMount({"overlay", overlay});
		LoadDefinitions(registry);
	}

	Jettison::Vfs::FileSystem files;
	Jettison::Sim::DefinitionRegistry registry{files};
};


// A directory of files for a case to mount over the staged content.
class Overlay : public Jettison::Test::Scratch
{
  public:
	Overlay() : Scratch{Manifest::Test::ScratchName("content")}
	{
	}
};


template <typename T> const T &Get(const Loaded &loaded, std::string_view id)
{
	const T *pDefinition = loaded.registry.Find<T>(RegistryName(id));
	REQUIRE_MESSAGE(pDefinition != nullptr, id);
	return *pDefinition;
}


// The content set over the staged package, with the overlay mounted above it.
ContentSet LoadWith(const Overlay &overlay, std::string_view mode = "manifest")
{
	const std::array<Jettison::Vfs::Mount, 2> sources{
	    {{"base", kModDirectory}, {"overlay", overlay.Directory()}}};
	return LoadContent(sources, mode);
}


// The overlay's files break a rule, and the content set is refused, saying which.
void CheckRefused(
    std::initializer_list<std::pair<std::string_view, std::string_view>> files,
    std::string_view expected)
{
	CAPTURE(expected);
	const Overlay overlay;
	for (const auto &[path, text] : files)
	{
		CAPTURE(path);
		CAPTURE(text);
		overlay.Put(std::string{path}, text);
	}
	try
	{
		(void)LoadWith(overlay);
		FAIL("loaded content that should be refused with ", expected);
	}
	catch (const ContentError &error)
	{
		INFO(std::string{error.what()});
		MANIFEST_CHECK_CONTAINS(std::string{error.what()}, expected);
	}
}


void CheckRefused(std::string_view path, std::string_view text, std::string_view expected)
{
	CheckRefused({{path, text}}, expected);
}


// A format of two versions, standing in for a production type's first change: version 2 renamed
// width to size.
struct Widget
{
	std::string widgetId;
	int size{0};
};


DefinitionType WidgetType()
{
	using namespace Jettison::Reflect;
	static const bool registered = []
	{
		RegisterType<Widget>("Manifest.Test.Widget")
		    .Field<&Widget::widgetId>("widgetId", Attribute::Saved)
		    .Field<&Widget::size>("size", Attribute::Saved);
		return true;
	}();
	(void)registered;

	Jettison::Serialise::YamlMigrations chain{"Manifest.Test.Widget", {2}};
	chain.Add(
	    1,
	    [](YAML::Node &node)
	    {
		    // Only what the document has: a patch that leaves width out must not gain a size.
		    const YAML::Node width = std::as_const(node)["width"];
		    if (!width)
			    return;
		    node["size"] = width;
		    node.remove("width");
	    });
	return {
	    std::move(chain), "widgets", entt::resolve<Widget>(),
	    [](const entt::meta_any &widget) -> std::string_view
	    { return widget.cast<const Widget &>().widgetId; }};
}
} // namespace


TEST_CASE("A record's name is its ID in kebab case, as data/build.sh names the file")
{
	CHECK(RegistryName("ItemCopper") == "item-copper");
	CHECK(RegistryName("ItemLPG") == "item-lpg");
	CHECK(RegistryName("ItemAbcLPGGas") == "item-abc-lpg-gas");
	CHECK(RegistryName("AgeAI") == "age-ai");
	CHECK(RegistryName("AgePre-industrial") == "age-pre-industrial");
	CHECK(RegistryName("Item2Bc") == "item2-bc");
	CHECK(RegistryName("latin") == "latin");
}


TEST_CASE(
    "The content set holds each mode in its order, with the defaults one field takes from another")
{
	const Loaded loaded{kModDirectory};
	for (const std::string_view mode : {"manifest", "astralis"})
	{
		CAPTURE(mode);
		const Overlay none;
		const ContentSet content = LoadWith(none, mode);
		const GameModeDefinition &record = *loaded.registry.Find<GameModeDefinition>(mode);

		REQUIRE(content.ages.size() == record.ages.size());
		for (std::size_t index = 0; index < record.ages.size(); ++index)
			CHECK(content.ages[index].ageId == record.ages[index].ageId);
		REQUIRE(content.gameMode.items.size() == record.items.size());
		for (std::size_t index = 0; index < record.items.size(); ++index)
			CHECK(content.gameMode.items[index].itemId == record.items[index].itemId);
		REQUIRE(content.gameMode.skills.size() == record.skills.size());
		for (std::size_t index = 0; index < record.skills.size(); ++index)
		{
			const Manifest::Core::SkillNode &skill = content.gameMode.skills[index];
			CHECK(skill.skillId == record.skills[index].skillId);
			const std::string &authored =
			    Get<Manifest::Core::SkillNode>(loaded, skill.skillId).displayName;
			CHECK(skill.displayName == (authored.empty() ? skill.skillId : authored));
		}
	}

	const Overlay none;
	const ContentSet content = LoadWith(none);
	CHECK(content.ages.front().ageId == "AgeStone");
	CHECK(content.categories.size() == loaded.registry.Names<Manifest::Core::CategoryNode>().size());
	for (const Manifest::Core::CategoryNode &category : content.categories)
	{
		CAPTURE(category.categoryId);
		const auto &authored = Get<Manifest::Core::CategoryNode>(loaded, category.categoryId);
		CHECK(category.type == (authored.type.empty() ? authored.categoryId : authored.type));
		CHECK(
		    category.description ==
		    (authored.description.empty() ? authored.displayName : authored.description));
	}
	std::vector<std::string> pools;
	for (const auto &[pool, names] : content.names)
		pools.push_back(pool);
	CHECK(pools == loaded.registry.Names<NamePoolDefinition>());
	CHECK(content.names.at("latin") == Get<NamePoolDefinition>(loaded, "latin").names);
	CHECK(content.identity.manifest == BuildContentIdentity(loaded.registry, {}).manifest);

	// The Manifest mode is every record: the ones no mode selects are counted here too.
	CHECK(loaded.registry.Names<Manifest::Core::ItemNode>().size() == content.gameMode.items.size());
	CHECK(loaded.registry.Names<Manifest::Core::SkillNode>().size() == content.gameMode.skills.size());
	CHECK(loaded.registry.Names<Manifest::Core::AgeNode>().size() == content.ages.size());
	CHECK(loaded.registry.Names<GameModeDefinition>().size() == 2);
}


TEST_CASE("Each rule the content breaks is refused, naming the record, the field and its layers")
{
	const std::string_view ages = "defs/ages/";
	const std::string_view items = "defs/items/";
	const std::string_view skills = "defs/skills/";
	const auto patch = [](std::string_view directory, std::string_view name)
	{ return std::format("{}{}.patch.yaml", directory, name); };

	CheckRefused(
	    patch(ages, "age-stone"), "version: 1\ndisplayName: ''\n",
	    "defs/ages/age-stone.yaml: Manifest.Age 'AgeStone': displayName is required "
	    "(from base, overlay (patch))");
	CheckRefused(
	    patch("defs/categories/", "category-metals"), "version: 1\ndisplayName: ''\n",
	    "Manifest.Category 'CategoryMetals': displayName is required");

	const std::string copper = patch(items, "item-copper");
	CheckRefused(
	    copper, "version: 1\ncategoryId: CategoryNowhere\n",
	    "categoryId 'CategoryNowhere' names no category");
	CheckRefused(copper, "version: 1\nageId: AgeNowhere\n", "ageId 'AgeNowhere' names no age");
	CheckRefused(
	    copper, "version: 1\nunitType: ~\n", "Manifest.Item 'ItemCopper': unitType is required");
	CheckRefused(copper, "version: 1\nunitsPerCubicMetre: 0\n", "unitsPerCubicMetre must be above 0");
	CheckRefused(copper, "version: 1\ndensity: -1\n", "density must be above 0");
	CheckRefused(
	    copper, "version: 1\nunitsPerCubicMetre: 8.96\n",
	    "unitsPerCubicMetre must be the 7.616 a packed cube holds by its density and packFactor");
	CheckRefused(copper, "version: 1\npackFactor: 1.5\n", "packFactor must be in (0, 1]");
	CheckRefused(copper, "version: 1\npackFactor: 0\n", "packFactor must be in (0, 1]");
	for (const std::string_view price : {"ten", "-1", "1e3", "999999999999999"})
		CheckRefused(
		    copper, std::format("version: 1\nbasePrice: \"{}\"\n", price),
		    std::format("basePrice '{}' is not a nonnegative price", price));

	const std::string starter = patch("defs/hulls/", "hull-lone-trader-starter");
	CheckRefused(
	    starter, "version: 1\nclassName: ''\n",
	    "Manifest.Hull 'HullLoneTraderStarter': className is required");
	CheckRefused(starter, "version: 1\nbaseStats: ~\n", "baseStats holds none");
	CheckRefused(
	    starter, "version: 1\nbaseStats: {CargoVolume: -1}\n",
	    "baseStats Cargo Volume must be finite and not below 0");

	// A hold is whole totes, none bigger than the largest hull class's envelope.
	for (const std::string_view volume : {"18446744073709551616", "400000001", "160.5"})
		CheckRefused(
		    starter, std::format("version: 1\nbaseStats: {{CargoVolume: {}}}\n", volume),
		    "CargoVolume must be a whole number of totes up to 400000000");
	CheckRefused(
	    starter, "version: 1\nfitableEffects: [Teleport]\n",
	    "fitableEffects 'Teleport' names no effect");
	CheckRefused(starter, "version: 1\noccupants: -1\n", "occupants must not be negative");
	for (const std::string_view price : {"price: 0", "price: 9223372036854775807", "mass: ~"})
	{
		CAPTURE(price);
		CheckRefused(
		    starter, std::format("version: 1\n{}\n", price),
		    "price must be above 0 and at most half of what an account holds, of a hull with a mass to "
		    "fly with");
	}
	CheckRefused(
	    "defs/game-modes/manifest.patch.yaml",
	    "version: 1\ncruise: {manned: {boostAcceleration: 9, boostSeconds: 60, sustainedAcceleration: "
	    "10}}\n",
	    "Cruise drive 'manifest manned' has a profile");

	// Jettison's ship and station records, checked as the engine checks them (D-062).
	CheckRefused(
	    "defs/dock-hulls/hull-lone-trader-starter.patch.yaml", "version: 3\nlength: 12\n",
	    "Dock.VehicleDefinition 'hull-lone-trader-starter': dock Vehicle 'hull-lone-trader-starter' is "
	    "12 "
	    "x "
	    "6.4 x 1.8 m, larger than its berth's largest vehicle, 9.8 x 6.4 x 1.8 m");
	CheckRefused(
	    "defs/pads/skiff.patch.yaml", "version: 2\nberthSize: [4, 10]\n",
	    "Dock.BerthClassDefinition 'skiff': dock Berth class 'skiff' has a largest vehicle");
	CheckRefused(
	    "defs/stations/highport.patch.yaml", "version: 2\npiers: []\n",
	    "Dock.PlatformLayout 'highport': dock Platform layout 'highport'");
	CheckRefused(
	    "defs/dock-hulls/hull-nowhere.yaml",
	    "version: 3\ndisplayName: Nowhere\nlength: 5\nbeam: 3\nheight: 1\nberth: skiff\n",
	    "Dock.VehicleDefinition 'hull-nowhere': dock is the dock hull of no Manifest.Hull of its name");
	CheckRefused(
	    "defs/parts/hull-lone-trader-starter.patch.yaml", "version: 1\nshape: hull-nowhere\n",
	    "Physics.PartsDefinition 'hull-lone-trader-starter': dock Gear 'hull-lone-trader-starter' "
	    "names a "
	    "shape other than its hull's belly");
	CheckRefused(
	    "defs/parts/hull-nowhere.yaml",
	    "version: 1\nshape: hull-nowhere-belly\nparts: [{name: gear, seconds: 2}]\n",
	    "Physics.PartsDefinition 'hull-nowhere': dock is the gear of no Dock.VehicleDefinition of its "
	    "name");
	CheckRefused(
	    "defs/hulls/hull-extra.yaml",
	    "version: 1\nhullId: HullExtra\nclassName: Extra\nbaseStats: {CargoVolume: 1}\ndriveId: "
	    "DriveTorch\n",
	    "Manifest.Hull 'HullExtra': dock has no Dock.VehicleDefinition 'hull-extra'");
	CheckRefused(
	    starter, "version: 1\ndriveId: DriveNowhere\n", "driveId 'DriveNowhere' names no drive");

	// A drive class (D-108).
	const std::string torch = patch("defs/drive-classes/", "drive-torch");
	CheckRefused(
	    torch, "version: 1\nexhaustKms: 0\n",
	    "Manifest.Drive 'DriveTorch': exhaustKms must be above 0, or left out for a drive with no "
	    "reaction mass");
	CheckRefused(
	    torch, "version: 1\npelletItemId: ItemCopper\n",
	    "pelletItemId 'ItemCopper' names no item traded by the kilogram");
	CheckRefused(
	    torch, "version: 1\npelletMilligramsPerTonneKms: -1\n",
	    "pelletMilligramsPerTonneKms must be above 0");
	CheckRefused(torch, "version: 1\ncurveExponent: -1\n", "curveExponent must not be below 0");
	CheckRefused(
	    torch, "version: 1\nexclusionRadius: 1999\n",
	    "exclusionRadius must be finite and at least a station's reach, 2000 m");
	CheckRefused(
	    torch, "version: 1\nbodyExclusionRadius: 0\n",
	    "bodyExclusionRadius must be above 0, or left out for a drive that may thrust near a populated "
	    "body");
	CheckRefused(
	    torch,
	    "version: 1\ncruise: {manned: {boostAcceleration: 9, boostSeconds: 60, sustainedAcceleration: "
	    "10}, unmanned: {boostAcceleration: 9, boostSeconds: 0, sustainedAcceleration: 9}}\n",
	    "Cruise drive 'drive-torch manned' has a profile");
	CheckRefused(
	    starter, "version: 1\nscrubberCartridges: 0\n", "scrubberCartridges must be at least 1");

	// An oxygen bank of a tank type there is, for some days, of at most kMaxOxygenTanks (L07).
	CheckRefused(
	    starter, "version: 1\noxygenBank: {tankId: TankNowhere, endurance: 30}\n",
	    "oxygenBank 'TankNowhere' names no oxygen tank");
	CheckRefused(
	    starter, "version: 1\noxygenBank: {tankId: TankOxygenCylinder, endurance: 0}\n",
	    "oxygenBank endurance must be above 0");
	CheckRefused(
	    starter, "version: 1\noxygenBank: {tankId: TankOxygenCylinder, endurance: 641}\n",
	    "oxygenBank holds more than 64 tanks");
	const std::string cylinder = patch("defs/oxygen-tanks/", "tank-oxygen-cylinder");
	CheckRefused(
	    cylinder, "version: 1\noxygen: 0\n",
	    "Manifest.OxygenTank 'TankOxygenCylinder': oxygen must be above 0");
	CheckRefused(cylinder, "version: 1\ndryMass: -1\n", "dryMass must be above 0");
	CheckRefused(cylinder, "version: 1\npackedVolume: 0\n", "packedVolume must be above 0");
	CheckRefused(starter, "version: 1\nmass: 0\n", "mass must be above 0");

	// Above 0 as a double, and 0 as the float a body keeps.
	CheckRefused(starter, "version: 1\nmass: 1e-100\n", "mass must be above 0");

	// A float, and its box's inertia past what Jolt's float arithmetic holds.
	CheckRefused(
	    starter, "version: 1\nmass: 1e38\n",
	    "mass gives its 9.8 x 6.4 x 1.8 m box an inertia past 1e+18 kg m^2");
	CheckRefused(
	    starter, "version: 1\nmass: null\nprice: null\n",
	    "starterHull 'HullLoneTraderStarter' has no mass to fly with");

	// A company's offer (D-096).
	const std::string offer = "defs/offers/offer-cargo-holds.patch.yaml";
	CheckRefused(
	    offer, "version: 1\ncost: 0\n",
	    "Manifest.Offer 'OfferCargoHolds': cost must be at least 1 credit");
	CheckRefused(offer, "version: 1\nmaxTier: 4\n", "maxTier must be from 1 to its skill's 3");
	CheckRefused(offer, "version: 1\nmaxTier: 0\n", "maxTier must be from 1 to its skill's 3");
	CheckRefused(offer, "version: 1\nskillId: SkillNothing\n", "skillId 'SkillNothing' names no skill");
	CheckRefused(
	    offer, "version: 1\nskillId: SkillYardDrydock\n",
	    "skillId 'SkillYardDrydock' is no ship system");
	CheckRefused(
	    offer, "version: 1\ngoods: [{itemId: ItemSteel, totes: 1}]\n",
	    "goods are a station's price, not a ship's");

	// An operator's (D-206), paid for in goods.
	const std::string lines = "defs/offers/offer-outfitting-lines.patch.yaml";
	CheckRefused(lines, "version: 1\ncost: 1\n", "cost is a ship's price, not a station's");
	CheckRefused(lines, "version: 1\ngoods: []\n", "goods holds none");
	CheckRefused(
	    lines, "version: 1\ngoods: [{itemId: ItemNothing, totes: 1}]\n",
	    "goods 'ItemNothing' names no item");
	CheckRefused(
	    lines, "version: 1\nskillId: SkillShipCargoHolds\n",
	    "skillId 'SkillShipCargoHolds' is no station upgrade");
	CheckRefused(
	    "defs/offers/offer-bare.yaml",
	    "version: 1\nofferId: OfferBare\nskillId: SkillShipCargoHolds\ncost: 1\nmaxTier: 1\n",
	    "Manifest.Offer 'OfferBare': target is required");

	const std::string balance = "defs/tuning/balance.patch.yaml";
	CheckRefused(
	    balance, "version: 1\neconomy: {intervalSeconds: 0}\n",
	    "Manifest.Tuning 'balance': economy.intervalSeconds must be above 0");
	CheckRefused(
	    balance, "version: 1\neconomy: {wageTax: {maxBps: 10001}}\n",
	    "economy.wageTax needs 0 <= minBps <= initialBps <= maxBps <= 10000");
	CheckRefused(
	    balance, "version: 1\neconomy: {intervalSeconds: 31536001}\n",
	    "economy.intervalSeconds must be above 0 and at most a year");
	CheckRefused(
	    balance, "version: 1\neconomy: {wageTax: {initialBps: 6000}}\n",
	    "economy.wageTax needs 0 <= minBps <= initialBps <= maxBps <= 10000");
	CheckRefused(
	    balance, "version: 1\ncompany: {startingCredits: 0}\n",
	    "company.startingCredits must be above 0");
	CheckRefused(
	    balance, "version: 1\ncompany: {foundingPrice: 0}\n", "company.foundingPrice must be above 0");
	CheckRefused(
	    balance, "version: 1\nautopilot: {routeIdleHours: 0}\n",
	    "autopilot.routeIdleHours must be above 0");
	CheckRefused(
	    balance, "version: 1\nautopilot: {scouting: {mostDays: 20}}\n",
	    "autopilot.scouting.againDays must be above autopilot.scouting.mostDays");
	CheckRefused(
	    balance, "version: 1\nautopilot: {scouting: {costShare: 1.5}}\n",
	    "autopilot.scouting.costShare must be above 0 and at most 1");
	CheckRefused(
	    balance, "version: 1\ncolony: {founders: 999}\n",
	    "colony.settlerItem must be an item colony.inputs carry exactly the founders of");
	CheckRefused(
	    balance, "version: 1\ncolony: {settlerItem: ItemSlaves}\n",
	    "colony.settlerItem must be an item colony.inputs carry exactly the founders of");
	CheckRefused(
	    balance, "version: 1\ncolony: {emigrationFloor: -1}\n",
	    "colony needs founders above 0, a growthPerDay in [0, 1] and an emigrationFloor of 0 or more");
	CheckRefused(
	    balance, "version: 1\ncolony: {capital: {broker: -1}}\n",
	    "colony.capital needs credits of 0 or more that a company can hold with a port's cost");
	CheckRefused(
	    balance, "version: 1\ncolony: {capital: {households: 9223372036854775807}}\n",
	    "colony.capital needs credits of 0 or more that a company can hold with a port's cost");
	constexpr std::string_view kColonyRow =
	    "colony.worlds.market 'ItemRice' needs an item listed once, no region or recipe, rates of 0 or "
	    "more and the stock a warehouse holds";
	for (const std::string_view rows :
	     {"{itemId: ItemRice, demand: 1}, {itemId: ItemRice}", "{itemId: ItemRice, regionId: RegionX}",
	      "{itemId: ItemRice, demand: -1}"})
		CheckRefused(
		    balance,
		    std::format(
		        "version: 1\ncolony: {{worlds: [{{kind: Resource, weight: 1, market: [{}]}}]}}\n",
		        rows),
		    kColonyRow);
	for (const std::string_view worlds :
	     {"{weight: 1}", "{kind: Developed, weight: 1}",
	      "{kind: Ruined, weight: 1}, {kind: Ruined, weight: 1}", "{kind: Ruined, weight: -1}",
	      "{kind: Ruined, weight: 1, treasury: -1}"})
		CheckRefused(
		    balance, std::format("version: 1\ncolony: {{worlds: [{}]}}\n", worlds),
		    "colony.worlds needs each a kind given once, none of them Developed, a weight of 0 or more "
		    "and a treasury a company can hold with a port's cost");
	CheckRefused(
	    balance, "version: 1\ncolony: {worlds: [{kind: Ruined, weight: 0}]}\n",
	    "colony.worlds needs a weight above 0");
	CheckRefused(
	    balance, "version: 1\nremediation: {output: -1}\n", "remediation needs an output of 0 or more");
	CheckRefused(
	    balance, "version: 1\nremediation: {items: [{itemId: ItemNone}]}\n",
	    "remediation 'ItemNone' names no item");
	const std::string_view guild =
	    "{projectId: ProjectSmeltersGuild, inputs: [{itemId: ItemCopper, totes: 3}], "
	    "workDays: 3";
	constexpr std::string_view kOneOfFour =
	    "'ProjectSmeltersGuild' must unlock a recipe, teach a skill, build a port or build a "
	    "facility, one of the four";
	CheckRefused(
	    balance,
	    "version: 1\npower: {plants: [{kind: CoalPlant, megawatts: 10, fuelItem: ItemNone, "
	    "fuelTotesPerMegawattDay: 1}]}\n",
	    "fuel 'ItemNone' must be an item burned above 0 totes");
	CheckRefused(
	    balance, "version: 1\npower: {plants: [{kind: CoalPlant, megawatts: 0}]}\n",
	    "each needs a kind of its own and megawatts above 0");
	CheckRefused(
	    balance,
	    "version: 1\npower: {plants: [{kind: GridBattery, megawatts: 3, stores: true, "
	    "fuelItem: ItemCoal, fuelTotesPerMegawattDay: 1}]}\n",
	    "one that stores must burn no fuel and come before every one that does");
	CheckRefused(
	    balance,
	    "version: 1\nranks: {skills: [{skillId: SkillPowerGeneration, facilities: [{kind: "
	    "Workshop}]}]}\n",
	    "'SkillPowerGeneration' facilities must each be a power plant or a server farm");
	CheckRefused(
	    balance, "version: 1\npower: {plants: [{kind: SolarFarm, megawatts: 1}]}\n",
	    "'ProjectCoalPlant' builds what is no power plant, server farm, AI lab or remediation and no "
	    "recipe is worked in");
	CheckRefused(
	    balance,
	    "version: 1\nrecipes: [{recipeId: RecipeBronze, inputs: [{itemId: ItemCopper, totes: 1}], "
	    "outputs: [{itemId: ItemBronze, totes: 1}], drawTimes: -1}]\n",
	    "'RecipeBronze' drawTimes must be 0 or above");
	CheckRefused(balance, "version: 1\npower: {unpoweredWork: 0}\n", "unpoweredWork in (0, 1]");
	CheckRefused(balance, std::format("version: 1\nprojects: [{}}}]\n", guild), kOneOfFour);
	CheckRefused(
	    balance,
	    std::format(
	        "version: 1\nprojects: [{}, teachesSkill: SkillSmelting, unlocksRecipe: RecipeBronze}}]\n",
	        guild),
	    kOneOfFour);
	CheckRefused(
	    balance,
	    std::format(
	        "version: 1\nprojects: [{}, teachesSkill: SkillSmelting, buildsPort: true}}]\n", guild),
	    kOneOfFour);
	CheckRefused(
	    balance, "version: 1\nports: {operation: {bidDays: 30, termDays: 30, security: 1}}\n",
	    "ports.operation needs 0 < bidDays < termDays <= 36500 and a security of 0 or above");
	CheckRefused(
	    balance, "version: 1\nstations: {refitDiscountBps: 10000}\n",
	    "stations needs refitDiscountBps in [0, 10000)");

	// A round trip of buying and selling back pays no one, an operator with themselves included
	// (D-208).
	{
		const Overlay most;
		most.Put(std::string{balance}, "version: 1\nstations: {resaleBps: 7199}\n");
		CHECK(LoadWith(most).tuning.stations.resaleBps == 7199);
	}
	for (const std::string_view resale :
	     {"resaleBps: 0", "resaleBps: 7200", "refitDiscountBps: 3750",
	      "operatorShareBps: 3500, resaleBps: 5850"})
	{
		CAPTURE(resale);
		CheckRefused(
		    balance, std::format("version: 1\nstations: {{{}}}\n", resale),
		    "stations.resaleBps must be above 0 and below the least a buyer can pay");
	}
	CheckRefused(
	    balance, "version: 1\ncompany: {mostShips: 0}\n", "company.mostShips must be at least 1");
	for (const std::string_view shares :
	     {"operatorShareBps: 490", "operatorShareBps: 3510", "operatorShareBps: 2005",
	      "leastShareBps: -10", "mostShareBps: 10010", "mostShareBps: 3505", "shareStepBps: 0"})
	{
		CAPTURE(shares);
		CheckRefused(
		    balance, std::format("version: 1\nstations: {{{}}}\n", shares),
		    "stations needs 0 <= leastShareBps <= operatorShareBps <= mostShareBps <= 10000");
	}
	CheckRefused(
	    balance, std::format("version: 1\nprojects: [{}, teachesSkill: SkillNone}}]\n", guild),
	    "'ProjectSmeltersGuild' teaches 'SkillNone' at rank 1, which names no skill and rank");
	CheckRefused(
	    balance,
	    std::format("version: 1\nprojects: [{}, teachesSkill: SkillSmelting, rank: 6}}]\n", guild),
	    "'ProjectSmeltersGuild' teaches 'SkillSmelting' at rank 6, which names no skill and rank");
	CheckRefused(
	    balance,
	    std::format(
	        "version: 1\nprojects: [{0}, teachesSkill: SkillSmelting}}, {{projectId: ProjectOther, "
	        "inputs: [{{itemId: ItemCopper, totes: 3}}], workDays: 3, teachesSkill: SkillSmelting}}]\n",
	        guild),
	    "'ProjectOther' teaches 'SkillSmelting' at rank 1, as another does");
	CheckRefused(
	    balance, "version: 1\nmarket: {listingFeeBps: 10001}\n",
	    "market.listingFeeBps must be in [0, 10000]");
	const auto classes = [](std::string_view skiff)
	{
		return std::format(
		    "version: 1\ncharges:\n  padClasses:\n    - {}\n    - {{padClass: shuttle}}\n"
		    "    - {{padClass: cutter}}\n    - {{padClass: corvette}}\n    - {{padClass: frigate}}\n"
		    "    - {{padClass: destroyer}}\n    - {{padClass: cruiser}}\n"
		    "    - {{padClass: battlecruiser}}\n    - {{padClass: battleship}}\n"
		    "    - {{padClass: dreadnought}}\n    - {{padClass: titan}}\n",
		    skiff);
	};
	CheckRefused(balance, classes("{padClass: skiff, dockingFee: -1}"), "'skiff' has a fee below 0");
	CheckRefused(
	    balance, classes("{padClass: skiff, berthFeePerHour: -1}"), "'skiff' has a fee below 0");
	CheckRefused(balance, classes("{padClass: dinghy}"), "'dinghy' names no pad class");
	CheckRefused(balance, classes("{padClass: corvette}"), "'corvette' is charged twice");
	CheckRefused(
	    balance,
	    "version: 1\ncharges:\n  padClasses: [{padClass: shuttle}, {padClass: cutter}, "
	    "{padClass: corvette}, {padClass: frigate}, {padClass: destroyer}, {padClass: cruiser}, "
	    "{padClass: battlecruiser}, {padClass: battleship}, {padClass: dreadnought}, "
	    "{padClass: titan}]\n",
	    "pad class 'skiff' has no fees");
	CheckRefused(
	    balance, "version: 1\ncharges: {berthFeePerOccupantHour: -1}\n",
	    "charges.berthFeePerOccupantHour must not be below 0");
	CheckRefused(
	    balance, "version: 1\ncharges: {arrearsRateBps: 3501}\n",
	    "charges.arrearsRateBps must be in [0, charges.maxArrearsRateBps]");
	CheckRefused(
	    balance, "version: 1\ncredit: {repayShareBps: 5001}\n",
	    "credit.repayShareBps needs 0 <= repayShareBps <= defaultShareBps <= 10000");
	CheckRefused(
	    balance, "version: 1\ncredit: {graceDays: 0}\n", "credit.graceDays must be in [1, 36500]");
	CheckRefused(
	    balance, "version: 1\ncredit: {claimPerPerson: -1}\n",
	    "credit.claimPerPerson must be finite and at least 0");
	CheckRefused(
	    balance, "version: 1\ncredit: {npcShareBps: 10001}\n",
	    "credit.npcShareBps must be in [0, 10000]");
	CheckRefused(
	    balance, "version: 1\ncharges: {seizureGraceDays: -1}\n",
	    "charges.seizureGraceDays must be in [0, 36500]");
	CheckRefused(
	    balance, "version: 1\ncharges: {pricing: {lowerBelowBps: 8000}}\n",
	    "charges.pricing needs 0 <= lowerBelowBps <= raiseAboveBps <= 10000");
	CheckRefused(
	    balance, "version: 1\ncharges: {pricing: {maxLevelBps: 9999}}\n",
	    "charges.pricing needs stepBps in [0, 1000000] and 0 <= minLevelBps <= 10000 <= maxLevelBps "
	    "<= 1000000");
	CheckRefused(
	    balance, "version: 1\nmarket: {orderLifeSeconds: -1}\n",
	    "market.orderLifeSeconds must be finite and not below 0");
	CheckRefused(
	    balance, "version: 1\nmarket: {salesWindowSeconds: 0}\n",
	    "market.salesWindowSeconds must be above 0");
	CheckRefused(
	    balance, "version: 1\nbrokers: {treasury: -1}\n", "brokers.treasury must be in [0, 2^62]");
	CheckRefused(
	    balance, "version: 1\nbrokers: {treasury: 4611686018427387905}\n",
	    "brokers.treasury must be in [0, 2^62]");
	CheckRefused(
	    balance, "version: 1\nbrokers: {spreadBps: 20000}\n",
	    "brokers.spreadBps must be in [0, 20000)");
	CheckRefused(balance, "version: 1\nneeds: []\n", "needs holds none");
	CheckRefused(
	    balance, "version: 1\nneeds: !merge=needId\n  - {needId: NeedStapleFood, weight: 0}\n",
	    "'NeedStapleFood' weight must be above 0");
	CheckRefused(
	    balance,
	    "version: 1\nneeds: !merge=needId\n  - {needId: NeedDrinkingWater, items: [{itemId: "
	    "ItemRice}]}\n",
	    "'NeedDrinkingWater' item 'ItemRice' is not traded in the need's unit");
	CheckRefused(
	    balance,
	    "version: 1\nneeds: !merge=needId\n  - {needId: NeedStapleFood, items: [{itemId: ItemRice}, "
	    "{itemId: ItemRice}]}\n",
	    "'NeedStapleFood' selects 'ItemRice' twice");
	CheckRefused(
	    balance,
	    "version: 1\noptionalGoods: !merge=bucketId\n  - {bucketId: BucketLuxury, demandShare: 2}\n",
	    "'BucketLuxury' demandShare must be in (0, 1]");
	CheckRefused(
	    balance,
	    "version: 1\noptionalGoods: !merge=bucketId\n  - {bucketId: BucketLuxury, categories: "
	    "[{categoryId: CategoryNone}]}\n",
	    "'BucketLuxury' category 'CategoryNone' names nothing");
	CheckRefused(
	    balance, "version: 1\ncondition: {initial: 101}\n", "condition.initial must be in [0, 100]");
	CheckRefused(
	    balance, "version: 1\ncondition: {healthWorkFloor: 2}\n",
	    "condition.healthWorkFloor must be in [0, 1]");
	CheckRefused(
	    balance,
	    "version: 1\nhealthFines: [{belowHealth: 40, fineBps: 20000}, {belowHealth: 60, "
	    "fineBps: 30000}]\n",
	    "needs belowHealth falling from under 100 to above 0");
	CheckRefused(
	    balance, "version: 1\ngateFares: {minBps: 0}\n",
	    "gateFares needs 0 < minBps <= 10000 <= each most <= 1000000");
	CheckRefused(
	    balance, "version: 1\nbookings: {queueHours: 0}\n",
	    "bookings needs each window above 0 hours and at most a year");
	CheckRefused(
	    balance, "version: 1\nbookings: {priorityBps: 200000}\n",
	    "bookings.priorityBps needs 0 <= priorityBps <= maxPriorityBps <= 1000000");
	CheckRefused(
	    balance, "version: 1\ndamage: {safeSpeed: 0}\n",
	    "damage.safeSpeed must be above 0 and at most 100 metres a second");
	CheckRefused(
	    balance, "version: 1\ndamage: {creditsPerTonneSpeedSquared: 0}\n",
	    "damage.creditsPerTonneSpeedSquared must be in [1, 1000000]");
	CheckRefused(
	    balance, "version: 1\nrescue: {dockingFees: 0}\n", "rescue needs dockingFees in [1, 1000000]");
	CheckRefused(balance, "version: 1\nrescue: {accelerationMilliG: 99}\n", "in [100, 1000]");
	CheckRefused(
	    balance, "version: 1\npassengers: {mostWaiting: 0}\n",
	    "passengers needs mostWaiting in [1, 32]");
	CheckRefused(
	    balance, "version: 1\npassengers: {beyondWeight: -1}\n", "and each weight in [0, 1000000]");
	CheckRefused(
	    balance, "version: 1\npassengers: {farePerPerson: 0}\n", "farePerPerson in [1, 1000000]");
	CheckRefused(
	    balance, "version: 1\nsocial: {passengersBrought: -1}\n", "needs each bad mark in [-most, 0]");
	CheckRefused(balance, "version: 1\nrescue: {airDays: 0}\n", "airDays above 0 and at most 365");
	CheckRefused(balance, "version: 1\nrescue: {fuelShare: 1}\n", "fuelShare above 0 and below 1");
	CheckRefused(
	    balance, "version: 1\neconomy: {wageTax: {surplusBps: 9999}}\n",
	    "needs stepBps in [0, 10000], reservePerPerson at least 0 and surplusBps in [10000, 1000000]");
	CheckRefused(
	    balance, "version: 1\neconomy: {wageTax: {reservePerPerson: -1}}\n",
	    "needs stepBps in [0, 10000], reservePerPerson at least 0 and surplusBps in [10000, 1000000]");
	CheckRefused(
	    balance, "version: 1\nproduction: {batchSeconds: 0}\n",
	    "production.batchSeconds must be above 0");
	CheckRefused(
	    balance, "version: 1\nproduction: {wageShare: 1}\n", "production.wageShare must be in [0, 1)");
	const auto stage = [](std::string_view days, std::string_view item, std::string_view share)
	{
		return std::format(
		    "version: 1\ncolony: {{terraforming: [{{stageId: Air, days: {}, inputsPerDay: [{{itemId: "
		    "{}, "
		    "totes: 1}}], relief: [{{needId: NeedStapleFood, share: {}}}], growth: 0}}]}}\n",
		    days, item, share);
	};
	CheckRefused(balance, stage("0", "ItemNitrogen", "1"), "colony.terraforming needs a stageId");
	CheckRefused(balance, stage("1", "ItemRice", "1"), "'ItemRice' is a need's");
	CheckRefused(
	    balance, stage("1", "ItemNitrogen", "1.1"),
	    "'NeedStapleFood' must be a need, its shares at most");
	CheckRefused(
	    balance, "version: 1\neconomy: {minimumWage: {mostBps: 9999}}\n",
	    "economy.minimumWage.mostBps must be");
	CheckRefused(
	    balance, "version: 1\neconomy: {minimumWage: {mostBps: 30000}}\n",
	    "leave production.wageShare at most 1");
	CheckRefused(
	    balance, "version: 1\neconomy: {minimumWage: {lowerGainsBps: 20000}}\n",
	    "economy.minimumWage needs stepBps");
	CheckRefused(
	    balance, "version: 1\neconomy: {strikes: {days: 0}}\n", "economy.strikes needs gainsBps");
	CheckRefused(
	    balance, "version: 1\nlifeSupport: {oxygenItemId: ItemNothing}\n",
	    "'ItemNothing' names no item traded in its unit");

	// Water is by the kilolitre, and a tank holds kilograms.
	CheckRefused(
	    balance, "version: 1\nlifeSupport: {oxygenItemId: ItemDrinkingWater}\n",
	    "'ItemDrinkingWater' names no item traded in its unit");
	CheckRefused(
	    balance, "version: 1\nlifeSupport: {cartridgeItemId: ItemOxygen}\n",
	    "'ItemOxygen' names no item traded in its unit");
	for (const char *pShares : {"[0]", "[0.5, 1]", "[0.4, 0.25, 0.5]", "[0.25, 0.25, 0.5]"})
		CheckRefused(
		    balance, std::format("version: 1\nlifeSupport: {{recyclerShares: {}}}\n", pShares),
		    "lifeSupport.recyclerShares must ascend");
	CheckRefused(
	    balance, "version: 1\nlifeSupport: {recyclerShares: [0.25, 0.4]}\n",
	    "has no share for every tier of 'SkillShipAlgaeRecycler'");
	CheckRefused(
	    balance, "version: 1\nprocurement: {performanceSecurityRate: -0.1}\n",
	    "procurement.performanceSecurityRate must be in [0, 1]");
	CheckRefused(
	    balance,
	    "version: 1\nprojects: !merge=projectId\n  - {projectId: ProjectBronzeMetallurgy, "
	    "unlocksRecipe: RecipeGold}\n",
	    "'ProjectBronzeMetallurgy' unlocks 'RecipeGold', which names no recipe");
	CheckRefused(
	    balance,
	    "version: 1\nrecipes: !merge=recipeId\n  - {recipeId: RecipeBronze, outputs: [{itemId: "
	    "ItemBronze, totes: 0}]}\n",
	    "'ItemBronze' must be a count of totes above 0");
	CheckRefused(
	    balance,
	    "version: 1\nrecipes: !merge=recipeId\n  - {recipeId: RecipeBronze, outputs: [{itemId: "
	    "ItemBronze, totes: 9223372036854775808}]}\n",
	    "'ItemBronze' must be a count of totes above 0 and within a warehouse");
	CheckRefused(
	    balance,
	    "version: 1\nprojects: !merge=projectId\n  - {projectId: ProjectBronzeMetallurgy, inputs: "
	    "[{itemId: ItemTin, totes: 1}, {itemId: ItemTin, totes: 2}]}\n",
	    "'ItemTin' is given twice");
	CheckRefused(
	    balance,
	    "version: 1\nprojects: !merge=projectId\n  - {projectId: ProjectBronzeMetallurgy, workDays: "
	    "0}\n",
	    "'ProjectBronzeMetallurgy' workDays must be above 0");
	CheckRefused(
	    balance,
	    "version: 1\nprojects: !merge=projectId\n  - {projectId: ProjectBronzeMetallurgy, "
	    "priorityPremium: -0.5}\n",
	    "'ProjectBronzeMetallurgy' priorityPremium must be 0 or above");
	CheckRefused(
	    balance, "version: 1\nprocurement: {aiBidDays: 8}\n",
	    "needs 1 <= minBidDays <= aiBidDays <= maxBidDays and the same of the delivery days");
	CheckRefused(
	    balance, "version: 1\nprocurement: {minDeliveryDays: 0}\n",
	    "needs 1 <= minBidDays <= aiBidDays <= maxBidDays and the same of the delivery days");
	CheckRefused(
	    balance, "version: 1\nprocurement: {keptClosed: 0}\n",
	    "needs maxOpenTenders, maxBids, keptClosed and untakenDays above 0");
	CheckRefused(
	    balance, "version: 1\nprocurement: {untakenDays: 0}\n",
	    "needs maxOpenTenders, maxBids, keptClosed and untakenDays above 0");
	for (const char *pBands : {"{lowBelow: 0.05}", "{highBelow: 1.5}", "{cleanBelow: -0.1}"})
	{
		CAPTURE(pBands);
		CheckRefused(
		    balance, std::string{"version: 1\nprocurement: {corruptionBands: "} + pBands + "}\n",
		    "need ascending thresholds within [0, 1]");
	}

	const std::string mining = patch(skills, "skill-mining");

	// Nothing requires publishing, so its tiers are its own rule alone.
	CheckRefused(
	    patch(skills, "skill-publishing"), "version: 1\nmaxTiers: 0\n", "maxTiers must be at least 1");
	CheckRefused(mining, "version: 1\ngridX: .inf\n", "gridX must be finite");
	CheckRefused(
	    mining, "version: 1\nresourceCostPerTier: 0\n", "resourceCostPerTier must be at least 1");
	CheckRefused(
	    mining, "version: 1\nnodeType: Tech\n", "nodeType is Tech, and the skillId names no age");
	CheckRefused(
	    mining, "version: 1\ntargetEffectID: Teleport\n", "targetEffectID 'Teleport' names no effect");
	CheckRefused(
	    mining, "version: 1\nrequires: [{nodeId: SkillNowhere}]\n",
	    "requires 'SkillNowhere' names no skill");
	CheckRefused(
	    patch(skills, "skill-smelting"),
	    "version: 1\nrequires: [{nodeId: SkillMining, requiredTier: 9}]\n",
	    "requires 'SkillMining' asks for tier 9, of 5");

	// Two skills no mode selects are still one graph.
	CheckRefused(
	    {{"defs/skills/skill-review-a.yaml",
	      "version: 1\nskillId: SkillReviewA\nrequires: [{nodeId: SkillReviewB}]\n"},
	     {"defs/skills/skill-review-b.yaml",
	      "version: 1\nskillId: SkillReviewB\nrequires: [{nodeId: SkillReviewA}]\n"}},
	    "defs/skills/skill-review-a.yaml: Manifest.Skill 'SkillReviewA': requires form a "
	    "prerequisite cycle: SkillReviewA -> SkillReviewB -> SkillReviewA, with "
	    "defs/skills/skill-review-b.yaml from overlay (from overlay)");
	CheckRefused(
	    mining, "version: 1\nrequires: [{nodeId: SkillMining}]\n",
	    "defs/skills/skill-mining.yaml: Manifest.Skill 'SkillMining': requires form a prerequisite "
	    "cycle: SkillMining -> SkillMining (from base, overlay (patch))");

	// A cycle an overlay closes names the overlay's record, though the cycle is reported against
	// another.
	CheckRefused(
	    patch(skills, "skill-habitat-domes"),
	    "version: 1\nrequires: [{nodeId: SkillHabitatClosedLoop}]\n",
	    "defs/skills/skill-habitat-domes.yaml from base, overlay (patch)");

	// A rival reached through a chain: fencing needs insurance, which needs the tribunal, which needs
	// the admiralty warrant, fencing's rival.
	CheckRefused(
	    patch(skills, "skill-trade-fencing-network"),
	    "version: 1\nrequires: [{nodeId: SkillTradeInsurance}]\n",
	    "defs/skills/skill-trade-fencing-network.yaml: Manifest.Skill 'SkillTradeFencingNetwork': "
	    "requires reach both 'SkillTradeFencingNetwork' and 'SkillLawAdmiraltyWarrant' of exclusive "
	    "group 'CleanStanding'");

	// Two rivals joined by a skill the overlay does not touch, through one it does: the link's record
	// is named, with the layer that made it.
	CheckRefused(
	    patch(skills, "skill-trade-docking-licence"),
	    "version: 1\nrequires: [{nodeId: SkillLawPirateStanding}]\n",
	    "defs/skills/skill-trade-docking-licence.yaml from base, overlay (patch)");

	// The whole graph holds, but the mode leaves a prerequisite out.
	CheckRefused(
	    patch("defs/game-modes/", "astralis"), "version: 1\nskills: [{skillId: AgeCopper}]\n",
	    "defs/game-modes/astralis.yaml: Manifest.GameMode 'astralis': skills ");

	const std::string latin = patch("defs/name-pools/", "latin");
	CheckRefused(latin, "version: 1\nnames: []\n", "Manifest.NamePool 'latin': names holds none");
	CheckRefused(latin, "version: 1\nnames: [Aaron, '']\n", "names holds an empty name");

	// A file named ".yaml" has no record name: the engine refuses it before any record is read.
	for (const std::string_view path : {"defs/name-pools/.yaml", "defs/game-modes/.yaml"})
	{
		CAPTURE(path);
		const Overlay overlay;
		overlay.Put(std::string{path}, "version: 1\n");
		CHECK_THROWS_WITH_AS(
		    (void)LoadWith(overlay), doctest::Contains("has no extension to patch beside"),
		    std::invalid_argument);
	}
	CheckRefused(
	    "defs/name-pools/coptic.yaml", "version: 1\npool: Coptic\nnames: [Abba]\n",
	    "Manifest.NamePool 'Coptic': pool must be the record's name");

	const std::string astralis = patch("defs/game-modes/", "astralis");
	CheckRefused(
	    astralis, "version: 1\nitems: !append [{itemId: ItemNowhere}]\n",
	    "Manifest.GameMode 'astralis': items 'ItemNowhere' names nothing");
	CheckRefused(
	    astralis, "version: 1\nitems: !append [{itemId: ItemCopper}]\n",
	    "items selects 'ItemCopper' twice");
	CheckRefused(
	    astralis, "version: 1\nages: [{ageId: AgeNowhere}]\n", "ages 'AgeNowhere' names nothing");
	CheckRefused(
	    astralis, "version: 1\nhulls: !append [{hullId: HullNowhere}]\n",
	    "hulls 'HullNowhere' names nothing");
	CheckRefused(
	    astralis, "version: 1\ndrives: !append [{driveId: DriveNowhere}]\n",
	    "drives 'DriveNowhere' names nothing");
	CheckRefused(
	    astralis, "version: 1\nhulls: !append [{hullId: HullFreighterMedium}]\n",
	    "hulls 'HullFreighterMedium' flies drive 'DriveHaulerFusion', which the mode does not select");
	CheckRefused(
	    astralis, "version: 1\nskills: [{skillId: AgeStone}, {skillId: AgeStone}]\n",
	    "skills selects 'AgeStone' twice");

	const Overlay none;
	CHECK_THROWS_WITH_AS(
	    (void)LoadWith(none, "hard"), "defs/game-modes: there is no game mode 'hard'", ContentError);
}


TEST_CASE("The fixtures are the trading and governance scenarios their plans describe")
{
	const Overlay none;
	const ContentSet content = LoadWith(none);
	REQUIRE(content.scenarios.size() == 3);

	// One system, two planets, ten regions each served by a station of its own, nine governed, of
	// mixed ages (docs/content.md, "Scenarios"), with the essentials every region trades (W04), the
	// life-support goods a ship's resupply takes (W09) and the wellness goods (W19); and each planet's
	// yards, a dry dock serving its port region (W22b).
	const ScenarioDefinition &trading = content.scenarios.at("trading");
	CHECK(trading.items.size() == 26);
	CHECK(trading.systems.size() == 1);
	CHECK(trading.planets.size() == 2);
	REQUIRE(trading.regions.size() == 10);
	CHECK(trading.venues.size() == 12);
	CHECK(
	    std::ranges::count_if(
	        trading.regions,
	        [](const RegionDefinition &region) { return !region.governorId.empty(); }) == 9);
	std::set<std::string> ages;
	for (const CivilisationDefinition &civilisation : trading.civilisations)
		ages.insert(civilisation.ageId);
	CHECK(ages.size() >= 8);
	for (const VenueDefinition &venue : trading.venues)
		CHECK(venue.regions.size() == 1);

	// Every station starts with the outfitting lines, and the yards with a dry dock (D-206); a port
	// site with nothing.
	for (const auto &[name, scenario] : content.scenarios)
		for (const VenueDefinition &venue : scenario.venues)
		{
			CAPTURE(name);
			CAPTURE(venue.venueId);
			std::vector<std::string> starts;
			for (const SkillRank &upgrade : venue.upgrades)
				starts.push_back(upgrade.skillId);
			std::vector<std::string> expected;
			if (venue.site.empty())
				expected.emplace_back("SkillYardOutfitting");
			if (venue.layout == "drydock")
				expected.emplace_back("SkillYardDrydock");
			CHECK(starts == expected);
		}

	// Each region's staples by its kind of world (D-105): a developed one makes half again its need,
	// the others less, a mining colony none.
	const auto &staples =
	    std::ranges::find(content.tuning.needs, "NeedStapleFood", &NeedDefinition::needId);
	REQUIRE(staples != content.tuning.needs.end());
	for (const RegionDefinition &region : trading.regions)
	{
		CAPTURE(region.regionId);
		double made = 0.0;
		for (const VenueDefinition &venue : trading.venues)
			for (const MarketEntry &entry : venue.market)
				if (entry.regionId == region.regionId &&
				    std::ranges::find(staples->items, entry.itemId, &ItemSelection::itemId) !=
				        staples->items.end())
					made += entry.production;
		const double share = made / (staples->perThousandPerDay * region.population / 1'000.0);
		CHECK((share == 0.0 || (share >= 0.5 && share <= 0.6) || share == doctest::Approx(1.5)));
	}

	// Complementary: each good is made at a station and wanted at another.
	const auto needed = [&](const std::string &itemId)
	{
		return std::ranges::any_of(
		    content.tuning.needs,
		    [&](const NeedDefinition &need)
		    {
			    return std::ranges::find(need.items, itemId, &ItemSelection::itemId) !=
			           need.items.end();
		    });
	};

	// A torch's fuels are the ships' (D-108): every station of both scenarios makes reaction mass,
	// 10,000 kg a day, its broker seeded with 800 totes, about nine days, and deuterium for the hauler,
	// 200 kg a day with 16 totes, two medium freighters' magazines (W22b); one station of each planet
	// refines the torch's pellets, 8 kg a day, and every other keeps two totes to sell ships (L132); no
	// household wants any of them.
	const auto yards = [](const VenueDefinition &venue) { return venue.layout == "drydock"; };
	for (const ScenarioDefinition *scenario : {&trading, &content.scenarios.at("governance")})
		for (const VenueDefinition &venue : scenario->venues)
		{
			// A port site is no station until a company builds it (L05).
			if (!venue.site.empty())
				continue;
			CAPTURE(venue.venueId);
			const auto mass = std::ranges::find(venue.market, "ItemReactionMass", &MarketEntry::itemId);
			REQUIRE(mass != venue.market.end());
			CHECK(mass->production == (yards(venue) ? 100000.0 : 10000.0));
			CHECK(mass->demand == 0.0);
			CHECK(mass->stock == (yards(venue) ? 8000 : 800));
			CHECK(mass->regionId == venue.regions[0].regionId);
			const auto deuterium =
			    std::ranges::find(venue.market, "ItemDeuteriumPellets", &MarketEntry::itemId);
			REQUIRE(deuterium != venue.market.end());
			CHECK(deuterium->production == 200.0);
			CHECK(deuterium->demand == 0.0);
			CHECK(deuterium->stock == 16);
			const auto pellets =
			    std::ranges::find(venue.market, "ItemFusionPellets", &MarketEntry::itemId);
			const bool refinery = venue.venueId == "VenueHiminbjorg" || venue.venueId == "VenueGimle" ||
			                      venue.venueId == "VenueDyflinn";
			REQUIRE(pellets != venue.market.end());
			CHECK(pellets->production == (refinery ? 8.0 : 0.0));
			CHECK(pellets->stock == (refinery ? 8 : 2));
			CHECK(pellets->regionId.empty() == !refinery);
		}
	for (const ItemSelection &item : trading.items)
	{
		CAPTURE(item.itemId);
		if (item.itemId == "ItemReactionMass" || item.itemId == "ItemFusionPellets" ||
		    item.itemId == "ItemDeuteriumPellets" || item.itemId == "ItemPulseUnits")
			continue;

		// Each venue trades an essential, which each region needs.
		if (needed(item.itemId))
		{
			for (const VenueDefinition &venue : trading.venues)
				CHECK(
				    std::ranges::find(venue.market, item.itemId, &MarketEntry::itemId) !=
				    venue.market.end());
			continue;
		}
		int made = 0;
		int wanted = 0;
		for (const VenueDefinition &venue : trading.venues)
			for (const MarketEntry &entry : venue.market)
				if (entry.itemId == item.itemId)
				{
					made += entry.production > 0.0 ? 1 : 0;
					wanted += entry.demand > 0.0 ? 1 : 0;
				}
		CHECK(made >= 1);
		CHECK(wanted >= 1);
		for (const VenueDefinition &venue : trading.venues)
			for (const MarketEntry &entry : venue.market)
				CHECK_FALSE(
				    (entry.itemId == item.itemId && entry.production > 0.0 && entry.demand > 0.0));
	}

	// The yards (W22b): the Port Authority's dry docks, serving each planet's port region with the
	// ships' fuels, pulse units among them, and its bulk goods; the pulse carrier docks there alone,
	// on their battleship pads, and the medium freighter at every venue.
	for (const VenueDefinition &venue : trading.venues)
	{
		CAPTURE(venue.venueId);
		CHECK(Manifest::Content::PadFits(content, venue.venueId, "HullPulseCarrier") == yards(venue));
		CHECK(Manifest::Content::PadFits(content, venue.venueId, "HullFreighterMedium"));
		if (!yards(venue))
			continue;
		CHECK(venue.operatorId == "OrganisationAlbaPortAuthority");
		CHECK(venue.lifeSupportCapacity == 15);
		const auto units = std::ranges::find(venue.market, "ItemPulseUnits", &MarketEntry::itemId);
		REQUIRE(units != venue.market.end());
		CHECK(units->production == 10000.0);
		CHECK(units->stock == 30000);
		const Jettison::Dock::PlatformLayout &layout = content.layouts.at(venue.layout);
		for (const Jettison::Dock::BerthLayout &berth : layout.berths)
		{
			CHECK(berth.features == std::vector<std::string>{"dry-dock"});
			CHECK(
			    Jettison::Dock::Fits(
			        content.padClasses, content.dockHulls.at("hull-pulse-carrier"), berth.berthClass) ==
			    (berth.berthClass == "battleship"));
		}
		CHECK(std::ranges::count_if(layout.berths, &Jettison::Dock::BerthLayout::display) == 2);
	}
	CHECK(std::ranges::count_if(trading.venues, yards) == 2);

	// Several independent regions on one planet: two ungoverned and two AI neighbours, served by one
	// station, and the Bronze project's region.
	const ScenarioDefinition &governance = content.scenarios.at("governance");
	int ungoverned = 0;
	int neighbours = 0;
	for (const RegionDefinition &region : governance.regions)
		if (region.planetId == "PlanetGlaukos")
			(region.governorId.empty() ? ungoverned : neighbours) += 1;
	CHECK(ungoverned == 2);
	CHECK(neighbours == 2);
	const auto forge = std::ranges::find(governance.venues, "VenueJorvik", &VenueDefinition::venueId);
	REQUIRE(forge != governance.venues.end());
	CHECK(forge->regions.size() == 4);
	const auto east =
	    std::ranges::find(governance.regions, "RegionGlaukosEast", &RegionDefinition::regionId);
	REQUIRE(east != governance.regions.end());
	REQUIRE(east->projects.size() == 1);
	CHECK(east->projects[0].projectId == "ProjectBronzeMetallurgy");
}


TEST_CASE("The Manifest mode cruises by acceleration, by occupants, and Astralis by its drives (D-090)")
{
	const Loaded loaded{kModDirectory};
	const Overlay none;
	const ContentSet manifest = LoadWith(none);
	const ContentSet astralis = LoadWith(none, "astralis");
	REQUIRE(!manifest.drives.empty());
	for (const auto &[name, drive] : astralis.drives)
	{
		CAPTURE(name);
		CHECK(drive == *loaded.registry.Find<Manifest::Space::CruiseDrive>(name));
		CHECK_FALSE(drive.profile);
	}

	// The starter and the compact carry one; the long-haul trader's occupants are open, so manned.
	const auto profile = [&](const ContentSet &content, std::string_view hull)
	{
		const Manifest::Space::CruiseDrive &drive = content.drives.at(std::string{hull});
		REQUIRE(drive.profile);
		return *drive.profile;
	};
	const double g = 9.80665;
	for (const std::string_view hull :
	     {"hull-lone-trader-starter", "hull-compact-single", "hull-trader-long-haul"})
	{
		CAPTURE(hull);
		const Jettison::Transit::MotionProfile manned = profile(manifest, hull);
		CHECK(manned.boostAcceleration == doctest::Approx(2.0 * g));
		CHECK(manned.boostSeconds == doctest::Approx(4.0 * 3600.0));
		CHECK(manned.sustainedAcceleration == doctest::Approx(g));
	}

	// A local trip, between two highports on opposite sides of one planet, is at 2 g throughout: the
	// boost lasts any trip under about a million kilometres.
	const Manifest::Space::CruiseDrive starter = manifest.drives.at("hull-lone-trader-starter");
	CHECK(
	    Manifest::Space::CruiseSeconds(starter, 8.4e7) ==
	    doctest::Approx(2.0 * std::sqrt(8.4e7 / (2.0 * g))));
	CHECK(
	    Manifest::Space::CruiseSeconds(starter, 1.0e9) ==
	    doctest::Approx(2.0 * std::sqrt(1.0e9 / (2.0 * g))));

	// A hull with no one aboard, 12 g throughout.
	const Overlay crewless;
	crewless.Put("defs/hulls/hull-lone-trader-starter.patch.yaml", "version: 1\noccupants: 0\n");
	const Jettison::Transit::MotionProfile unmanned =
	    profile(LoadWith(crewless), "hull-lone-trader-starter");
	CHECK(unmanned.boostAcceleration == doctest::Approx(12.0 * g));
	CHECK(unmanned.sustainedAcceleration == doctest::Approx(12.0 * g));
	CHECK(
	    Manifest::Space::CruiseSeconds({.profile = unmanned}, 3.8e11) ==
	    doctest::Approx(2.0 * std::sqrt(3.8e11 / (12.0 * g))));
}


TEST_CASE("Each hull docks at the highport on the pads its class and size fit (D-058, D-062)")
{
	namespace Dock = Jettison::Dock;
	const Loaded loaded{kModDirectory};
	Dock::BerthClasses classes;
	for (const std::string &name : loaded.registry.Names<Dock::BerthClassDefinition>())
		classes.emplace(name, *loaded.registry.Find<Dock::BerthClassDefinition>(name));
	CHECK(classes.size() == 11);
	const auto hull = [&](std::string_view id) -> const Dock::VehicleDefinition &
	{
		const auto *pHull = loaded.registry.Find<Dock::VehicleDefinition>(RegistryName(id));
		REQUIRE_MESSAGE(pHull != nullptr, id);
		return *pHull;
	};
	const Dock::VehicleDefinition &starter = hull("HullLoneTraderStarter");
	CHECK(starter.berthClass == "skiff");
	CHECK(
	    glm::vec3{starter.length, starter.beam, starter.height} == classes.at("skiff").largestVehicle);
	const auto *pLayout = loaded.registry.Find<Dock::PlatformLayout>("highport");
	REQUIRE(pLayout != nullptr);
	const auto pads = [&](const Dock::VehicleDefinition &docked)
	{
		std::size_t count = 0;
		for (const Dock::BerthLayout &pad : pLayout->berths)
			count += Dock::Fits(classes, docked, pad.berthClass) ? 1 : 0;
		return count;
	};

	// Eight skiff pads and twelve destroyer pads; a frigate is given a destroyer's.
	CHECK(pads(starter) == 20);
	CHECK(pads(hull("HullCompactSingle")) == 20);
	CHECK(pads(hull("HullTraderLongHaul")) == 12);

	// Each station's pads have poles on both long sides, on the deck, over the largest hull the pad
	// takes and clear of every pad, so of where any hull is landed.
	for (const std::string &name : loaded.registry.Names<Dock::PlatformLayout>())
	{
		CAPTURE(name);
		const auto &layout = *loaded.registry.Find<Dock::PlatformLayout>(name);
		const std::vector<Dock::Box> structure = Dock::Structure(layout);
		std::vector<std::pair<int, int>> sides(layout.berths.size());
		for (const Manifest::Content::PadPole &pole : Manifest::Content::PadPoles(layout, classes))
		{
			CAPTURE(pole.berth);
			const auto off = [&](const Dock::BerthLayout &pad)
			{ return glm::conjugate(Dock::BerthOrientation(pad)) * (pole.foot - pad.position); };
			const Dock::BerthLayout &own = layout.berths.at(pole.berth);
			(off(own).x < 0.0 ? sides[pole.berth].first : sides[pole.berth].second) += 1;
			CHECK(std::abs(off(own).y) < 1.0e-6);
			CHECK(pole.height > classes.at(own.berthClass).largestVehicle.z);
			CHECK(
			    std::ranges::any_of(
			        structure,
			        [&](const Dock::Box &box)
			        {
				        const glm::dvec3 out = glm::abs(pole.foot - box.centre) - box.size * 0.5;
				        return out.x <= 0.0 && out.z <= 0.0 && std::abs(out.y) < 1.0e-6;
			        }));
			for (const Dock::BerthLayout &pad : layout.berths)
			{
				const glm::dvec2 half = glm::dvec2{classes.at(pad.berthClass).berthSize} * 0.5;
				const glm::dvec3 beside = glm::abs(off(pad));
				CHECK((beside.y > 1.0 || beside.x - half.x > 2.99 || beside.z - half.y > 2.99));
			}
		}
		for (const auto &[left, right] : sides)
		{
			CHECK(left >= 1);
			CHECK(right >= 1);
		}
	}
}


TEST_CASE(
    "The stargates scenario joins every planet but Pylos's to a hub, and by moongates those of a "
    "system with stations")
{
	const Overlay none;
	const ContentSet content = LoadWith(none);
	const ScenarioDefinition &stargates = content.scenarios.at("stargates");
	CHECK(stargates.systems.size() == 4);
	const auto systemOf = [&](const std::string &planetId)
	{ return std::ranges::find(stargates.planets, planetId, &PlanetDefinition::planetId)->systemId; };
	std::map<std::string, int> gates;
	std::size_t moongates = 0;
	for (const LaneDefinition &lane : stargates.lanes)
	{
		if (systemOf(lane.fromPlanetId) == systemOf(lane.toPlanetId))
		{
			++moongates;
			continue;
		}
		for (const std::string &planetId : {lane.fromPlanetId, lane.toPlanetId})
			++gates[planetId];
	}
	CHECK(moongates == 8);
	CHECK(gates.at("PlanetPhestos") == 3);
	// Pylos's planet, which only a stargate pair reaches (L10), aside.
	CHECK(!gates.contains("PlanetPenelope"));
	CHECK(gates.size() + 1 == stargates.planets.size());
	CHECK(stargates.lanes.size() - moongates + 2 == stargates.planets.size());

	// One planet of each new system has no station yet, so no one to operate its gates.
	for (const PlanetDefinition &planet : stargates.planets)
	{
		if (planet.planetId == "PlanetPenelope")
		{
			CHECK(planet.gateOperatorId.empty());
			continue;
		}
		const auto main =
		    std::ranges::find(stargates.venues, planet.planetId, &VenueDefinition::planetId);
		CHECK(
		    (main == stargates.venues.end()) ==
		    (planet.planetId == "PlanetIphis" || planet.planetId == "PlanetZelia"));
		CHECK(
		    planet.gateOperatorId ==
		    (main == stargates.venues.end() ? std::string{} : main->operatorId));
	}

	constexpr std::string_view kPatch = "defs/scenarios/stargates.patch.yaml";
	CheckRefused(
	    kPatch,
	    "version: 1\nlanes: !merge=laneId\n  - {laneId: LanePhestosBriseis, transitSeconds: 60}\n",
	    "'LanePhestosBriseis' is moongates' and has a transit time of its own");
	CheckRefused(
	    kPatch,
	    "version: 1\nlanes: !merge=laneId\n  - {laneId: LaneZeliaCirce, fromGate: GateNowhere}\n",
	    "'LaneZeliaCirce' gate 'GateNowhere' is no jump point of planet 'PlanetZelia'");
	CheckRefused(
	    kPatch,
	    "version: 1\nlanes: !merge=laneId\n  - {laneId: LaneZeliaCirce, toPlanetId: PlanetNowhere}\n",
	    "'LaneZeliaCirce' planet 'PlanetNowhere' names nothing");
	CheckRefused(
	    kPatch,
	    "version: 1\nplanets: !merge=planetId\n  - {planetId: PlanetCirce, gateOperatorId: Nobody}\n",
	    "'PlanetCirce' gate operator 'Nobody' names no organisation");
	CheckRefused(
	    kPatch, "version: 1\nstarterVenues: [{venueId: VenueKaupangr}]\n",
	    "'VenueKaupangr' is no other venue that could be the starter venue");
}


TEST_CASE("A layout is held to room for its pads' light poles, as the docks are given them")
{
	const auto pads = [](int across)
	{
		return std::format(
		    "version: 2\nberths: !append\n  - {{class: skiff, position: [0, 30, 0], heading: [0, 0, "
		    "-1]}}\n  - {{class: skiff, position: [{}, 30, 5], heading: [0, 0, -1]}}\n",
		    across);
	};
	const std::string highport = "defs/stations/highport.patch.yaml";

	// The pads do not overlap, but a pole of the one stands in the other's way in.
	CheckRefused(
	    highport, pads(10),
	    "dock with its pads' light poles, Platform layout 'highport' berth 21 has the platform 0.1 m "
	    "over it, where its class needs 7.6 m");
	const Overlay clear;
	clear.Put(highport, pads(15));
	CHECK_NOTHROW((void)LoadWith(clear));
}


TEST_CASE("Each rule a scenario breaks is refused, naming the scenario and the entry")
{
	const std::string governance = "defs/scenarios/governance.patch.yaml";
	const std::string trading = "defs/scenarios/trading.patch.yaml";
	CheckRefused(
	    governance, "version: 1\ngameMode: hard\n",
	    "defs/scenarios/governance.yaml: Manifest.Scenario 'governance': gameMode 'hard' names no "
	    "game mode");
	CheckRefused(
	    trading, "version: 1\ngameMode: astralis\n",
	    "items 'ItemLime' is not one of mode 'astralis''s items");
	CheckRefused(
	    trading, "version: 1\nitems: !append [{itemId: ItemCopper}]\n",
	    "items selects 'ItemCopper' twice");
	CheckRefused(
	    "defs/game-modes/manifest.patch.yaml", "version: 1\nhulls: [{hullId: HullTraderLongHaul}]\n",
	    "starterHull 'HullLoneTraderStarter' is not one of mode 'manifest''s hulls");
	CheckRefused(trading, "version: 1\nbrokerTreasury: -1\n", "brokerTreasury must be in [0, 2^62]");
	CheckRefused(
	    trading, "version: 1\nopenShare: {least: 0.5, most: 0.1}\n",
	    "openShare needs least and most in [0, 1], least no more than most");
	CheckRefused(
	    "defs/tuning/balance.patch.yaml", "version: 1\nfrontier: {mostSystems: 0}\n",
	    "mostSystems in [1, 100]");
	CheckRefused(
	    trading, "version: 1\nsystems: !append [{systemId: SystemAlba}]\n",
	    "systems 'SystemAlba' is given twice");
	CheckRefused(
	    trading,
	    "version: 1\nplanets: !merge=planetId\n  - {planetId: PlanetPhestos, systemId: "
	    "SystemNowhere}\n",
	    "planets 'PlanetPhestos' system 'SystemNowhere' names nothing");
	CheckRefused(
	    trading,
	    "version: 1\nplanets: !append [{planetId: PlanetNowhere, systemId: SystemAlba, displayName: "
	    "Nowhere}]\n",
	    "planets 'PlanetNowhere' is no planet or moon of system 'SystemAlba'");
	CheckRefused(
	    trading,
	    "version: 1\nplanets: !merge=planetId\n  - {planetId: PlanetPhestos, systemId: SystemAlba}\n"
	    "venues: !append [{venueId: StarAlba, systemId: SystemAlba, operatorId: "
	    "OrganisationAlbaPortAuthority, layout: highport}]\n",
	    "venues 'StarAlba' is no station of system 'SystemAlba'");
	CheckRefused(
	    trading, "version: 1\nsystems: !append [{systemId: SystemFar}]\n",
	    "systems 'SystemFar' has no Space.StarSystem 'system-far' that resolves");
	CheckRefused(
	    "defs/systems/system-alba.patch.yaml",
	    "version: 1\nbodies: !merge=name\n  - {name: VenueBreidablik, parent: PlanetNowhere}\n",
	    "VenueBreidablik");
	CheckRefused(
	    "defs/systems/system-alba.patch.yaml",
	    "version: 1\nbodies: !merge=name\n  - {name: VenueBreidablik, parent: PlanetPhestos}\n",
	    "'VenueBreidablik' station does not orbit its planet 'PlanetBriseis'");
	CheckRefused(
	    "defs/systems/system-alba.patch.yaml",
	    "version: 1\nbodies: !merge=name\n  - {name: VenueBreidablik, layout: highport}\n",
	    "'VenueBreidablik' station names a layout of its own; the venue names it");
	CheckRefused(
	    "defs/drives/hull-compact-single.patch.yaml", "version: 1\nexponent: 2\n",
	    "hull-compact-single");
	CheckRefused(
	    trading,
	    "version: 1\ncivilisations: !merge=civilisationId\n  - {civilisationId: CivilisationPhestos, "
	    "ageId: "
	    "AgeNowhere}\n",
	    "civilisations 'CivilisationPhestos' age 'AgeNowhere' names nothing");
	CheckRefused(
	    trading,
	    "version: 1\norganisations: !merge=organisationId\n  - {organisationId: "
	    "OrganisationBriseisCouncil, "
	    "kind: ~}\n",
	    "organisations 'OrganisationBriseisCouncil' kind is required");

	// A need's good, a licensed one, what ships burn, one of no mode's, and one banned twice (L120).
	for (const std::string_view bans :
	     {"{itemId: ItemDrinkingWater}", "{itemId: ItemPulseUnits}", "{itemId: ItemReactionMass}",
	      "{itemId: ItemDeuteriumPellets}", "{itemId: ItemNowhere}",
	      "{itemId: ItemFurs}, {itemId: ItemFurs}"})
		CheckRefused(
		    trading,
		    std::format(
		        "version: 1\norganisations: !merge=organisationId\n  - {{organisationId: "
		        "OrganisationBriseisCouncil, bans: !append [{}]}}\n",
		        bans),
		    "which no polity may ban");

	const auto region = [](std::string_view fields)
	{
		return std::format(
		    "version: 1\nregions: !merge=regionId\n  - {{regionId: RegionBriseisCoast, {}}}\n", fields);
	};
	CheckRefused(
	    trading, region("planetId: PlanetNowhere"),
	    "'RegionBriseisCoast' planet 'PlanetNowhere' names nothing");
	CheckRefused(
	    trading, region("civilisationId: CivilisationNowhere"),
	    "'RegionBriseisCoast' civilisation 'CivilisationNowhere' names nothing");
	CheckRefused(
	    trading, region("governorId: OrganisationNowhere"),
	    "'RegionBriseisCoast' governor 'OrganisationNowhere' names no organisation");
	CheckRefused(trading, region("population: -1"), "'RegionBriseisCoast' population must be finite");
	CheckRefused(trading, region("publicFunds: -1"), "'RegionBriseisCoast' funds must be in [0, 2^62]");
	CheckRefused(
	    trading, region("employerFunds: -1"), "'RegionBriseisCoast' funds must be in [0, 2^62]");
	CheckRefused(
	    trading, region("householdFunds: 4611686018427387905"),
	    "'RegionBriseisCoast' funds must be in [0, 2^62]");
	const auto phestos = [](std::string_view market)
	{
		return std::format(
		    "version: 1\nvenues: !merge=venueId\n  - venueId: VenueKaupangr\n    market: {}\n", market);
	};
	CheckRefused(
	    trading, phestos("!merge=itemId\n      - {itemId: ItemCopper, regionId: ''}"),
	    "'VenueKaupangr' market 'ItemCopper' production names no region");
	CheckRefused(
	    trading, phestos("!merge=itemId\n      - {itemId: ItemCopper, regionId: RegionBriseisCoast}"),
	    "'VenueKaupangr' market 'ItemCopper' region 'RegionBriseisCoast' is not one it serves");

	// Every region trades the essentials, at the least (W04).
	CheckRefused(
	    trading,
	    phestos("[{itemId: ItemCopper, regionId: RegionPhestosHighlands, production: 2, stock: 1}]"),
	    "'VenueKaupangr' serves a region but trades no 'ItemRice', which 'NeedStapleFood' needs");
	CheckRefused(
	    trading, region("health: 101"),
	    "'RegionBriseisCoast' health and happiness must be in [0, 100]");
	CheckRefused(
	    trading, region("skills: [{skillId: SkillNowhere}]"),
	    "'RegionBriseisCoast' skill 'SkillNowhere' at rank 1 names nothing");
	CheckRefused(
	    trading,
	    region(
	        "facilities: [{facilityId: FacilityA, kind: Workshop}, {facilityId: FacilityA, kind: "
	        "Workshop}]"),
	    "regions 'FacilityA' is given twice");
	CheckRefused(
	    trading, region("facilities: [{facilityId: FacilityA}]"),
	    "'RegionBriseisCoast' facility 'FacilityA' kind is required");

	const auto east = [](std::string_view fields)
	{
		return std::format(
		    "version: 1\nregions: !merge=regionId\n  - {{regionId: RegionGlaukosEast, {}}}\n", fields);
	};
	CheckRefused(
	    governance, east("projects: [{projectId: ProjectNowhere}]"),
	    "'RegionGlaukosEast' project 'ProjectNowhere' names no project");
	CheckRefused(
	    governance, east("skills: []"),
	    "'RegionGlaukosEast' project 'ProjectBronzeMetallurgy' requires 'SkillSmelting' at rank 1, "
	    "which the region does not know");

	// Each project may need what one before it teaches, and not what one after it does.
	const auto queue = [&east](std::string_view first, std::string_view second)
	{
		return east(
		    std::format("skills: [], projects: [{{projectId: {}}}, {{projectId: {}}}]", first, second));
	};
	CheckRefused(
	    governance, queue("ProjectBronzeMetallurgy", "ProjectSmeltersGuild"),
	    "'RegionGlaukosEast' project 'ProjectBronzeMetallurgy' requires 'SkillSmelting' at rank 1, "
	    "which the region does not know");
	const Overlay taught;
	taught.Put(governance, queue("ProjectSmeltersGuild", "ProjectBronzeMetallurgy"));
	CHECK_NOTHROW((void)LoadWith(taught));
	CheckRefused(
	    governance,
	    east(
	        "facilities: [{facilityId: FacilityGlaukosEastWorkshop, kind: Workshop, operational: "
	        "false}]"),
	    "'RegionGlaukosEast' project 'ProjectBronzeMetallurgy' needs its facility operational");

	// The tin is Cassiopea's: without it the project has no supplier.
	CheckRefused(
	    governance,
	    "version: 1\nvenues: !merge=venueId\n  - {venueId: VenueDyflinn, market: [{itemId: "
	    "ItemTin, "
	    "production: 0}]}\n",
	    "'RegionGlaukosEast' project 'ProjectBronzeMetallurgy' needs 'ItemTin', which no venue "
	    "produces");

	// Nor may a good wait on itself (L50): bronze on a project that takes bronze, or copper and bronze
	// each on the other, unless another station makes one of them from the land.
	CheckRefused(
	    "defs/tuning/balance.patch.yaml",
	    "version: 1\nprojects: !merge=projectId\n  - {projectId: ProjectBronzeMetallurgy, inputs: "
	    "[{itemId: ItemBronze, totes: 1}]}\n",
	    "'RegionGlaukosEast' makes 'ItemBronze' from 'ItemBronze', which cannot be made before it");
	const std::string melted = "version: 1\nrecipes: !append\n  - {recipeId: RecipeMelted, inputs: "
	                           "[{itemId: ItemBronze, totes: "
	                           "1}], outputs: [{itemId: ItemCopper, totes: 1}]}\n";
	const auto melting = [](std::string_view elsewhere)
	{
		return std::format(
		    "version: 1\nvenues: !merge=venueId\n  - {{venueId: VenueJorvik, market: !merge=itemId "
		    "[{{itemId: ItemCopper, recipeId: RecipeMelted}}]}}\n{}",
		    elsewhere);
	};
	CheckRefused(
	    {{"defs/tuning/balance.patch.yaml", melted}, {governance, melting("")}},
	    "'RegionGlaukosEast' makes 'ItemCopper' from 'ItemBronze', which cannot be made before it");
	const Overlay supplied;
	supplied.Put("defs/tuning/balance.patch.yaml", melted);
	supplied.Put(
	    governance,
	    melting(
	        "  - {venueId: VenueDyflinn, market: !merge=itemId [{itemId: ItemCopper, regionId: "
	        "RegionCassiopeaLowlands, production: 1}]}\n"));
	CHECK_NOTHROW((void)LoadWith(supplied));

	CheckRefused(
	    trading, "version: 1\nstarterHull: HullNowhere\n", "starterHull 'HullNowhere' names no hull");
	CheckRefused(trading, "version: 1\nstarterHull: ''\n", "starterHull is required");
	CheckRefused(
	    trading, "version: 1\nstarterVenue: VenueNowhere\n",
	    "starterVenue 'VenueNowhere' names none of the scenario's venues");


	const std::string farSystem = "defs/systems/system-far.yaml";

	// A second system of the trading scenario's, a planet and a station in it.
	const std::string far =
	    "version: 1\nname: SystemFar\nbodies:\n  - {name: StarFar, kind: Star, radius: 7e8, "
	    "gravitationalParameter: 1.3e20}\n  - {name: PlanetFar, kind: Planet, parent: StarFar, radius: "
	    "6e6, gravitationalParameter: 4e14, orbit: {semiMajorAxis: 1e11}}\n  - {name: "
	    "VenueBreidablik, kind: Station, parent: PlanetFar, radius: 763, orbit: {semiMajorAxis: "
	    "4.2e7}}\n";
	const auto venue = [](std::string_view fields)
	{
		return std::format(
		    "version: 1\nvenues: !merge=venueId\n  - {{venueId: VenueBreidablik, {}}}\n", fields);
	};
	CheckRefused(
	    trading, "version: 1\nvenues: !append [{venueId: VenueBreidablik}]\n",
	    "venues 'VenueBreidablik' is given twice");
	CheckRefused(
	    trading, venue("systemId: SystemNowhere"),
	    "'VenueBreidablik' system 'SystemNowhere' names nothing");

	// What a station starts with (D-206): yard skills, each once, within its tiers and with what it
	// requires; and nothing at a port site, which has no station.
	for (const std::string_view upgrades :
	     {"{skillId: SkillNothing, rank: 1}", "{skillId: SkillShipCargoHolds, rank: 1}",
	      "{skillId: SkillYardOutfitting, rank: 0}", "{skillId: SkillYardOutfitting, rank: 4}",
	      "{skillId: SkillYardDrydock, rank: 1}",
	      "{skillId: SkillYardOutfitting, rank: 1}, {skillId: SkillYardOutfitting, rank: 1}"})
		CheckRefused(
		    trading, venue(std::format("upgrades: [{}]", upgrades)),
		    "'VenueBreidablik' upgrades are not of the mode's yard skills");
	CheckRefused(
	    "defs/scenarios/governance.patch.yaml",
	    "version: 1\nvenues: !merge=venueId\n  - {venueId: VenueGlaukosNorthPort, upgrades: [{skillId: "
	    "SkillYardOutfitting, rank: 1}]}\n",
	    "'VenueGlaukosNorthPort' is a site, whose station starts with no upgrades");
	CheckRefused(
	    {{trading,
	      "version: 1\nsystems: !append [{systemId: SystemFar}]\nplanets: !append [{planetId: "
	      "PlanetFar, "
	      "systemId: SystemFar}]\nvenues: !merge=venueId\n  - {venueId: VenueBreidablik, planetId: "
	      "PlanetFar}\n"},
	     {farSystem, far}},
	    "'VenueBreidablik' planet 'PlanetFar' is not in its system");
	CheckRefused(
	    trading, venue("operatorId: OrganisationNowhere"),
	    "'VenueBreidablik' operator 'OrganisationNowhere' names no organisation");
	CheckRefused(trading, venue("layout: nowhere"), "'VenueBreidablik' layout 'nowhere' names nothing");
	CheckRefused(
	    trading, venue("lifeSupportCapacity: -1"),
	    "'VenueBreidablik' lifeSupportCapacity must not be below 0");
	CheckRefused(
	    trading, venue("haulersPerGood: 0"), "'VenueBreidablik' haulersPerGood must be above 0");
	CheckRefused(
	    trading,
	    venue("market: !merge=itemId [{itemId: ItemBasicMedicalSupplies, recipeId: RecipeBronze}]"),
	    "market 'ItemBasicMedicalSupplies' recipe 'RecipeBronze' is not one it makes the item alone "
	    "by");
	CheckRefused(
	    trading, venue("regions: [{regionId: RegionNowhere}]"),
	    "'VenueBreidablik' region 'RegionNowhere' names nothing");
	CheckRefused(
	    trading, venue("regions: [{regionId: RegionBriseisCoast}, {regionId: RegionBriseisCoast}]"),
	    "'VenueBreidablik' serves 'RegionBriseisCoast' twice");
	CheckRefused(
	    {{trading,
	      "version: 1\nsystems: !append [{systemId: SystemFar}]\nvenues: !merge=venueId\n  - {venueId: "
	      "VenueBreidablik, systemId: SystemFar, planetId: ''}\n"},
	     {farSystem, far}},
	    "'VenueBreidablik' region 'RegionBriseisCoast' is not on its planet");

	// A port serves the regions of its own planet, not another in its system.
	CheckRefused(
	    {{trading, venue("planetId: PlanetPhestos")},
	     {"defs/scenarios/stargates.patch.yaml", venue("planetId: PlanetPhestos")},
	     {"defs/systems/system-alba.patch.yaml",
	      "version: 1\nbodies: !merge=name\n  - {name: VenueBreidablik, parent: PlanetPhestos}\n"}},
	    "'VenueBreidablik' region 'RegionBriseisCoast' is not on its planet");
	CheckRefused(
	    trading, venue("market: [{itemId: ItemBread}]"),
	    "'VenueBreidablik' market item 'ItemBread' is not a scenario item");
	CheckRefused(
	    trading, venue("market: [{itemId: ItemSalt}, {itemId: ItemSalt}]"),
	    "'VenueBreidablik' market lists 'ItemSalt' twice");
	CheckRefused(
	    trading, venue("market: [{itemId: ItemSalt, production: -1}]"),
	    "'VenueBreidablik' market 'ItemSalt' rates must be finite and not below 0");
	CheckRefused(
	    trading, venue("market: [{itemId: ItemSalt, stock: 40000000001}]"),
	    "'VenueBreidablik' market 'ItemSalt' stock is more than a warehouse holds, 40000000000 "
	    "totes");

	// A grant's hull flies and fits a pad of its venue (W22b).
	CheckRefused(
	    trading,
	    "version: 1\ngrants: !merge=grantId\n  - {grantId: GrantPulseCarrier, venueId: "
	    "VenueKaupangr}\n",
	    "'GrantPulseCarrier' hull 'HullPulseCarrier' fits no pad of venue 'VenueKaupangr'");
	CheckRefused(
	    trading,
	    "version: 1\ngrants: !merge=grantId\n  - {grantId: GrantPulseCarrier, hullId: HullHauler}\n",
	    "'GrantPulseCarrier' hull 'HullHauler' names no hull with a mass to fly with");
	CheckRefused(
	    trading,
	    "version: 1\ngrants: !merge=grantId\n  - {grantId: GrantPulseCarrier, price: 2999999}\n",
	    "'GrantPulseCarrier' price must not be below what its hull is sold back for");

	// The starter venue must be an operational public station that docks the starter and has life
	// support to spare (D-047, D-089); each lack alone refuses it. Its operator is one of the
	// scenario's organisations, none a player's, so it is neutral.
	constexpr std::string_view kNotStarter =
	    "starterVenue 'VenueKaupangr' must be an operational public station that docks "
	    "'HullLoneTraderStarter' with life support to spare";
	for (const std::string_view lack :
	     {"public: false", "operational: false", "lifeSupportCapacity: 0"})
	{
		CAPTURE(lack);
		CheckRefused(
		    trading,
		    std::format(
		        "version: 1\nvenues: !merge=venueId\n  - {{venueId: VenueKaupangr, {}}}\n", lack),
		    kNotStarter);
	}

	// A layout whose only pad is of a class the starter does not fit, by size though not by rank.
	CheckRefused(
	    {{"defs/pads/tender.yaml",
	      "version: 2\nrank: 0\nlargestVehicle: [5, 3, 1]\nberthSize: [4, 6]\n"},
	     {"defs/stations/tender-dock.yaml",
	      "version: 2\ndisplayName: Tender dock\ndecks: [{centre: [0, 0, 0], size: [40, 10, 40]}]\n"
	      "berths: [{class: tender, position: [0, 5, 0]}]\n"},
	     {trading, "version: 1\nvenues: !merge=venueId\n  - {venueId: VenueKaupangr, layout: "
	               "tender-dock}\n"},
	     {"defs/tuning/balance.patch.yaml",
	      "version: 1\ncharges: {padClasses: !append [{padClass: tender}]}\n"}},
	    kNotStarter);

	// The scenario's traders take a pad and a connection each and leave a player one: four leave a
	// starter of four connections none.
	std::string traders = "version: 1\nvenues: !merge=venueId\n  - {venueId: VenueKaupangr, "
	                      "lifeSupportCapacity: 4}\ntraders:\n";
	for (const std::string_view trader : {"Nia", "Oto", "Pim", "Quy"})
		traders +=
		    std::format("  - {{principalId: {0}, displayName: {0}, companyName: {0} Co}}\n", trader);
	CheckRefused(trading, traders, kNotStarter);
	CheckRefused(
	    trading,
	    "version: 1\ntraders:\n  - {principalId: Nia, displayName: Nia, companyName: Nia Co}\n"
	    "  - {principalId: Nia, displayName: Nia, companyName: Nia Co}\n",
	    "traders 'Nia' is given twice");
}


TEST_CASE("A hosted scenario's ships breathe and burn items of its mode, which a sandbox mode may omit")
{
	// A good defined in full that the mode leaves out: the whole registry has it, but a hosted game
	// finds a ship's supplies among its mode's items.
	const std::pair<std::string_view, std::string_view> bottled{
	    "defs/items/item-bottled-oxygen.yaml",
	    "version: 1\nitemId: ItemBottledOxygen\ncategoryId: CategoryLifeSupport\nageId: AgeIndustrial\n"
	    "displayName: Bottled oxygen\nunitsPerCubicMetre: 1026\nbasePrice: \"0.26\"\nunitType: "
	    "Kilogram\ndensity: 1.14\npackFactor: 0.9\n"};
	const std::pair<std::string_view, std::string_view> breathed{
	    "defs/tuning/balance.patch.yaml",
	    "version: 1\nlifeSupport: {oxygenItemId: ItemBottledOxygen}\n"};
	CheckRefused(
	    {bottled, breathed},
	    "Manifest.Scenario 'governance': lifeSupport.oxygenItemId 'ItemBottledOxygen', the balance "
	    "tuning's, is not one of mode 'manifest''s items");
	CheckRefused(
	    {bottled,
	     {"defs/drive-classes/drive-torch.patch.yaml",
	      "version: 1\npelletItemId: ItemBottledOxygen\n"}},
	    "starterHull 'HullLoneTraderStarter' burns 'ItemBottledOxygen', which is not one of mode "
	    "'manifest''s items");
	const std::pair<std::string_view, std::string_view> burned{
	    "defs/drive-classes/drive-pulse.patch.yaml", "version: 1\npelletItemId: ItemBottledOxygen\n"};
	CheckRefused(
	    {bottled, burned},
	    "gameMode sells 'HullPulseCarrier', which burns 'ItemBottledOxygen', not one "
	    "of mode 'manifest''s items");
	CheckRefused(
	    {bottled, burned, {"defs/hulls/hull-pulse-carrier.patch.yaml", "version: 1\nprice: ~\n"}},
	    "grants 'GrantPulseCarrier' hull 'HullPulseCarrier' burns 'ItemBottledOxygen', which is not "
	    "one of mode 'manifest''s items");

	// Selected, it replaces the shipped oxygen; Astralis hosts no scenario and need not select it.
	const Overlay overlay;
	for (const auto &[path, text] : {bottled, breathed})
		overlay.Put(std::string{path}, std::string{text});
	overlay.Put(
	    "defs/game-modes/manifest.patch.yaml",
	    "version: 1\nitems: !append [{itemId: ItemBottledOxygen}]\n");
	const ContentSet content = LoadWith(overlay);
	CHECK(FindItem(content, content.tuning.lifeSupport.oxygenItemId) != nullptr);
	const ContentSet astralis = LoadWith(overlay, "astralis");
	CHECK(FindItem(astralis, astralis.tuning.lifeSupport.oxygenItemId) == nullptr);
}


TEST_CASE("Two systems' bodies of one name each take their own lanes to a venue of a third")
{
	const Overlay overlay;
	const auto moon = [](std::string_view planet)
	{
		return std::format(
		    "version: 1\nbodies: !append\n  - {{name: MoonEcho, kind: Moon, parent: {}, radius: 1.7e6, "
		    "gravitationalParameter: 4.9e12, orbit: {{semiMajorAxis: 3.8e8}}}}\n",
		    planet);
	};
	overlay.Put("defs/systems/system-tiryns.patch.yaml", moon("PlanetAriadne"));
	overlay.Put("defs/systems/system-undina.patch.yaml", moon("PlanetKeleos"));
	Jettison::Vfs::FileSystem files;
	files.AddMount({"base", kModDirectory});
	files.AddMount({"overlay", overlay.Directory()});
	Jettison::Sim::DefinitionRegistry registry{files};
	const ContentSet content = LoadScenario(registry, "stargates");
	for (const std::string_view systemId : {"SystemTiryns", "SystemUndina"})
	{
		CAPTURE(systemId);
		const auto system = static_cast<std::size_t>(content.galaxy.Find(systemId));
		const std::vector<Jump> *pRoute = RouteTo(content, system, "MoonEcho", "VenueKaupangr");
		REQUIRE(pRoute != nullptr);
		CHECK(pRoute->size() == 1);
		CHECK(pRoute->front().system == system);
	}
}


TEST_CASE(
    "Every scenario's galaxy is checked, lanes or none, whichever is selected, naming the scenario")
{
	const Overlay overlay;
	overlay.Put("defs/scenarios/governance.patch.yaml", "version: 1\ntollPerLightYear: -1\n");
	Jettison::Vfs::FileSystem files;
	files.AddMount({"base", kModDirectory});
	files.AddMount({"overlay", overlay.Directory()});
	for (const std::string_view selected : {"stargates", "governance"})
	{
		CAPTURE(selected);
		Jettison::Sim::DefinitionRegistry registry{files};
		CHECK_THROWS_WITH_AS(
		    (void)LoadScenario(registry, selected),
		    doctest::Contains(
		        "defs/scenarios/governance.yaml: Manifest.Scenario 'governance': galaxy Galaxy "
		        "'Scenario': has a negative toll per light year (from base, overlay (patch))"),
		    ContentError);
	}
}


TEST_CASE(
    "A refusal names only the layers the registry read: the topmost whole file and patches above it")
{
	const Overlay patched;
	patched.Put("defs/ages/age-stone.patch.yaml", "version: 1\ndisplayName: Flint\n");
	const Overlay replaced;
	replaced.Put("defs/ages/age-stone.yaml", "version: 1\nageId: AgeStone\n");
	const Overlay repatched;
	repatched.Put("defs/ages/age-stone.patch.yaml", "version: 1\ndescription: Old\n");
	const std::array<Jettison::Vfs::Mount, 4> sources{
	    {{"base", kModDirectory},
	     {"patched", patched.Directory()},
	     {"replaced", replaced.Directory()},
	     {"repatched", repatched.Directory()}}};
	CHECK_THROWS_WITH_AS(
	    (void)LoadContent(sources, "manifest"),
	    "defs/ages/age-stone.yaml: Manifest.Age 'AgeStone': displayName is required "
	    "(from replaced, repatched (patch))",
	    ContentError);
}


TEST_CASE("A hull's stats are a map, patched by stat, and every stat has its name")
{
	Overlay overlay;
	overlay.Put(
	    "defs/hulls/hull-trader-long-haul.patch.yaml",
	    "version: 1\nbaseStats: {CargoVolume: 1000, GunRear: ~}\n");
	const ContentSet content = LoadWith(overlay);
	const auto trader = std::ranges::find(
	    content.hulls, std::string{"HullTraderLongHaul"}, &Manifest::Content::ShipClassSpec::hullId);
	REQUIRE(trader != content.hulls.end());
	CHECK(trader->baseStats.at(Manifest::Core::EffectStat::CargoVolume) == 1000.0);
	CHECK(trader->baseStats.at(Manifest::Core::EffectStat::ShieldFront) == 120.0);
	CHECK_FALSE(trader->baseStats.contains(Manifest::Core::EffectStat::GunRear));

	// Each stat is registered under its row's key, which a file names it by.
	RegisterTypes();
	for (const Manifest::Core::StatInfo &info : Manifest::Core::kStatTable)
		CHECK(Jettison::Reflect::EnumName(info.stat) == info.key);
}


TEST_CASE("A record that does not read is refused by the registry: a version, a field, an orphan patch")
{
	const auto refused = [](std::string_view path, std::string_view text)
	{
		const Overlay overlay;
		overlay.Put(std::string{path}, text);
		CHECK_THROWS_AS((void)LoadWith(overlay), FormatError);
	};
	refused("defs/ages/age-stone.yaml", "version: 2\nageId: AgeStone\ndisplayName: Stone\n");
	refused("defs/ages/age-stone.patch.yaml", "version: 1\ncolour: grey\n");
	refused("defs/ages/age-golden.patch.yaml", "version: 1\ndisplayName: Golden\n");
}


TEST_CASE("A later layer's whole file replaces a record, and a patch merges into it")
{
	const Overlay overlay;
	overlay.Put("defs/ages/age-stone.yaml", "version: 1\nageId: AgeStone\ndisplayName: Flint\n");
	overlay.Put("defs/items/item-copper.patch.yaml", "version: 1\nbasePrice: \"12.25\"\n");
	overlay.Put(
	    "defs/game-modes/astralis.patch.yaml", "version: 1\nitems: !append [{itemId: ItemSilver}]\n");
	const ContentSet manifest = LoadWith(overlay);
	CHECK(manifest.ages.front().displayName == "Flint");
	CHECK(manifest.ages.front().description.empty());
	const auto copper = std::find_if(
	    manifest.gameMode.items.begin(), manifest.gameMode.items.end(),
	    [](const Manifest::Core::ItemNode &item) { return item.itemId == "ItemCopper"; });
	REQUIRE(copper != manifest.gameMode.items.end());
	CHECK(copper->basePrice == "12.25");
	CHECK(copper->displayName == "Copper");

	const ContentSet astralis = LoadWith(overlay, "astralis");
	CHECK(astralis.gameMode.items.back().itemId == "ItemSilver");
}


TEST_CASE("A type's migrations bring an earlier file, and an earlier patch, to its version")
{
	const DefinitionType widgets = WidgetType();
	const Overlay overlay;
	overlay.Put("widgets/small.yaml", "version: 1\nwidgetId: small\nwidth: 3\n");
	overlay.Put("widgets/large.yaml", "version: 2\nwidgetId: large\nsize: 8\n");
	overlay.Put("widgets/large.patch.yaml", "version: 1\nwidth: 9\n");
	overlay.Put("widgets/plain.yaml", "version: 2\nwidgetId: plain\nsize: 5\n");
	overlay.Put("widgets/plain.patch.yaml", "version: 1\nwidgetId: plain\n");

	Jettison::Vfs::FileSystem files;
	files.AddMount({"test", overlay.Directory()});
	Jettison::Sim::DefinitionRegistry registry{files};
	LoadDefinitions(registry, {&widgets, 1});
	CHECK(registry.Find<Widget>("small")->size == 3);
	CHECK(registry.Find<Widget>("large")->size == 9);
	CHECK(registry.Find<Widget>("plain")->size == 5);

	overlay.Put("widgets/future.yaml", "version: 3\nwidgetId: future\nsize: 1\n");
	CHECK_THROWS_AS(LoadDefinitions(registry, {&widgets, 1}), FormatError);
	CHECK(registry.Find<Widget>("small")->size == 3);
}


TEST_CASE("A price keeps its authored text")
{
	const Loaded loaded{kModDirectory};

	// Authored unquoted as 5.0: a float on the way would have made it "5".
	CHECK(Get<Manifest::Core::ItemNode>(loaded, "ItemWine").basePrice == "5.0");
}


TEST_CASE("Every record reads back as it is written")
{
	const Loaded loaded{kModDirectory};
	for (const DefinitionType &definition : DefinitionTypes())
	{
		for (const std::string &name : loaded.registry.Names(definition.type))
		{
			CAPTURE(name);
			const entt::meta_any &record = *loaded.registry.Find(definition.type, name);
			const Jettison::Serialise::FormatVersion version = definition.migrations.Current();
			const std::string text = Jettison::Serialise::YamlArchive::Write(record, version);
			const entt::meta_any read =
			    Jettison::Serialise::YamlArchive::Read(text, definition.type, version);
			CHECK(
			    Jettison::Serialise::BinaryArchive::Write(read, version) ==
			    Jettison::Serialise::BinaryArchive::Write(record, version));
		}
	}
}


TEST_CASE("A record under a name its ID does not give is refused")
{
	const Overlay overlay;
	overlay.Put("defs/ages/age-golden.yaml", "version: 1\nageId: AgeStone\ndisplayName: Golden Age\n");
	CHECK_THROWS_AS(Loaded(kModDirectory, overlay.Directory()), FormatError);
}


TEST_CASE("A patch's null gives the field its default, and a whole file's null is refused")
{
	{
		const Overlay overlay;
		overlay.Put("defs/skills/skill-mining.patch.yaml", "version: 1\ndescription: ~\n");
		const Loaded loaded{kModDirectory, overlay.Directory()};
		const auto &mining = Get<Manifest::Core::SkillNode>(loaded, "SkillMining");
		CHECK(mining.description.empty());
		CHECK(mining.maxTiers == 5);
	}
	{
		const Overlay overlay;
		overlay.Put(
		    "defs/skills/skill-mining.yaml", "version: 1\nskillId: SkillMining\ntargetEffectID: ~\n");
		CHECK_THROWS_AS(Loaded(kModDirectory, overlay.Directory()), FormatError);
	}
}


TEST_CASE("A field a record leaves out keeps the schema's default")
{
	const Overlay overlay;
	overlay.Put("defs/skills/skill-mining.yaml", "version: 1\nskillId: SkillMining\n");
	const Loaded loaded{kModDirectory, overlay.Directory()};
	const auto &mining = Get<Manifest::Core::SkillNode>(loaded, "SkillMining");
	CHECK(mining.nodeType == Manifest::Core::NodeType::Skill);
	CHECK(mining.maxTiers == 1);
	CHECK(mining.resourceCostPerTier == 1);
	CHECK(mining.requiredSkills.empty());
	CHECK(mining.targetEffectID.empty());
	CHECK(mining.gridX == 0.0f);
}


TEST_CASE("The directory and the pack give the same manifest, and so the same fingerprint")
{
	const ContentIdentity directory = BuildContentIdentity(Loaded{kModDirectory}.registry, {});
	const ContentIdentity pack = BuildContentIdentity(Loaded{MANIFEST_MOD_PACK}.registry, {});
	CHECK(directory.manifest == pack.manifest);
	CHECK(directory.fingerprint == pack.fingerprint);
	CHECK(directory.fingerprint != 0);
	CHECK(BuildContentIdentity(Loaded{kModDirectory}.registry, {}).manifest == directory.manifest);
}


TEST_CASE("A changed price, a reordered selection or an unselected definition changes the manifest")
{
	const ContentIdentity base = BuildContentIdentity(Loaded{kModDirectory}.registry, {});
	const auto identity = [](std::string_view path, std::string_view text)
	{
		const Overlay overlay;
		overlay.Put(std::string{path}, text);
		return BuildContentIdentity(Loaded{kModDirectory, overlay.Directory()}.registry, {});
	};

	const ContentIdentity price =
	    identity("defs/items/item-copper.patch.yaml", "version: 1\nbasePrice: \"10.5\"\n");
	CHECK(price.manifest != base.manifest);
	CHECK(price.fingerprint != base.fingerprint);

	const ContentIdentity order = identity(
	    "defs/game-modes/astralis.patch.yaml",
	    "version: 1\nitems: [{itemId: ItemSilver}, {itemId: ItemGold}]\n");
	CHECK(order.manifest != base.manifest);
	CHECK(
	    order.manifest != identity(
	                          "defs/game-modes/astralis.patch.yaml",
	                          "version: 1\nitems: [{itemId: ItemGold}, {itemId: ItemSilver}]\n")
	                          .manifest);

	const ContentIdentity added =
	    identity("defs/ages/age-golden.yaml", "version: 1\nageId: AgeGolden\ndisplayName: Golden\n");
	CHECK(added.manifest != base.manifest);

	// What a refusal names: the first definition held otherwise, or by one alone, or the scenario.
	CHECK(FirstDifference(base.manifest, base.manifest).empty());
	CHECK(FirstDifference(base.manifest, price.manifest) == "Manifest.Item item-copper");
	CHECK(
	    FirstDifference(base.manifest, added.manifest) ==
	    "Manifest.Age age-golden, which only this content has");
	CHECK(
	    FirstDifference(added.manifest, base.manifest) ==
	    "Manifest.Age age-golden, which only the world's content has");
	CHECK(
	    FirstDifference(
	        base.manifest, BuildContentIdentity(Loaded{kModDirectory}.registry, "trading").manifest) ==
	    "the scenario");
}


TEST_CASE("A cubic metre holds an item's units per cubic metre, a finite amount above 0 in every unit")
{
	const Overlay none;
	const ContentSet content = LoadWith(none);
	std::set<Manifest::Core::TradeUnit> units;
	for (const Manifest::Core::ItemNode &item : content.gameMode.items)
	{
		CAPTURE(item.itemId);
		units.insert(item.unitType.value());
		CHECK(std::isfinite(item.unitsPerCubicMetre));
		CHECK(item.unitsPerCubicMetre > 0.0);
	}
	CHECK(units.size() >= 5);

	// Copper by the tonne, 7.616 to the packed cubic metre: the starter's 160 totes hold 152.32 t.
	const auto copper = std::ranges::find(
	    content.gameMode.items, std::string{"ItemCopper"}, &Manifest::Core::ItemNode::itemId);
	REQUIRE(copper != content.gameMode.items.end());
	CHECK(copper->unitsPerCubicMetre == 7.616);
}


TEST_CASE("An item, a hull and a venue are found by ID, and the selected scenario is read or refused")
{
	const Overlay none;
	ContentSet content = LoadWith(none);
	const Manifest::Core::ItemNode *pCopper = FindItem(content, "ItemCopper");
	REQUIRE(pCopper != nullptr);
	CHECK(pCopper->itemId == "ItemCopper");
	CHECK(UnitsPerTote(*pCopper) == 7.616 / 8.0);
	CHECK(PackedKilogramsPerCubicMetre(*pCopper) == pCopper->density * pCopper->packFactor * 1000.0);
	CHECK(FindItem(content, "ItemNothing") == nullptr);
	const Manifest::Content::ShipClassSpec *pHull = FindHull(content, "HullFreighterMedium");
	REQUIRE(pHull != nullptr);
	CHECK(pHull->hullId == "HullFreighterMedium");
	CHECK(FindHull(content, "HullNothing") == nullptr);

	// With none selected there is no scenario and no venue.
	const std::string venueId = content.scenarios.at("trading").venues.front().venueId;
	content.scenario.clear();
	CHECK_THROWS_AS(SelectedScenario(content), std::invalid_argument);
	CHECK(FindVenue(content, venueId) == nullptr);

	content.scenario = "trading";
	CHECK(&SelectedScenario(content) == &content.scenarios.at("trading"));
	const VenueDefinition *pVenue = FindVenue(content, venueId);
	REQUIRE(pVenue != nullptr);
	CHECK(pVenue->venueId == venueId);
	CHECK(FindVenue(content, "VenueNothing") == nullptr);
}


TEST_CASE(
    "A content set grows by the systems a world generates, in their order, and by their port sites")
{
	Jettison::Vfs::FileSystem files;
	files.AddMount({"base", kModDirectory});
	Jettison::Sim::DefinitionRegistry registry{files};
	const ContentSet base = LoadScenario(registry, "stargates");
	ContentSet content = base;
	const ScenarioDefinition &scenario = SelectedScenario(content);
	const auto model = std::ranges::find_if(
	    scenario.venues, [](const VenueDefinition &venue) { return !venue.site.empty(); });
	REQUIRE(model != scenario.venues.end());
	const VenueDefinition site = *model;

	// Two systems as the scenario's first is, a station over each one's planet, the tenth given first.
	const auto generated = [&](const std::string &count, double x)
	{
		const Manifest::Space::StarSystem &first = base.systems.front();
		const auto of = [&](Manifest::Space::BodyKind kind)
		{ return *std::ranges::find(first.bodies, kind, &Manifest::Space::Body::kind); };
		Manifest::Space::Body star = of(Manifest::Space::BodyKind::Star);
		Manifest::Space::Body planet = of(Manifest::Space::BodyKind::Planet);
		Manifest::Space::Body station = of(Manifest::Space::BodyKind::Station);
		star.name = "StarFrontier" + count;
		planet.name = "PlanetFrontier" + count + "B";
		planet.parent = star.name;
		station.name = "VenueFrontier" + count + "B";
		station.parent = planet.name;
		for (Manifest::Space::Body *pBody : {&star, &planet, &station})
			pBody->parentIndex = -1;
		return Manifest::Space::GeneratedSystem{
		    {"SystemFrontier" + count, {star, planet, station}}, {x, 0.0, 0.0}};
	};
	const std::vector<Manifest::Space::GeneratedSystem> both{
	    generated("10", 90.0), generated("2", 80.0)};
	Grow(content, GrownBy(base, both, {}, {}));

	REQUIRE(content.systems.size() == base.systems.size() + 2);
	REQUIRE(content.galaxy.systems.size() == content.systems.size());
	for (std::size_t at = 0; at < content.systems.size(); ++at)
		CHECK(content.systems[at].name == content.galaxy.systems[at].name);
	CHECK(content.galaxy.Find("SystemFrontier2") == static_cast<int>(base.systems.size()));
	CHECK(content.galaxy.systems.back().position.x == 90.0);
	CHECK(content.systems.back().bodies[1].parentIndex == 0);
	CHECK(content.systems.back().bodies[2].parentIndex == 1);

	REQUIRE(scenario.venues.size() == SelectedScenario(base).venues.size() + 2);
	CHECK(scenario.venues.back().venueId == "VenueFrontier10B");
	const VenueDefinition *pVenue = FindVenue(content, "VenueFrontier2B");
	REQUIRE(pVenue != nullptr);
	CHECK(pVenue->systemId == "SystemFrontier2");
	CHECK(pVenue->planetId == "PlanetFrontier2B");
	CHECK(pVenue->site == "RegionFrontier2B");
	CHECK(pVenue->operatorId.empty());
	REQUIRE(pVenue->regions.size() == 1);
	CHECK(pVenue->regions.front().regionId == "RegionFrontier2B");
	CHECK(pVenue->layout == site.layout);
	CHECK(pVenue->lifeSupportCapacity == site.lifeSupportCapacity);
	CHECK(pVenue->market.empty());
	CHECK(scenario.regions.size() == SelectedScenario(base).regions.size());

	// Its colony's port built (L90), a site has its kind of world's rows (L33) of the items the
	// scenario trades, each its region's, and its region, of that kind, is the scenario's after its
	// own; an untraded item is left out.
	const std::map<std::string, WorldKind, std::less<>> kinds{
	    {"RegionFrontier10B", WorldKind::Resource}, {"RegionFrontier2B", WorldKind::Ruined}};
	const std::vector<MarketEntry> &rows = FindWorld(base.tuning.colony, WorldKind::Ruined)->market;
	REQUIRE(rows.size() > 1);
	ContentSet fewer = base;
	std::erase_if(
	    fewer.scenarios.at("stargates").items,
	    [&](const ItemSelection &item) { return item.itemId == rows.front().itemId; });
	for (const ContentSet *pFrom : {&base, static_cast<const ContentSet *>(&fewer)})
	{
		ContentSet opened = *pFrom;
		Grow(opened, GrownBy(*pFrom, both, {"VenueFrontier2B"}, kinds));
		CHECK(FindVenue(opened, "VenueFrontier10B")->market.empty());
		const VenueDefinition *pOpen = FindVenue(opened, "VenueFrontier2B");
		REQUIRE(pOpen != nullptr);
		std::vector<MarketEntry> traded;
		for (const MarketEntry &row : rows)
		{
			const std::vector<ItemSelection> &items = SelectedScenario(*pFrom).items;
			if (std::ranges::find(items, row.itemId, &ItemSelection::itemId) != items.end())
				traded.push_back(row);
		}
		CHECK(traded.size() == (pFrom == &base ? rows.size() : rows.size() - 1));
		REQUIRE(pOpen->market.size() == traded.size());
		for (std::size_t at = 0; at < traded.size(); ++at)
		{
			CHECK(pOpen->market[at].itemId == traded[at].itemId);
			CHECK(pOpen->market[at].production == traded[at].production);
			CHECK(pOpen->market[at].demand == traded[at].demand);
			CHECK(pOpen->market[at].stock == traded[at].stock);
			CHECK(pOpen->market[at].regionId == "RegionFrontier2B");
		}
		const ScenarioDefinition &grown = SelectedScenario(opened);
		REQUIRE(grown.regions.size() == SelectedScenario(*pFrom).regions.size() + 1);
		CHECK(grown.regions.back().regionId == "RegionFrontier2B");
		CHECK(grown.regions.back().planetId == "PlanetFrontier2B");
		CHECK(grown.regions.back().kind == WorldKind::Ruined);
	}

	// Opened on a region of no kind a colony is on, it is refused.
	for (const std::map<std::string, WorldKind, std::less<>> &none :
	     {std::map<std::string, WorldKind, std::less<>>{},
	      std::map<std::string, WorldKind, std::less<>>{{"RegionFrontier2B", WorldKind::Developed}}})
		CHECK_THROWS_AS(
		    (void)GrownBy(base, both, {"VenueFrontier2B"}, none), Jettison::Serialise::FormatError);

	// Grown again by fewer it holds fewer, and by a system that does not resolve it is refused.
	Grow(content, GrownBy(base, {generated("2", 80.0)}, {}, {}));
	CHECK(content.galaxy.Find("SystemFrontier10") == -1);
	CHECK(FindVenue(content, "VenueFrontier10B") == nullptr);
	Manifest::Space::GeneratedSystem broken = generated("3", 70.0);
	broken.system.bodies.back().parent = "PlanetNowhere";
	CHECK_THROWS_AS((void)GrownBy(base, {broken}, {}, {}), Jettison::Serialise::FormatError);

	// A scenario with no port site gives a station no venue.
	ContentSet closed = base;
	std::erase_if(
	    closed.scenarios.at("stargates").venues,
	    [](const VenueDefinition &venue) { return !venue.site.empty(); });
	CHECK(
	    GrownBy(closed, both, {}, {}).venues.size() == closed.scenarios.at("stargates").venues.size());
}


TEST_CASE("Each kind of world's staples are on its side of its people's need")
{
	Jettison::Vfs::FileSystem files;
	files.AddMount({"base", MANIFEST_MOD_DIRECTORY});
	Jettison::Sim::DefinitionRegistry registry{files};
	const ContentSet shipped = LoadScenario(registry, "stargates");
	const TuningDefinition &tuning = shipped.tuning;
	const auto need = std::ranges::find(tuning.needs, "NeedStapleFood", &NeedDefinition::needId);
	REQUIRE(need != tuning.needs.end());
	const auto staple = [&](const std::string &itemId)
	{ return std::ranges::find(need->items, itemId, &ItemSelection::itemId) != need->items.end(); };

	// A row's production were its region, now at the ranks given by `from`, at the last rank of
	// each skill that raises it.
	constexpr int kLastRank = 5;
	const auto climbed = [&](const MarketEntry &row, const std::vector<SkillRank> &from)
	{
		double made = row.production;
		for (const RankedSkill &skill : tuning.ranks.skills)
			if (std::ranges::find(skill.items, row.itemId, &ItemSelection::itemId) != skill.items.end())
			{
				const auto known = std::ranges::find(from, skill.skillId, &SkillRank::skillId);
				made *= (1.0 + skill.outputPerRank * kLastRank) /
				        (1.0 + skill.outputPerRank * (known == from.end() ? 0 : known->rank));
			}
		return made;
	};
	const auto holds = [&](WorldKind kind, double made, double last)
	{
		switch (kind)
		{
			case WorldKind::Developed: CHECK(made >= 1.0); break;
			case WorldKind::Undeveloped:
				CHECK(made >= 0.5);
				CHECK(made <= 0.8);
				CHECK(last >= 1.0);
				break;
			case WorldKind::Ruined:
				CHECK(made > 0.0);
				CHECK(last < 1.0);
				break;
			case WorldKind::Resource: CHECK(made == 0.0); break;
		}
	};

	// The frontier's, for a colony's founders: a grain and a legume, where it grows any.
	const std::set<std::string> grains{"ItemRice", "ItemWheat", "ItemOats", "ItemBarley"};
	CHECK(tuning.colony.worlds.size() == kWorldKindCount - 1);
	const double founders = need->perThousandPerDay * tuning.colony.founders / 1'000.0;
	for (const ColonyWorld &world : tuning.colony.worlds)
	{
		INFO("a colony on a world of kind ", static_cast<int>(world.kind.value()));
		double made = 0.0;
		double last = 0.0;
		std::multiset<bool> grown;
		for (const MarketEntry &row : world.market)
			if (staple(row.itemId) && row.production > 0.0)
			{
				made += row.production / founders;
				last += climbed(row, {}) / founders;
				grown.insert(grains.contains(row.itemId));
			}
		CHECK(
		    grown == (world.kind == WorldKind::Resource ? std::multiset<bool>{}
		                                                : std::multiset<bool>{false, true}));
		holds(*world.kind, made, last);

		// Remediation wins a ruined one some of its shortfall back, never all.
		if (world.kind == WorldKind::Ruined)
		{
			CHECK(tuning.remediation.output > 0.0);
			CHECK(last * (1.0 + tuning.remediation.output) < 1.0);
		}
	}

	// The scenarios', the regions of a kind that share a market together.
	for (const std::string scenarioName : {"trading", "governance", "stargates"})
	{
		const ContentSet content = LoadScenario(registry, scenarioName);
		const ScenarioDefinition &scenario = SelectedScenario(content);
		struct Balance
		{
			double need{0.0};
			double made{0.0};
			double last{0.0};
		};
		std::map<std::pair<std::string, WorldKind>, Balance> balances;
		for (const RegionDefinition &region : scenario.regions)
		{
			const auto home = std::ranges::find_if(
			    scenario.venues,
			    [&](const VenueDefinition &venue)
			    {
				    return std::ranges::find(
				               venue.regions, region.regionId, &RegionSelection::regionId) !=
				           venue.regions.end();
			    });
			REQUIRE(home != scenario.venues.end());
			Balance &balance = balances[{home->venueId, region.kind}];
			balance.need += need->perThousandPerDay * region.population / 1'000.0;
			for (const VenueDefinition &venue : scenario.venues)
				for (const MarketEntry &row : venue.market)
					if (row.regionId == region.regionId && staple(row.itemId))
					{
						balance.made += row.production;
						balance.last += climbed(row, region.skills);
					}
		}
		for (const auto &[where, balance] : balances)
		{
			INFO(scenarioName, " ", where.first);
			holds(where.second, balance.made / balance.need, balance.last / balance.need);
		}
	}
}
