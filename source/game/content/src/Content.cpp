#include <manifest/content/Content.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <functional>
#include <initializer_list>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <entt/entt.hpp>

#include <jettison/core/Assert.h>
#include <jettison/dock/Definitions.h>
#include <jettison/math/Integer.h>
#include <jettison/math/Vector.h>
#include <jettison/serialise/Archive.h>
#include <jettison/sim/DefinitionRegistry.h>
#include <jettison/sim/Snapshot.h>
#include <jettison/time/FixedStep.h>
#include <jettison/transit/Link.h>
#include <jettison/vfs/FileSystem.h>
#include <manifest/space/Cruise.h>
#include <manifest/space/Galaxy.h>
#include <manifest/space/Routes.h>
#include <manifest/space/StarSystem.h>

#include <manifest/content/Definitions.h>
#include <manifest/content/Gear.h>
#include <manifest/content/PadPoles.h>
#include <manifest/effects/EffectCatalogue.h>
#include <manifest/progression/ProgressionManager.h>
#include <manifest/types/Pricing.h>
#include <manifest/types/Units.h>

namespace Manifest::Content
{
namespace
{
using Jettison::Math::FiniteNonNegative;
using Jettison::Math::FinitePositive;
using Jettison::Math::FiniteWithin;


template <typename T> std::vector<const T *> All(const Jettison::Sim::DefinitionRegistry &registry)
{
	std::vector<const T *> definitions;
	for (const std::string &name : registry.Names<T>())
		definitions.push_back(registry.Find<T>(name));
	return definitions;
}


// The definition an authored ID names: the one under its registry name, if it holds that ID, since two
// IDs can share a registry name. Null for none.
template <typename T>
const T *FindAuthored(
    const Jettison::Sim::DefinitionRegistry &registry, std::string_view id, std::string T::*field)
{
	const T *pDefinition = registry.Find<T>(RegistryName(id));
	return pDefinition != nullptr && pDefinition->*field == id ? pDefinition : nullptr;
}


// Whether the good keeps people or ships alive, is people, or is one a polity licenses: one no polity
// may ban, whatever burns it (Bannable).
bool Vital(const TuningDefinition &tuning, const Core::ItemNode &item)
{
	return item.licensed || item.itemId == tuning.colony.settlerItem ||
	       item.itemId == tuning.lifeSupport.oxygenItemId ||
	       item.itemId == tuning.lifeSupport.cartridgeItemId ||
	       item.itemId == tuning.fuel.reactionMassItemId ||
	       std::ranges::any_of(
	           tuning.needs,
	           [&item](const NeedDefinition &need)
	           {
		           return std::ranges::find(need.items, item.itemId, &ItemSelection::itemId) !=
		                  need.items.end();
	           });
}


template <typename Range, typename Value, typename Projection>
bool Contains(const Range &range, const Value &value, Projection projection)
{
	return std::ranges::find(range, value, projection) != std::ranges::end(range);
}


// The units a cube of the good holds as packed, where its mass or volume fixes them: density x
// packFactor in a mass unit, packFactor in a volume unit. None for a count by piece, sheet, area or
// energy, which the author states.
std::optional<double> PackedUnitsPerCubicMetre(const Core::ItemNode &item)
{
	constexpr double kKilogramsPerCubicMetreOfWater = 1000.0;
	constexpr double kKilogramsPerCarat = 0.0002;
	constexpr double kKilogramsPerTroyOunce = 0.0311034768;
	constexpr double kCubicMetresPerLitre = 0.001;
	constexpr double kCubicMetresPerBarrel = 0.158987294928;

	const double kilograms = item.density * kKilogramsPerCubicMetreOfWater * item.packFactor;
	switch (*item.unitType)
	{
		case Core::TradeUnit::Carat: return kilograms / kKilogramsPerCarat;
		case Core::TradeUnit::TroyOunce: return kilograms / kKilogramsPerTroyOunce;
		case Core::TradeUnit::Kilogram: return kilograms;
		case Core::TradeUnit::Tonne: return kilograms / Core::kKilogramsPerTonne;
		case Core::TradeUnit::Litre: return item.packFactor / kCubicMetresPerLitre;
		case Core::TradeUnit::Kilolitre:
		case Core::TradeUnit::CubicMetre: return item.packFactor;
		case Core::TradeUnit::Barrel: return item.packFactor / kCubicMetresPerBarrel;
		case Core::TradeUnit::MMBtu:
		case Core::TradeUnit::Unit:
		case Core::TradeUnit::Sheet:
		case Core::TradeUnit::SquareMetre: return std::nullopt;
	}
	return std::nullopt;
}


// Holds the loaded set to its rules, failing on the first one broken with the record's path and
// the mounts behind it.
class Checker
{
  public:
	explicit Checker(const Jettison::Sim::DefinitionRegistry &registry) : m_registry{registry}
	{
	}


	// Names the record a failure is reported against.
	void At(const DefinitionType &type, std::string_view name, std::string_view id)
	{
		m_type = type.type;
		m_directory = type.directory;
		m_name = name;
		m_format = type.migrations.Format();
		m_id = id;
	}


	// The layers the registry read a record of the current type from, as it selected them
	// (DefinitionRegistry::Sources): the topmost whole file, then the patches over it.
	std::string Layers(std::string_view name) const
	{
		const auto &mounts = m_registry.Files().Mounts();
		std::string layers;
		for (const Jettison::Sim::DefinitionSource &source : m_registry.Sources(m_type, name))
			layers += source.patch ? std::format(", {} (patch)", mounts[source.mount].name)
			                       : mounts[source.mount].name;
		return layers;
	}


	void Require(bool holds, std::string_view field, std::string_view problem) const
	{
		if (holds)
			return;
		throw ContentError{std::format(
		    "{}/{}.yaml: {} '{}': {} {} (from {})", m_directory, m_name, m_format, m_id, field, problem,
		    Layers(m_name))};
	}

  private:
	const Jettison::Sim::DefinitionRegistry &m_registry;
	entt::meta_type m_type;
	std::string m_directory;
	std::string m_name;
	std::string m_format;
	std::string m_id;
};


const DefinitionType &TypeOf(const entt::meta_type &type)
{
	for (const DefinitionType &definition : DefinitionTypes())
		if (definition.type == type)
			return definition;
	throw std::logic_error{"Content: a type is not a definition type"};
}


template <typename T> void At(Checker &checker, std::string_view name, std::string_view id)
{
	checker.At(TypeOf(entt::resolve<T>()), name, id);
}


template <typename T, typename Id>
std::set<std::string, std::less<>> Ids(const Jettison::Sim::DefinitionRegistry &registry, Id id)
{
	std::set<std::string, std::less<>> ids;
	for (const T *pDefinition : All<T>(registry))
		ids.insert(pDefinition->*id);
	return ids;
}


void CheckAges(Checker &checker, const Jettison::Sim::DefinitionRegistry &registry)
{
	for (const std::string &name : registry.Names<Core::AgeNode>())
	{
		const Core::AgeNode &age = *registry.Find<Core::AgeNode>(name);
		At<Core::AgeNode>(checker, name, age.ageId);
		checker.Require(!age.ageId.empty(), "ageId", "is required");
		checker.Require(!age.displayName.empty(), "displayName", "is required");
	}
}


void CheckCategories(Checker &checker, const Jettison::Sim::DefinitionRegistry &registry)
{
	for (const std::string &name : registry.Names<Core::CategoryNode>())
	{
		const Core::CategoryNode &category = *registry.Find<Core::CategoryNode>(name);
		At<Core::CategoryNode>(checker, name, category.categoryId);
		checker.Require(!category.categoryId.empty(), "categoryId", "is required");
		checker.Require(!category.displayName.empty(), "displayName", "is required");
	}
}


void CheckItems(Checker &checker, const Jettison::Sim::DefinitionRegistry &registry)
{
	const auto ages = Ids<Core::AgeNode>(registry, &Core::AgeNode::ageId);
	const auto categories = Ids<Core::CategoryNode>(registry, &Core::CategoryNode::categoryId);
	for (const std::string &name : registry.Names<Core::ItemNode>())
	{
		const Core::ItemNode &item = *registry.Find<Core::ItemNode>(name);
		At<Core::ItemNode>(checker, name, item.itemId);
		checker.Require(!item.itemId.empty(), "itemId", "is required");
		checker.Require(!item.displayName.empty(), "displayName", "is required");
		checker.Require(
		    categories.contains(item.categoryId), "categoryId",
		    std::format("'{}' names no category", item.categoryId));
		checker.Require(
		    ages.contains(item.ageId), "ageId", std::format("'{}' names no age", item.ageId));
		checker.Require(item.unitType.has_value(), "unitType", "is required");
		checker.Require(
		    FinitePositive(item.unitsPerCubicMetre), "unitsPerCubicMetre", "must be above 0");
		checker.Require(FinitePositive(item.density), "density", "must be above 0");
		checker.Require(
		    FinitePositive(item.packFactor) && item.packFactor <= 1.0, "packFactor",
		    "must be in (0, 1]");

		// A tote is priced by the units it holds, so they must be what it weighs: authored figures
		// are rounded to six significant digits.
		constexpr double kPackedTolerance = 0.001;
		const std::optional<double> packed =
		    item.unitType && FinitePositive(item.density) && FinitePositive(item.packFactor)
		        ? PackedUnitsPerCubicMetre(item)
		        : std::nullopt;
		checker.Require(
		    !packed || std::abs(item.unitsPerCubicMetre - *packed) <= *packed * kPackedTolerance,
		    "unitsPerCubicMetre",
		    std::format(
		        "must be the {:.6g} a packed cube holds by its density and packFactor",
		        packed.value_or(0.0)));
		checker.Require(
		    Core::BasePrice(item.basePrice).has_value(), "basePrice",
		    std::format(
		        "'{}' is not a nonnegative price in microcredits with room for the market's "
		        "multipliers",
		        item.basePrice));
	}
}


void CheckSkills(Checker &checker, const Jettison::Sim::DefinitionRegistry &registry)
{
	const auto ages = Ids<Core::AgeNode>(registry, &Core::AgeNode::ageId);
	const Core::EffectCatalogue &effects = Core::EffectCatalogue::Default();
	const std::vector<std::string> names = registry.Names<Core::SkillNode>();
	Core::Skills skills;
	for (const std::string &name : names)
	{
		const Core::SkillNode &skill = *registry.Find<Core::SkillNode>(name);
		skills.push_back(skill);
		At<Core::SkillNode>(checker, name, skill.skillId);
		checker.Require(
		    skill.nodeType != Core::NodeType::Tech || ages.contains(skill.skillId), "nodeType",
		    "is Tech, and the skillId names no age");

		// The authored minimum: the tree itself would take a free tier.
		checker.Require(skill.resourceCostPerTier >= 1, "resourceCostPerTier", "must be at least 1");
		checker.Require(std::isfinite(skill.gridX), "gridX", "must be finite");
		checker.Require(std::isfinite(skill.gridY), "gridY", "must be finite");
		checker.Require(
		    skill.targetEffectID.empty() || effects.Has(skill.targetEffectID), "targetEffectID",
		    std::format("'{}' names no effect", skill.targetEffectID));
	}

	// The whole graph, as well as each mode's: a cycle among skills no mode selects is still one.
	// The error is reported against its first record, naming the others with their layers.
	const std::optional<Core::SkillGraphError> error = Core::ValidateSkillGraph(skills);
	if (!error)
		return;
	const std::string_view directory = TypeOf(entt::resolve<Core::SkillNode>()).directory;
	std::string problem = error->problem;
	for (std::size_t at = 1; at < error->records.size(); ++at)
	{
		const std::string &name = names[error->records[at]];
		problem += std::format(
		    "{} {}/{}.yaml from {}", at == 1 ? ", with" : ";", directory, name, checker.Layers(name));
	}
	const std::size_t first = error->records.front();
	At<Core::SkillNode>(checker, names[first], skills[first].skillId);
	checker.Require(false, error->field, problem);
}


void CheckNamePools(Checker &checker, const Jettison::Sim::DefinitionRegistry &registry)
{
	const std::vector<std::string> pools = registry.Names<NamePoolDefinition>();
	if (pools.empty())
		throw ContentError{std::format(
		    "{}: there is no name pool", TypeOf(entt::resolve<NamePoolDefinition>()).directory)};
	for (const std::string &name : pools)
	{
		const NamePoolDefinition &pool = *registry.Find<NamePoolDefinition>(name);
		At<NamePoolDefinition>(checker, name, pool.pool);
		checker.Require(!pool.pool.empty(), "pool", "is required");
		checker.Require(pool.pool == name, "pool", "must be the record's name");
		checker.Require(!pool.names.empty(), "names", "holds none");
		for (const std::string &entry : pool.names)
			checker.Require(!entry.empty(), "names", "holds an empty name");
	}
}


void CheckOxygenTanks(Checker &checker, const Jettison::Sim::DefinitionRegistry &registry)
{
	for (const std::string &name : registry.Names<OxygenTankDefinition>())
	{
		const OxygenTankDefinition &tank = *registry.Find<OxygenTankDefinition>(name);
		At<OxygenTankDefinition>(checker, name, tank.tankId);
		checker.Require(!tank.tankId.empty(), "tankId", "is required");
		checker.Require(FinitePositive(tank.oxygen), "oxygen", "must be above 0");
		checker.Require(FinitePositive(tank.dryMass), "dryMass", "must be above 0");
		checker.Require(FinitePositive(tank.packedVolume), "packedVolume", "must be above 0");
	}
}


void CheckHulls(Checker &checker, const Jettison::Sim::DefinitionRegistry &registry)
{
	const Core::EffectCatalogue &effects = Core::EffectCatalogue::Default();
	for (const std::string &name : registry.Names<ShipClassSpec>())
	{
		const ShipClassSpec &hull = *registry.Find<ShipClassSpec>(name);
		At<ShipClassSpec>(checker, name, hull.hullId);
		checker.Require(!hull.hullId.empty(), "hullId", "is required");
		checker.Require(!hull.className.empty(), "className", "is required");
		checker.Require(!hull.baseStats.empty(), "baseStats", "holds none");
		for (const auto &[stat, value] : hull.baseStats)
			checker.Require(
			    std::isfinite(value) && value >= 0.0, "baseStats",
			    std::format("{} must be finite and not below 0", Core::StatName(stat)));
		if (const auto volume = hull.baseStats.find(Core::EffectStat::CargoVolume);
		    volume != hull.baseStats.end())
			checker.Require(
			    volume->second <= static_cast<double>(Core::kMaxHoldTotes) &&
			        std::trunc(volume->second) == volume->second,
			    "baseStats",
			    std::format(
			        "CargoVolume must be a whole number of totes up to {}", Core::kMaxHoldTotes));
		for (const std::string &effect : hull.fitableEffects)
			checker.Require(
			    effects.Has(effect), "fitableEffects", std::format("'{}' names no effect", effect));
		checker.Require(hull.occupants.value_or(0) >= 0, "occupants", "must not be negative");
		checker.Require(
		    hull.scrubberCartridges.value_or(1) >= 1, "scrubberCartridges", "must be at least 1");
		checker.Require(
		    FinitePositive(hull.pelletMagazine.value_or(1.0)), "pelletMagazine", "must be above 0");
		const auto *pDrive = FindAuthored(registry, hull.driveId, &DriveDefinition::driveId);
		checker.Require(pDrive != nullptr, "driveId", std::format("'{}' names no drive", hull.driveId));
		if (hull.oxygenBank)
		{
			const auto *pTank =
			    FindAuthored(registry, hull.oxygenBank->tankId, &OxygenTankDefinition::tankId);
			checker.Require(
			    pTank != nullptr, "oxygenBank",
			    std::format("'{}' names no oxygen tank", hull.oxygenBank->tankId));
			checker.Require(
			    FinitePositive(hull.oxygenBank->endurance), "oxygenBank", "endurance must be above 0");
			const auto *pTuning = registry.Find<TuningDefinition>("balance");
			checker.Require(
			    pTuning == nullptr || !TanksOf(
			                               hull.occupants.value_or(0), *hull.oxygenBank, *pTank,
			                               pTuning->lifeSupport.oxygenKilogramsPerOccupantDay)
			                               .empty(),
			    "oxygenBank", std::format("holds more than {} tanks", kMaxOxygenTanks));
		}

		// Jolt keeps a body's mass as a float, which must hold it above 0.
		const double mass = hull.mass.value_or(1.0);
		checker.Require(
		    FinitePositive(mass) && mass <= std::numeric_limits<float>::max() &&
		        static_cast<float>(mass) >= std::numeric_limits<float>::min(),
		    "mass", "must be above 0 and within a float's normal range");

		// Half of what an account holds leaves room for the operator's share on top.
		checker.Require(
		    !hull.price || (hull.mass && *hull.price > 0 && *hull.price <= Core::kMaxCredits / 2),
		    "price",
		    "must be above 0 and at most half of what an account holds, of a hull with a mass to fly "
		    "with");
	}
}


// Each quantity names an item, and is above 0 and within a warehouse.
void CheckTotes(
    Checker &checker, const Jettison::Sim::DefinitionRegistry &registry,
    const std::vector<ItemTotes> &counts, std::string_view field)
{
	checker.Require(!counts.empty(), field, "holds none");
	std::set<std::string, std::less<>> items;
	for (const ItemTotes &count : counts)
	{
		const auto *pItem = FindAuthored(registry, count.itemId, &Core::ItemNode::itemId);
		checker.Require(pItem != nullptr, field, std::format("'{}' names no item", count.itemId));
		checker.Require(
		    count.totes > 0 && count.totes <= Core::kMaxWarehouseTotes, field,
		    std::format("'{}' must be a count of totes above 0 and within a warehouse", count.itemId));
		checker.Require(
		    items.insert(count.itemId).second, field, std::format("'{}' is given twice", count.itemId));
	}
}


void CheckOffers(Checker &checker, const Jettison::Sim::DefinitionRegistry &registry)
{
	const Core::EffectCatalogue &effects = Core::EffectCatalogue::Default();
	for (const std::string &name : registry.Names<OfferDefinition>())
	{
		const OfferDefinition &offer = *registry.Find<OfferDefinition>(name);
		At<OfferDefinition>(checker, name, offer.offerId);
		checker.Require(!offer.offerId.empty(), "offerId", "is required");
		checker.Require(offer.target.has_value(), "target", "is required");
		const bool ship = offer.target == OfferTarget::Ship;
		if (ship)
		{
			checker.Require(offer.cost >= 1, "cost", "must be at least 1 credit");
			checker.Require(offer.goods.empty(), "goods", "are a station's price, not a ship's");
		}
		else
		{
			checker.Require(offer.cost == 0, "cost", "is a ship's price, not a station's");
			CheckTotes(checker, registry, offer.goods, "goods");
		}
		const auto *pSkill = FindAuthored(registry, offer.skillId, &Core::SkillNode::skillId);
		checker.Require(
		    pSkill != nullptr, "skillId", std::format("'{}' names no skill", offer.skillId));
		const Core::EffectDefinition *pEffect = effects.Find(pSkill->targetEffectID);
		checker.Require(
		    pSkill->nodeType == Core::NodeType::Skill && pEffect != nullptr &&
		        pEffect->domain == (ship ? Core::EffectDomain::Ship : Core::EffectDomain::Yard),
		    "skillId",
		    std::format("'{}' is no {}", offer.skillId, ship ? "ship system" : "station upgrade"));
		checker.Require(
		    offer.maxTier >= 1 && offer.maxTier <= pSkill->maxTiers, "maxTier",
		    std::format("must be from 1 to its skill's {}", pSkill->maxTiers));
	}
}


Jettison::Dock::BerthClasses PadClassesOf(const Jettison::Sim::DefinitionRegistry &registry)
{
	Jettison::Dock::BerthClasses classes;
	for (const std::string &name : registry.Names<Jettison::Dock::BerthClassDefinition>())
		classes.emplace(name, *registry.Find<Jettison::Dock::BerthClassDefinition>(name));
	return classes;
}


// A new player starts only where they can dock the starter and connect to working life support
// (D-047, D-089): a venue that is public and operational, has life support, and has a pad of its
// layout, not for display, that the starter's dock hull fits.
bool StartsPlayers(
    const Jettison::Sim::DefinitionRegistry &registry, const Jettison::Dock::BerthClasses &classes,
    const ScenarioDefinition &scenario, const VenueDefinition &venue)
{
	const auto *pStarterDock =
	    registry.Find<Jettison::Dock::VehicleDefinition>(RegistryName(scenario.starterHull));
	const auto *pLayout = registry.Find<Jettison::Dock::PlatformLayout>(venue.layout);

	// The scenario's traders take a pad and a connection each, and a player needs one more.
	const auto traders = std::ssize(scenario.traders);
	return venue.isPublic && venue.operational && venue.lifeSupportCapacity > traders &&
	       pStarterDock != nullptr && pLayout != nullptr &&
	       std::ranges::count_if(
	           pLayout->berths,
	           [&](const Jettison::Dock::BerthLayout &pad)
	           {
		           return !pad.display && Jettison::Dock::Fits(classes, *pStarterDock, pad.berthClass);
	           }) > traders;
}


// The engine's own check of a record (Dock::CheckVehicle and the like), whose FormatError names what
// does not fit, reported against the record as any other broken rule is.
template <typename Check>
void RequireDock(const Checker &checker, Check check, std::string_view context = {})
{
	try
	{
		check();
	}
	catch (const Jettison::Serialise::FormatError &error)
	{
		checker.Require(false, "dock", std::format("{}{}", context, error.what()));
	}
}


void CheckDrives(Checker &checker, const Jettison::Sim::DefinitionRegistry &registry)
{
	for (const std::string &name : registry.Names<DriveDefinition>())
	{
		const DriveDefinition &drive = *registry.Find<DriveDefinition>(name);
		At<DriveDefinition>(checker, name, drive.driveId);
		checker.Require(!drive.driveId.empty(), "driveId", "is required");
		checker.Require(
		    !drive.exhaustKms || FinitePositive(*drive.exhaustKms), "exhaustKms",
		    "must be above 0, or left out for a drive with no reaction mass");
		const auto *pItem = FindAuthored(registry, drive.pelletItemId, &Core::ItemNode::itemId);
		checker.Require(
		    pItem != nullptr &&
		        (pItem->unitType == Core::TradeUnit::Kilogram ||
		         (pItem->unitType == Core::TradeUnit::Unit && FinitePositive(pItem->density) &&
		          FinitePositive(pItem->packFactor) && FinitePositive(pItem->unitsPerCubicMetre))),
		    "pelletItemId",
		    std::format(
		        "'{}' names no item traded by the kilogram, or by the unit with its mass",
		        drive.pelletItemId));
		checker.Require(
		    FinitePositive(drive.pelletMilligramsPerTonneKms), "pelletMilligramsPerTonneKms",
		    "must be above 0");
		checker.Require(drive.curveExponent >= 0, "curveExponent", "must not be below 0");

		// Inside the station's reach a ship is flown out by steering before it cruises.
		checker.Require(
		    std::isfinite(drive.exclusionRadius) &&
		        drive.exclusionRadius >= Manifest::Space::CruiseTravel::kStationReach,
		    "exclusionRadius",
		    std::format(
		        "must be finite and at least a station's reach, {} m",
		        Manifest::Space::CruiseTravel::kStationReach));
		checker.Require(
		    !drive.bodyExclusionRadius || FinitePositive(*drive.bodyExclusionRadius),
		    "bodyExclusionRadius",
		    "must be above 0, or left out for a drive that may thrust near a populated body");
		// Health and happiness run from 0 to 100. The most a fine may be keeps it, raised by the most a
		// HealthFine may be, within the ledger.
		constexpr double kMostCondition = 100.0;
		constexpr std::int64_t kMostFineCredits = 1'000'000'000'000;
		checker.Require(
		    !drive.override ||
		        (drive.override->fineCredits >= 0 && drive.override->fineCredits <= kMostFineCredits &&
		         FiniteWithin(drive.override->health, 0.0, kMostCondition) &&
		         FiniteWithin(drive.override->happiness, 0.0, kMostCondition)),
		    "override", std::format("needs a fine in [0, {}] and harms in [0, 100]", kMostFineCredits));
		if (drive.cruise)
			for (const auto &[crew, profile] :
			     {std::pair{"manned", drive.cruise->manned},
			      std::pair{"unmanned", drive.cruise->unmanned}})
				RequireDock(
				    checker,
				    [&]
				    {
					    Manifest::Space::CheckCruiseDrive(
					        std::format("{} {}", name, crew),
					        Manifest::Space::CruiseDrive{.profile = profile});
				    });
	}
}


// The star systems, resolved, by name.
using Systems = std::map<std::string, Manifest::Space::StarSystem, std::less<>>;


// Jettison's ship, station and star-system definitions as Manifest authors them (D-062): each checked
// as the engine checks it (a system as Resolve does), every Manifest.Hull with the
// Dock.VehicleDefinition and the Space.CruiseDrive of its name, so a hull has a size, a pad class and a
// drive, and the reverse, and each system named by its record. Returns the systems it resolved.
Systems CheckDocks(Checker &checker, const Jettison::Sim::DefinitionRegistry &registry)
{
	namespace Dock = Jettison::Dock;
	const Dock::BerthClasses classes = PadClassesOf(registry);
	for (const auto &[name, padClass] : classes)
	{
		At<Dock::BerthClassDefinition>(checker, name, name);
		RequireDock(checker, [&] { Dock::CheckBerthClass(name, padClass); });
	}
	for (const std::string &name : registry.Names<Dock::VehicleDefinition>())
	{
		At<Dock::VehicleDefinition>(checker, name, name);
		RequireDock(
		    checker,
		    [&] { Dock::CheckVehicle(name, *registry.Find<Dock::VehicleDefinition>(name), classes); });
		checker.Require(
		    registry.Find<ShipClassSpec>(name) != nullptr, "dock",
		    "is the dock hull of no Manifest.Hull of its name");
	}
	for (const std::string &name : registry.Names<Jettison::Physics::PartsDefinition>())
	{
		At<Jettison::Physics::PartsDefinition>(checker, name, name);
		const auto *pHull = registry.Find<Dock::VehicleDefinition>(name);
		checker.Require(
		    pHull != nullptr, "dock", "is the gear of no Dock.VehicleDefinition of its name");
		RequireDock(
		    checker,
		    [&]
		    {
			    if (pHull != nullptr)
				    CheckGear(name, *registry.Find<Jettison::Physics::PartsDefinition>(name), *pHull);
		    });
	}
	for (const std::string &name : registry.Names<Dock::PlatformLayout>())
	{
		At<Dock::PlatformLayout>(checker, name, name);
		const Dock::PlatformLayout &layout = *registry.Find<Dock::PlatformLayout>(name);
		RequireDock(checker, [&] { Dock::CheckLayout(name, layout, classes); });

		// And as Travel gives it to the docks, which would otherwise refuse it as the host starts.
		RequireDock(
		    checker, [&] { Dock::CheckLayout(name, WithPoles(layout, classes), classes); },
		    "with its pads' light poles, ");
	}
	for (const std::string &name : registry.Names<Manifest::Space::CruiseDrive>())
	{
		At<Manifest::Space::CruiseDrive>(checker, name, name);
		RequireDock(
		    checker,
		    [&]
		    {
			    Manifest::Space::CheckCruiseDrive(
			        name, *registry.Find<Manifest::Space::CruiseDrive>(name));
		    });
		checker.Require(
		    registry.Find<ShipClassSpec>(name) != nullptr, "dock",
		    "is the drive of no Manifest.Hull of its name");
	}
	for (const std::string &name : registry.Names<ShipClassSpec>())
	{
		At<ShipClassSpec>(checker, name, registry.Find<ShipClassSpec>(name)->hullId);
		checker.Require(
		    registry.Find<Dock::VehicleDefinition>(name) != nullptr, "dock",
		    std::format("has no Dock.VehicleDefinition '{}'", name));

		// A ship is a box of its dock hull's size, whose largest moment of inertia, its mass times its
		// two larger sides squared over 12, Jolt keeps and decomposes in floats: held far below a
		// float's largest, so that arithmetic cannot overflow.
		constexpr double kMaxInertia = 1e18;
		if (const std::optional<double> mass = registry.Find<ShipClassSpec>(name)->mass)
		{
			const Dock::VehicleDefinition &dock = *registry.Find<Dock::VehicleDefinition>(name);
			std::array<double, 3> sides{dock.length, dock.beam, dock.height};
			std::ranges::sort(sides);
			checker.Require(
			    *mass * (sides[1] * sides[1] + sides[2] * sides[2]) / 12.0 <= kMaxInertia, "mass",
			    std::format(
			        "gives its {} x {} x {} m box an inertia past {} kg m^2", dock.length, dock.beam,
			        dock.height, kMaxInertia));
		}
		checker.Require(
		    registry.Find<Manifest::Space::CruiseDrive>(name) != nullptr, "dock",
		    std::format("has no Space.CruiseDrive '{}'", name));
	}
	Systems systems;
	for (const std::string &name : registry.Names<Manifest::Space::StarSystem>())
	{
		Manifest::Space::StarSystem system = *registry.Find<Manifest::Space::StarSystem>(name);
		At<Manifest::Space::StarSystem>(checker, name, system.name);
		checker.Require(
		    RegistryName(system.name) == name, "name",
		    std::format("'{}' is not the system of the record's name", system.name));
		RequireDock(checker, [&] { Manifest::Space::Resolve(system); });
		systems.emplace(system.name, std::move(system));
	}
	return systems;
}


// The body a station or a gate goes round, by way of any station between; any other body itself.
const Manifest::Space::Body &Orbited(const Manifest::Space::StarSystem &system, std::size_t body)
{
	using Manifest::Space::BodyKind;
	const Manifest::Space::Body *pBody = &system.bodies[body];
	while ((pBody->kind == BodyKind::Station || pBody->kind == BodyKind::JumpPoint) &&
	       pBody->parentIndex >= 0)
		pBody = &system.bodies[static_cast<std::size_t>(pBody->parentIndex)];
	return *pBody;
}


// The scenario's systems and lanes as a galaxy, resolved, each gate held to being a jump point of its
// system. Its lanes' planets are the scenario's. Throws Jettison::Serialise::FormatError.
Manifest::Space::Galaxy GalaxyOf(
    const ScenarioDefinition &scenario, const std::vector<Manifest::Space::StarSystem> &systems)
{
	Manifest::Space::Galaxy galaxy;
	galaxy.name = "Scenario";
	galaxy.tollPerLightYear = scenario.tollPerLightYear;
	galaxy.secondsPerAu = scenario.moongateSecondsPerAu;
	galaxy.tollPerAu = scenario.moongateTollPerAu;
	for (const SystemDefinition &system : scenario.systems)
		galaxy.systems.push_back({system.systemId, system.position});
	const auto systemOf = [&](const std::string &planetId)
	{ return std::ranges::find(scenario.planets, planetId, &PlanetDefinition::planetId)->systemId; };
	for (const LaneDefinition &lane : scenario.lanes)
		galaxy.lanes.push_back(
		    {{systemOf(lane.fromPlanetId), lane.fromGate},
		     {systemOf(lane.toPlanetId), lane.toGate},
		     lane.transitSeconds});
	Manifest::Space::Resolve(galaxy);
	for (std::size_t system = 0; system < systems.size(); ++system)
		Manifest::Space::CheckJumpPoints(galaxy, system, systems[system]);

	// A moongates' lane at its planets' usual distance, the farther one's from the star, which routes
	// are weighed by.
	for (Manifest::Space::JumpLane &lane : galaxy.lanes)
		if (lane.a.systemIndex == lane.b.systemIndex)
		{
			const Manifest::Space::StarSystem &within = systems[lane.a.systemIndex];
			const auto out = [&](const Manifest::Space::LaneEnd &end)
			{
				return Orbited(within, static_cast<std::size_t>(within.Find(end.jumpPoint)))
				    .orbit.semiMajorAxis;
			};
			const Manifest::Space::Passage usual =
			    Manifest::Space::PassageOf(galaxy, lane, std::max(out(lane.a), out(lane.b)));
			lane.transitSeconds = usual.seconds;
			lane.toll = usual.toll;
		}
	return galaxy;
}


// The body a body of the system goes round (Orbited), or a gate site's added to it in the registry
// (L11), its parent's; the system's primary for a body of neither.
const Manifest::Space::Body &OrbitedBy(
    const Manifest::Space::StarSystem &system, const entt::registry *pLinks, std::string_view body)
{
	int at = system.Find(body);
	if (const Manifest::Space::Body *pSite =
	        at < 0 && pLinks ? Manifest::Space::FindBody(system, *pLinks, body) : nullptr)
		at = system.Find(pSite->parent);
	return Orbited(system, static_cast<std::size_t>(std::max(0, at)));
}


// What crossing a system between two of its bodies costs a route (ContentSet::routes): nothing about
// one planet, and two days between two, whatever their distance.
Manifest::Space::CrossingCost CrossingOf(
    const ContentSet &content, const entt::registry *pLinks = nullptr)
{
	constexpr double kCrossingSeconds = 2.0 * Jettison::Time::kSecondsPerDay;
	return [&content, pLinks](std::size_t system, std::string_view from, std::string_view to)
	{
		const Manifest::Space::StarSystem &crossed = content.systems[system];
		return &OrbitedBy(crossed, pLinks, from) == &OrbitedBy(crossed, pLinks, to) ? 0.0
		                                                                            : kCrossingSeconds;
	};
}


// A route's jumps from the system it starts in, as a route takes them.
std::vector<Jump> JumpsOf(std::size_t system, const Manifest::Space::Route &route)
{
	std::vector<Jump> jumps;
	std::size_t at = system;
	for (const Manifest::Space::Exit &exit : route.jumps)
	{
		jumps.push_back(
		    {at, std::string{exit.jumpPoint}, exit.destination, std::string{exit.arrival},
		     exit.transitSeconds, exit.toll});
		at = exit.destination;
	}
	return jumps;
}


// ContentSet::routes, of a content set with its systems and galaxy.
decltype(ContentSet::routes) RoutesOf(const ContentSet &content, const ScenarioDefinition &scenario)
{
	decltype(ContentSet::routes) routes;
	if (content.galaxy.lanes.empty())
		return routes;
	const Manifest::Space::CrossingCost crossing = CrossingOf(content);
	for (const VenueDefinition &venue : scenario.venues)
	{
		const auto destination = static_cast<std::size_t>(content.galaxy.Find(venue.systemId));
		for (std::size_t system = 0; system < content.systems.size(); ++system)
			for (const Manifest::Space::Body &body : content.systems[system].bodies)
			{
				if (body.kind == Manifest::Space::BodyKind::Station ||
				    body.kind == Manifest::Space::BodyKind::JumpPoint)
					continue;
				const std::optional<Manifest::Space::Route> route = Manifest::Space::PlotRoute(
				    content.galaxy, {system, body.name}, {destination, venue.venueId}, crossing);
				if (route && !route->jumps.empty())
					routes[{system, body.name, venue.venueId}] = JumpsOf(system, *route);
			}
	}
	return routes;
}


// The longest economic turn: a year of simulation seconds, so its steps fit any count.
constexpr double kMaxIntervalSeconds = 365.0 * Jettison::Time::kSecondsPerDay;

// The longest strike, and rest after one, in days.
constexpr std::uint64_t kMostStrikeDays = 365;

// The most a starting balance holds: half the credits' range, so no payment into it overflows.
constexpr std::int64_t kMaxFunds = std::int64_t{1} << 62;

// The most a hull's contact is let go unbilled at, in metres a second: a ship's own physics limit is
// far above, so a safe speed this high would bill nothing a ship could meet.
constexpr double kMostSafeSpeed = 100.0;

// The most a tonne is billed for each square metre a second, as the other rates' bound of a million.
constexpr std::int64_t kMostDamageRate = 1'000'000;

// A rescue's bounds (D-209): its fee's, as the other rates'; a tug that pulls no less than a journey
// may ask and no more than the crew stand for days; and no more than a year of air left with a ship.
constexpr std::int64_t kMostRescueFees = 1'000'000;
constexpr std::uint32_t kLeastTowMilliG = 100;
constexpr std::uint32_t kMostTowMilliG = 1000;
constexpr double kMostRescueAirDays = 365.0;

// The bounds of the passengers' tuning (L121), wide of any use: a list short enough to read, a year's
// hours, a save's most people a party (World::kMostParty), and what sums safely.
constexpr std::uint32_t kMostPartiesWaiting = 32;
constexpr std::uint32_t kMostPassengerHours = 8'760;
constexpr std::size_t kMostPartySizes = 64;
constexpr int kMostPassengerWeight = 1'000'000;
constexpr std::int64_t kMostFare = 1'000'000;
constexpr double kMostDueTimes = 100.0;

// The most a banned good's price may be let climb to: past any the brokers' curves reach.
constexpr double kMostWantedMarkup = 10.0;

// The longest a booking's window may be, in hours: a year, past which a reserve would outlive any plan.
constexpr double kMostBookingHours = 365.0 * 24.0;

// The longest a port may take to build: a century.
constexpr std::uint32_t kMostPortDays = 36'500;

// The longest a concession's term may be, in hours: a century, well within its milliseconds' count.
constexpr double kMostConcessionHours = 876'000.0;

// The most totes a region's reserve of an item may hold, and an extraction may take an hour: past any
// world's trade, and far within the counts they are kept in.
constexpr std::uint64_t kMostReserveTotes = 1'000'000'000'000;

// The most times its market's own flow a station's shuttles may carry, past which they carry all there
// is; and the hours of goods a region's people may keep: more than the two a tote can take to reach
// them, an hour to the next round and one on its way, and at most a month.
constexpr double kMostHaulHeadroom = 1'000.0;
constexpr std::uint32_t kLeastPantryHours = 3;
constexpr std::uint32_t kMostPantryHours = 720;

// The most people a colony's founding may bring, and workers an extraction may need: past any world's.
constexpr double kMostFounders = 1'000'000'000.0;
constexpr std::uint64_t kMostWorkers = 1'000'000'000;

// A region's happiness, the most it holds.
constexpr double kMostHappiness = 100.0;


// Whether it names a skill, at a rank from 1 to the skill's last tier.
bool Ranked(const Jettison::Sim::DefinitionRegistry &registry, const SkillRank &skill)
{
	const auto *pSkill = FindAuthored(registry, skill.skillId, &Core::SkillNode::skillId);
	return pSkill != nullptr && skill.rank >= 1 && skill.rank <= pSkill->maxTiers;
}


void CheckTuning(Checker &checker, const Jettison::Sim::DefinitionRegistry &registry)
{
	for (const std::string &name : registry.Names<TuningDefinition>())
	{
		const TuningDefinition &tuning = *registry.Find<TuningDefinition>(name);
		At<TuningDefinition>(checker, name, name);
		checker.Require(
		    FinitePositive(tuning.economy.intervalSeconds) &&
		        tuning.economy.intervalSeconds <= kMaxIntervalSeconds,
		    "economy.intervalSeconds", "must be above 0 and at most a year");
		const WageTaxTuning &wageTax = tuning.economy.wageTax;
		checker.Require(
		    wageTax.minBps >= 0 && wageTax.minBps <= wageTax.initialBps &&
		        wageTax.initialBps <= wageTax.maxBps && wageTax.maxBps <= Core::kWholeBps,
		    "economy.wageTax", "needs 0 <= minBps <= initialBps <= maxBps <= 10000");
		checker.Require(
		    wageTax.stepBps >= 0 && wageTax.stepBps <= Core::kWholeBps &&
		        FiniteNonNegative(wageTax.reservePerPerson) && wageTax.surplusBps >= Core::kWholeBps &&
		        wageTax.surplusBps <= 1'000'000,
		    "economy.wageTax",
		    "needs stepBps in [0, 10000], reservePerPerson at least 0 and surplusBps in [10000, "
		    "1000000]");
		const BasicIncomeTuning &basicIncome = tuning.economy.basicIncome;
		checker.Require(
		    basicIncome.step >= 0 && basicIncome.most >= basicIncome.step &&
		        basicIncome.most <= 1'000'000 && FiniteNonNegative(basicIncome.needBelow) &&
		        basicIncome.needBelow <= basicIncome.enoughAbove && basicIncome.enoughAbove <= 1.0 &&
		        FinitePositive(basicIncome.reserveDays),
		    "economy.basicIncome",
		    "needs 0 <= step <= most <= 1000000, 0 <= needBelow <= enoughAbove <= 1 and reserveDays "
		    "above "
		    "0");

		const MinimumWageTuning &minimumWage = tuning.economy.minimumWage;
		checker.Require(
		    minimumWage.stepBps >= 0 && minimumWage.stepBps <= Core::kWholeBps &&
		        FiniteNonNegative(minimumWage.happinessBelow) && minimumWage.lowerGainsBps >= 0 &&
		        minimumWage.lowerGainsBps < minimumWage.raiseGainsBps,
		    "economy.minimumWage",
		    "needs stepBps in [0, 10000], happinessBelow at least 0 and 0 <= lowerGainsBps < "
		    "raiseGainsBps");

		const StrikeTuning &strikes = tuning.economy.strikes;
		checker.Require(
		    strikes.gainsBps >= 0 && FiniteNonNegative(strikes.happinessBelow) && strikes.days > 0 &&
		        strikes.days <= kMostStrikeDays && strikes.restDays <= kMostStrikeDays &&
		        strikes.raiseBps > 0 && strikes.mostBps >= Core::kWholeBps &&
		        strikes.raiseBps <= strikes.mostBps,
		    "economy.strikes",
		    "needs gainsBps and happinessBelow at least 0, days in [1, 365], restDays at most 365, "
		    "mostBps at least 10000 and raiseBps in [1, mostBps]");

		checker.Require(!tuning.needs.empty(), "needs", "holds none");
		std::set<std::string, std::less<>> needs;
		double healthLost = 0.0;
		for (const NeedDefinition &need : tuning.needs)
		{
			checker.Require(
			    FiniteNonNegative(need.healthLost), "needs",
			    std::format("'{}' healthLost must be at least 0", need.needId));
			healthLost += need.healthLost;
			checker.Require(!need.needId.empty(), "needs", "a needId is required");
			checker.Require(
			    needs.insert(need.needId).second, "needs",
			    std::format("'{}' is given twice", need.needId));
			checker.Require(
			    FinitePositive(need.weight), "needs",
			    std::format("'{}' weight must be above 0", need.needId));
			checker.Require(
			    FinitePositive(need.perThousandPerDay), "needs",
			    std::format("'{}' perThousandPerDay must be above 0", need.needId));
			checker.Require(
			    need.unit.has_value(), "needs", std::format("'{}' unit is required", need.needId));
			std::set<std::string, std::less<>> items;
			for (const ItemSelection &selection : need.items)
			{
				const auto *pItem = FindAuthored(registry, selection.itemId, &Core::ItemNode::itemId);
				checker.Require(
				    pItem != nullptr, "needs",
				    std::format("'{}' item '{}' names nothing", need.needId, selection.itemId));
				checker.Require(
				    items.insert(selection.itemId).second, "needs",
				    std::format("'{}' selects '{}' twice", need.needId, selection.itemId));

				// Met 1:1 in the need's unit: an item in another needs a declared conversion first.
				checker.Require(
				    pItem->unitType == need.unit, "needs",
				    std::format(
				        "'{}' item '{}' is not traded in the need's unit", need.needId,
				        selection.itemId));
			}
		}

		checker.Require(healthLost <= 100.0, "needs", "the healthLost of them all must be at most 100");

		const auto categories = Ids<Core::CategoryNode>(registry, &Core::CategoryNode::categoryId);
		std::set<std::string, std::less<>> buckets;
		std::set<std::string, std::less<>> bucketed;
		for (const DemandBucket &bucket : tuning.optionalGoods)
		{
			checker.Require(!bucket.bucketId.empty(), "optionalGoods", "a bucketId is required");
			checker.Require(
			    buckets.insert(bucket.bucketId).second, "optionalGoods",
			    std::format("'{}' is given twice", bucket.bucketId));
			checker.Require(
			    FiniteNonNegative(bucket.premium), "optionalGoods",
			    std::format("'{}' premium must be at least 0", bucket.bucketId));
			checker.Require(
			    FinitePositive(bucket.demandShare) && bucket.demandShare <= 1.0, "optionalGoods",
			    std::format("'{}' demandShare must be in (0, 1]", bucket.bucketId));
			for (const CategorySelection &selection : bucket.categories)
			{
				checker.Require(
				    categories.contains(selection.categoryId), "optionalGoods",
				    std::format(
				        "'{}' category '{}' names nothing", bucket.bucketId, selection.categoryId));
				checker.Require(
				    bucketed.insert(selection.categoryId).second, "optionalGoods",
				    std::format("'{}' is in more than one bucket", selection.categoryId));
			}
		}

		const ConditionTuning &condition = tuning.condition;
		checker.Require(
		    FiniteNonNegative(condition.initial) && condition.initial <= 100.0, "condition.initial",
		    "must be in [0, 100]");
		for (const auto &[rate, field] :
		     {std::pair{condition.healthPerHour, "condition.healthPerHour"},
		      {condition.happinessPerHour, "condition.happinessPerHour"},
		      {tuning.happiness.wearDays, "happiness.wearDays"},
		      {tuning.happiness.newDays, "happiness.newDays"},
		      {tuning.overwork.wearyDays, "overwork.wearyDays"},
		      {tuning.overwork.restDays, "overwork.restDays"}})
			checker.Require(FinitePositive(rate), field, "must be above 0");

		// The shares are written to a part in a thousand, so they sum to 1 within the binary error.
		constexpr double kShareError = 1e-9;
		std::set<std::string, std::less<>> classes;
		for (const PopulationClass &people : tuning.classes)
		{
			checker.Require(
			    !people.classId.empty() && classes.insert(people.classId).second, "classes",
			    "each needs a classId of its own");
			checker.Require(
			    FinitePositive(people.people) && FiniteNonNegative(people.income) &&
			        FiniteNonNegative(people.wealth),
			    "classes",
			    std::format(
			        "'{}' needs people above 0, and income and wealth not below", people.classId));
		}
		for (const auto share :
		     {&PopulationClass::people, &PopulationClass::income, &PopulationClass::wealth})
		{
			double sum = 0.0;
			for (const PopulationClass &people : tuning.classes)
				sum += people.*share;
			checker.Require(
			    std::abs(sum - 1.0) <= kShareError, "classes",
			    "the people, the income and the wealth must each sum to 1");
		}
		const HappinessTuning &happiness = tuning.happiness;
		checker.Require(
		    FiniteWithin(happiness.spendPerDay, 0.0, 1.0), "happiness.spendPerDay",
		    "must be in [0, 1]");
		checker.Require(
		    FiniteNonNegative(happiness.saveDays), "happiness.saveDays",
		    "must be finite and at least 0");
		checker.Require(
		    FiniteNonNegative(happiness.possessions) && FiniteNonNegative(happiness.somethingNew) &&
		        FiniteNonNegative(happiness.variety) &&
		        happiness.possessions + happiness.somethingNew + happiness.variety <= 100.0,
		    "happiness", "its points must not be below 0 nor sum past 100");
		checker.Require(
		    needs.contains(happiness.varietyNeedId), "happiness.varietyNeedId", "names no need");
		checker.Require(
		    FiniteWithin(condition.healthWorkFloor, 0.0, 1.0), "condition.healthWorkFloor",
		    "must be in [0, 1]");
		checker.Require(
		    FiniteWithin(condition.happinessWorkFloor, 0.0, 1.0), "condition.happinessWorkFloor",
		    "must be in [0, 1]");
		HealthFine above{.belowHealth = 100.0, .fineBps = Core::kWholeBps};
		for (const HealthFine &fine : tuning.healthFines)
		{
			checker.Require(
			    FinitePositive(fine.belowHealth) && fine.belowHealth < above.belowHealth &&
			        fine.fineBps > above.fineBps && fine.fineBps <= 1'000'000,
			    "healthFines",
			    "needs belowHealth falling from under 100 to above 0 and fineBps rising from over "
			    "10000 to at most 1000000");
			above = fine;
		}
		checker.Require(
		    tuning.fines.overrideMaxBps >= Core::kWholeBps && tuning.fines.overrideMaxBps <= 1'000'000,
		    "fines.overrideMaxBps", "must be in [10000, 1000000]");
		const RaidTuning &raids = tuning.raids;
		checker.Require(
		    raids.chanceBps >= 0 && raids.chanceBps <= raids.mostChanceBps &&
		        raids.mostChanceBps <= Core::kWholeBps && raids.creditsPerBps > 0,
		    "raids", "needs 0 <= chanceBps <= mostChanceBps <= 10000 and creditsPerBps above 0");
		checker.Require(
		    raids.leastShareBps > 0 && raids.leastShareBps <= raids.mostShareBps &&
		        raids.mostShareBps <= Core::kWholeBps,
		    "raids", "needs 0 < leastShareBps <= mostShareBps <= 10000");
		const InsuranceTuning &insurance = tuning.insurance;
		checker.Require(
		    insurance.coverBps > 0 && insurance.coverBps <= Core::kWholeBps &&
		        insurance.loadingBps > 0 && insurance.loadingBps <= insurance.mostLoadingBps &&
		        insurance.mostLoadingBps <= 1'000'000 && insurance.reserve > 0 &&
		        insurance.reserve <= Core::kMaxCredits,
		    "insurance",
		    "needs coverBps in [1, 10000], 0 < loadingBps <= mostLoadingBps <= 1000000 and a reserve "
		    "above 0");
		const BookingsTuning &bookings = tuning.bookings;
		checker.Require(
		    FinitePositive(bookings.arrivalHours) && bookings.arrivalHours <= kMostBookingHours &&
		        FinitePositive(bookings.queueHours) && bookings.queueHours <= kMostBookingHours &&
		        bookings.serviceHours > 0 && bookings.serviceHours <= kMostBookingHours,
		    "bookings", "needs each window above 0 hours and at most a year");
		checker.Require(
		    bookings.priorityBps >= 0 && bookings.priorityBps <= bookings.maxPriorityBps &&
		        bookings.maxPriorityBps <= 1'000'000,
		    "bookings.priorityBps", "needs 0 <= priorityBps <= maxPriorityBps <= 1000000");
		const PortTuning &ports = tuning.ports;
		checker.Require(
		    ports.cost > 0 && ports.cost <= Core::kMaxCredits && ports.mobilisationBps >= 0 &&
		        ports.mobilisationBps <= Core::kWholeBps,
		    "ports", "needs a cost above 0 and mobilisationBps in [0, 10000]");
		checker.Require(
		    ports.workDays > 0 && ports.workDays < ports.deadlineDays &&
		        ports.deadlineDays <= kMostPortDays,
		    "ports", "needs 0 < workDays < deadlineDays <= 36500");
		CheckTotes(checker, registry, ports.inputs, "ports.inputs");
		const StationTuning &stations = tuning.stations;
		checker.Require(
		    stations.leastShareBps >= 0 && stations.mostShareBps <= Core::kWholeBps &&
		        stations.shareStepBps > 0 && ShareAllowed(stations, stations.operatorShareBps) &&
		        ShareAllowed(stations, stations.mostShareBps),
		    "stations",
		    "needs 0 <= leastShareBps <= operatorShareBps <= mostShareBps <= 10000, each a whole "
		    "number "
		    "of shareStepBps above the first");
		checker.Require(
		    stations.refitDiscountBps >= 0 && stations.refitDiscountBps < Core::kWholeBps, "stations",
		    "needs refitDiscountBps in [0, 10000)");

		// The least anyone pays for a tier, whatever share is posted, is the discounted list price less
		// the operator's own share, which an operator pays to themselves (Company::UpgradePrice).
		checker.Require(
		    stations.resaleBps > 0 && std::int64_t{stations.resaleBps} * Core::kWholeBps <
		                                  std::int64_t{Core::kWholeBps - stations.refitDiscountBps} *
		                                      (Core::kWholeBps - stations.operatorShareBps),
		    "stations.resaleBps", "must be above 0 and below the least a buyer can pay");
		const PortOperationTuning &operation = ports.operation;
		checker.Require(
		    operation.bidDays > 0 && operation.bidDays < operation.termDays &&
		        operation.termDays <= kMostPortDays && operation.security >= 0 &&
		        operation.security <= Core::kMaxCredits,
		    "ports.operation", "needs 0 < bidDays < termDays <= 36500 and a security of 0 or above");
		checker.Require(
		    ports.publicAfterDays <= kMostPortDays, "ports.publicAfterDays", "needs at most 36500");
		const GateFareTuning &fares = tuning.gateFares;
		checker.Require(
		    fares.minBps > 0 && fares.minBps <= Core::kWholeBps &&
		        std::min(fares.stargateMaxBps, fares.moongateMaxBps) >= Core::kWholeBps &&
		        std::max(fares.stargateMaxBps, fares.moongateMaxBps) <= 1'000'000,
		    "gateFares", "needs 0 < minBps <= 10000 <= each most <= 1000000");
		checker.Require(
		    fares.tollTaxBps >= 0 && fares.tollTaxBps <= Core::kWholeBps, "gateFares.tollTaxBps",
		    "must be in [0, 10000]");
		checker.Require(
		    FinitePositive(tuning.damage.safeSpeed) && tuning.damage.safeSpeed <= kMostSafeSpeed,
		    "damage.safeSpeed", "must be above 0 and at most 100 metres a second");
		checker.Require(
		    tuning.damage.creditsPerTonneSpeedSquared > 0 &&
		        tuning.damage.creditsPerTonneSpeedSquared <= kMostDamageRate,
		    "damage.creditsPerTonneSpeedSquared", "must be in [1, 1000000]");
		const RescueTuning &rescue = tuning.rescue;
		checker.Require(
		    rescue.dockingFees > 0 && rescue.dockingFees <= kMostRescueFees &&
		        rescue.accelerationMilliG >= kLeastTowMilliG &&
		        rescue.accelerationMilliG <= kMostTowMilliG && FinitePositive(rescue.airDays) &&
		        rescue.airDays <= kMostRescueAirDays && FinitePositive(rescue.fuelShare) &&
		        rescue.fuelShare < 1.0,
		    "rescue",
		    "needs dockingFees in [1, 1000000], accelerationMilliG in [100, 1000], airDays above 0 and "
		    "at most 365 and fuelShare above 0 and below 1");
		const CustomsTuning &customs = tuning.customs;
		checker.Require(
		    FinitePositive(customs.hullCubicMetres) && customs.hullBps >= 0 &&
		        customs.hullBps <= Core::kWholeBps && customs.contrabandBps > 0 &&
		        customs.contrabandBps <= Core::kWholeBps && customs.mostBps > 0 &&
		        customs.mostBps <= Core::kWholeBps && customs.fineBps >= 0 &&
		        customs.fineBps <= 1'000'000 && std::isfinite(customs.wantedMarkup) &&
		        customs.wantedMarkup >= 1.0 && customs.wantedMarkup <= kMostWantedMarkup,
		    "customs",
		    "needs hullCubicMetres above 0, hullBps in [0, 10000], contrabandBps and mostBps in [1, "
		    "10000], "
		    "fineBps in [0, 1000000] and wantedMarkup in [1, 10]");
		const SocialTuning &social = tuning.social;
		checker.Require(
		    social.start > 0 && social.start < social.most && social.most <= 10'000 &&
		        social.driftBps > 0 && social.driftBps <= Core::kWholeBps && social.leastCredits > 0 &&
		        social.restDays > 0 && social.restDays <= 365,
		    "social",
		    "needs 0 < start < most <= 10000, driftBps in [1, 10000], leastCredits above 0 and "
		    "restDays "
		    "in [1, 365]");
		const auto within = [&social](int points)
		{ return points >= -social.most && points <= social.most; };
		checker.Require(
		    std::ranges::all_of(
		        std::initializer_list<int>{
		            social.smuggling, social.freightFailed, social.tenderFailed, social.loanDefaulted,
		            social.override, social.passengersFailed},
		        [&](int points) { return points <= 0 && within(points); }) &&
		        std::ranges::all_of(
		            std::initializer_list<int>{
		                social.freightDelivered, social.tenderDelivered, social.loanRepaid,
		                social.passengersBrought},
		            [&](int points) { return points >= 0 && within(points); }),
		    "social", "needs each bad mark in [-most, 0] and each good one in [0, most]");
		const PassengerTuning &passengers = tuning.passengers;
		checker.Require(
		    passengers.mostWaiting > 0 && passengers.mostWaiting <= kMostPartiesWaiting &&
		        passengers.hoursBetween > 0 && passengers.hoursBetween <= kMostPassengerHours &&
		        passengers.waitHours > 0 && passengers.waitHours <= kMostPassengerHours &&
		        passengers.lateHours > 0 && passengers.lateHours <= kMostPassengerHours,
		    "passengers",
		    "needs mostWaiting in [1, 32] and hoursBetween, waitHours and lateHours in [1, 8760]");
		const auto weighs = [](int weight) { return weight >= 0 && weight <= kMostPassengerWeight; };
		checker.Require(
		    !passengers.sizes.empty() && passengers.sizes.size() <= kMostPartySizes &&
		        std::ranges::all_of(passengers.sizes, weighs) &&
		        std::ranges::any_of(passengers.sizes, [](int weight) { return weight > 0; }) &&
		        weighs(passengers.planetWeight) && weighs(passengers.systemWeight) &&
		        weighs(passengers.beyondWeight),
		    "passengers", "needs 1 to 64 sizes, not all 0, and each weight in [0, 1000000]");
		checker.Require(
		    passengers.farePerPerson > 0 && passengers.farePerPerson <= kMostFare &&
		        passengers.farePerHour >= 0 && passengers.farePerHour <= kMostFare &&
		        passengers.householdBps >= 0 && passengers.householdBps <= Core::kWholeBps &&
		        FiniteWithin(passengers.dueHours, 0.0, kMostPassengerHours) &&
		        FiniteWithin(passengers.dueTimes, 0.0, kMostDueTimes) &&
		        FiniteWithin(passengers.airSpareDays, 0.0, kMostRescueAirDays),
		    "passengers",
		    "needs farePerPerson in [1, 1000000], farePerHour in [0, 1000000], householdBps in [0, "
		    "10000], dueHours in [0, 8760], dueTimes in [0, 100] and airSpareDays in [0, 365]");
		const OverworkTuning &overwork = tuning.overwork;
		checker.Require(
		    overwork.maxBps > Core::kWholeBps && overwork.maxBps <= 100'000 &&
		        FiniteNonNegative(overwork.happiness) && overwork.happiness <= 100.0 &&
		        FiniteNonNegative(overwork.health) && overwork.health + healthLost <= 100.0 &&
		        FiniteWithin(overwork.workLost, 0.0, 1.0),
		    "overwork",
		    "needs maxBps in (10000, 100000], happiness in [0, 100], workLost in [0, 1], and health "
		    "not "
		    "below 0 nor, with the needs' healthLost, past 100");
		const PowerTuning &power = tuning.power;
		checker.Require(
		    FiniteNonNegative(power.householdWatts) &&
		        FiniteNonNegative(power.industryWattsPerCredit) &&
		        FiniteWithin(power.unpoweredWork, 0.0, 1.0) && power.unpoweredWork > 0.0 &&
		        FiniteWithin(power.poweredWork, 1.0, 10.0) &&
		        FiniteWithin(power.happiness, 0.0, 100.0) && FiniteWithin(power.buildAt, 0.0, 1.0) &&
		        FiniteNonNegative(power.fuelDays),
		    "power",
		    "needs watts not below 0, unpoweredWork in (0, 1], poweredWork in [1, 10], happiness in "
		    "[0, 100], buildAt in [0, 1] and fuelDays not below 0");
		std::set<FacilityKind> plantKinds;
		bool fuelled = false;
		for (const PowerPlant &plant : power.plants)
		{
			fuelled = fuelled || !plant.fuelItem.empty();
			checker.Require(
			    !plant.stores || !fuelled, "power.plants",
			    "one that stores must burn no fuel and come before every one that does");
			checker.Require(
			    plant.kind && plantKinds.insert(*plant.kind).second && FinitePositive(plant.megawatts),
			    "power.plants", "each needs a kind of its own and megawatts above 0");
			checker.Require(
			    plant.fuelItem.empty()
			        ? plant.fuelTotesPerMegawattDay == 0.0
			        : FindAuthored(registry, plant.fuelItem, &Core::ItemNode::itemId) != nullptr &&
			              FinitePositive(plant.fuelTotesPerMegawattDay),
			    "power.plants",
			    std::format(
			        "fuel '{}' must be an item burned above 0 totes, or none at 0", plant.fuelItem));
		}
		const ComputeTuning &compute = tuning.compute;
		checker.Require(
		    FinitePositive(compute.farmCompute) && FiniteNonNegative(compute.farmMegawatts) &&
		        FiniteNonNegative(compute.labMegawatts) && FinitePositive(compute.computePerThousand) &&
		        FinitePositive(compute.wearDays) && FinitePositive(compute.capabilityDays) &&
		        FiniteWithin(compute.automation, 0.0, 10.0) &&
		        FiniteWithin(compute.research, 0.0, 10.0),
		    "compute",
		    "needs farmCompute, computePerThousand, wearDays and capabilityDays above 0, megawatts not "
		    "below 0, and automation and research in [0, 10]");
		CheckTotes(checker, registry, compute.worn, "compute.worn");
		checker.Require(
		    FinitePositive(tuning.production.batchSeconds), "production.batchSeconds",
		    "must be above 0");
		checker.Require(
		    FiniteWithin(tuning.production.wageShare, 0.0, 1.0) && tuning.production.wageShare < 1.0,
		    "production.wageShare", "must be in [0, 1)");

		// The normal wage is wageShare of a good's base price, which a raised one is held to at most.
		checker.Require(
		    tuning.economy.minimumWage.mostBps >= Core::kWholeBps &&
		        tuning.production.wageShare *
		                std::max(tuning.economy.minimumWage.mostBps, tuning.economy.strikes.mostBps) <=
		            static_cast<double>(Core::kWholeBps),
		    "economy.minimumWage.mostBps",
		    "must be at least 10000 and, with strikes.mostBps, leave production.wageShare at most 1");
		checker.Require(
		    FiniteWithin(tuning.production.recipeWageShare, 0.0, 1.0), "production.recipeWageShare",
		    "must be in [0, 1]");
		checker.Require(
		    tuning.production.unsoldBatches >= 1 && tuning.production.unsoldBatches <= 1'000,
		    "production.unsoldBatches", "must be in [1, 1000]");

		checker.Require(
		    FinitePositive(tuning.lifeSupport.oxygenKilogramsPerOccupantDay),
		    "lifeSupport.oxygenKilogramsPerOccupantDay", "must be above 0");
		checker.Require(
		    FinitePositive(tuning.lifeSupport.cartridgeOccupantDays),
		    "lifeSupport.cartridgeOccupantDays", "must be above 0");
		checker.Require(
		    FinitePositive(tuning.lifeSupport.exchangeSeconds), "lifeSupport.exchangeSeconds",
		    "must be above 0");
		checker.Require(
		    tuning.lifeSupport.exchangeFee >= 0 && tuning.lifeSupport.exchangeFee <= Core::kMaxCredits,
		    "lifeSupport.exchangeFee", "must be a whole number of credits the ledger holds");
		const std::vector<double> &shares = tuning.lifeSupport.recyclerShares;
		checker.Require(
		    std::ranges::all_of(shares, [](double share) { return share > 0.0 && share < 1.0; }) &&
		        std::ranges::adjacent_find(shares, std::greater_equal{}) == shares.end(),
		    "lifeSupport.recyclerShares", "must ascend, each above 0 and below 1");
		for (const std::string &skillName : registry.Names<Core::SkillNode>())
		{
			const Core::SkillNode &skill = *registry.Find<Core::SkillNode>(skillName);
			checker.Require(
			    skill.targetEffectID != "AlgaeRecycler" ||
			        std::cmp_less_equal(skill.maxTiers, shares.size()),
			    "lifeSupport.recyclerShares",
			    std::format("has no share for every tier of '{}'", skill.skillId));
		}
		for (const auto &[itemId, unit, field] :
		     {std::tuple{
		          tuning.lifeSupport.oxygenItemId, Core::TradeUnit::Kilogram,
		          "lifeSupport.oxygenItemId"},
		      {tuning.lifeSupport.cartridgeItemId, Core::TradeUnit::Unit,
		       "lifeSupport.cartridgeItemId"},
		      {tuning.fuel.reactionMassItemId, Core::TradeUnit::Kilogram, "fuel.reactionMassItemId"}})
		{
			const auto *pItem = FindAuthored(registry, itemId, &Core::ItemNode::itemId);
			checker.Require(
			    pItem != nullptr && pItem->unitType == unit, field,
			    std::format("'{}' names no item traded in its unit", itemId));
		}
		const FuelTuning &fuel = tuning.fuel;
		checker.Require(
		    FiniteNonNegative(fuel.tankTonnesPerTonne), "fuel.tankTonnesPerTonne",
		    "must not be below 0");
		checker.Require(
		    FiniteNonNegative(fuel.occupantKilograms), "fuel.occupantKilograms", "must not be below 0");
		checker.Require(
		    !fuel.thrustSharesBps.empty() && std::ranges::all_of(
		                                         fuel.thrustSharesBps, [](std::uint32_t bps)
		                                         { return bps > 0 && bps <= Core::kWholeBps; }),
		    "fuel.thrustSharesBps", "must name at least one, each in [1, 10000]");
		checker.Require(
		    FinitePositive(fuel.legAllowanceSeconds), "fuel.legAllowanceSeconds", "must be above 0");
		checker.Require(
		    FiniteWithin(fuel.magazineFillShare, 0.0, 1.0), "fuel.magazineFillShare",
		    "must be in [0, 1]");
		checker.Require(
		    FinitePositive(tuning.autopilot.goodTradeShare) && tuning.autopilot.goodTradeShare <= 1.0,
		    "autopilot.goodTradeShare", "must be above 0 and at most 1");
		checker.Require(
		    tuning.autopilot.haulersPerGood > 0, "autopilot.haulersPerGood", "must be above 0");
		checker.Require(
		    FinitePositive(tuning.autopilot.cutLossHours), "autopilot.cutLossHours", "must be above 0");
		checker.Require(
		    FiniteNonNegative(tuning.autopilot.volumeWeight), "autopilot.volumeWeight",
		    "must not be below 0");
		checker.Require(
		    std::ranges::all_of(tuning.autopilot.margins, FinitePositive) &&
		        std::ranges::is_sorted(tuning.autopilot.margins, std::greater{}),
		    "autopilot.margins", "must each be above 0, the best first");
		for (const auto &[handicap, block] :
		     {std::pair{&tuning.autopilot.players, "autopilot.players."},
		      std::pair{&tuning.autopilot.world, "autopilot.world."}})
		{
			for (const auto &[hours, key] :
			     {std::pair{handicap->dockedHours, "dockedHours"},
			      std::pair{handicap->choosingHours, "choosingHours"},
			      std::pair{handicap->biddingHours, "biddingHours"}})
				checker.Require(
				    FiniteNonNegative(hours), std::string{block} + key, "must not be below 0");
			checker.Require(
			    FinitePositive(handicap->lotShare) && handicap->lotShare <= 1.0,
			    std::string{block} + "lotShare", "must be above 0 and at most 1");
		}
		const ScoutingTuning &scouting = tuning.autopilot.scouting;
		for (const auto &[value, key] :
		     {std::pair{tuning.autopilot.routeIdleHours, "autopilot.routeIdleHours"},
		      std::pair{scouting.idleHours, "autopilot.scouting.idleHours"},
		      std::pair{scouting.oldReportHours, "autopilot.scouting.oldReportHours"},
		      std::pair{scouting.mostDays, "autopilot.scouting.mostDays"}})
			checker.Require(FinitePositive(value), key, "must be above 0");
		checker.Require(
		    std::isfinite(scouting.againDays) && scouting.againDays > scouting.mostDays,
		    "autopilot.scouting.againDays", "must be above autopilot.scouting.mostDays");
		checker.Require(
		    FinitePositive(scouting.costShare) && scouting.costShare <= 1.0,
		    "autopilot.scouting.costShare", "must be above 0 and at most 1");
		checker.Require(
		    tuning.company.startingCredits > 0, "company.startingCredits", "must be above 0");
		checker.Require(tuning.company.foundingPrice > 0, "company.foundingPrice", "must be above 0");
		const RegionPriceTuning &regionPrice = tuning.company.regionPrice;
		checker.Require(
		    regionPrice.creditsPerPersonRank > 0.0 && std::isfinite(regionPrice.creditsPerPersonRank),
		    "company.regionPrice.creditsPerPersonRank", "must be finite and above 0");
		checker.Require(
		    regionPrice.mostUnhappyDiscount >= 0.0 && regionPrice.mostUnhappyDiscount < 1.0,
		    "company.regionPrice.mostUnhappyDiscount", "must be in [0, 1)");
		checker.Require(
		    regionPrice.portfolioGrowth >= 1.0 && std::isfinite(regionPrice.portfolioGrowth),
		    "company.regionPrice.portfolioGrowth", "must be finite and at least 1");
		checker.Require(
		    tuning.company.npcReserveTimes >= 1, "company.npcReserveTimes", "must be at least 1");
		checker.Require(tuning.company.mostShips >= 1, "company.mostShips", "must be at least 1");
		checker.Require(
		    tuning.company.starterGateShare >= 0.0 && tuning.company.starterGateShare <= 1.0,
		    "company.starterGateShare", "must be in [0, 1]");
		const LobbyTuning &lobby = tuning.company.lobby;
		checker.Require(
		    FiniteNonNegative(lobby.perPersonDay) && lobby.termDays > 0 &&
		        lobby.termDays <= kMostPortDays &&
		        FiniteWithin(lobby.resistHappiness, 0.0, kMostHappiness),
		    "company.lobby",
		    "needs a perPersonDay of 0 or more, termDays from 1 to 36,500 and a resistHappiness in "
		    "[0, 100]");
		checker.Require(tuning.licence.feeCredits >= 0, "licence.feeCredits", "must not be below 0");
		checker.Require(
		    tuning.market.listingFeeBps >= 0 && tuning.market.listingFeeBps <= Core::kWholeBps,
		    "market.listingFeeBps", "must be in [0, 10000]");
		checker.Require(
		    FiniteNonNegative(tuning.market.orderLifeSeconds), "market.orderLifeSeconds",
		    "must be finite and not below 0");
		checker.Require(
		    FinitePositive(tuning.market.salesWindowSeconds), "market.salesWindowSeconds",
		    "must be above 0");
		checker.Require(
		    FinitePositive(tuning.market.reportDelaySeconds), "market.reportDelaySeconds",
		    "must be above 0");
		checker.Require(
		    FinitePositive(tuning.market.farReportDelaySeconds), "market.farReportDelaySeconds",
		    "must be above 0");
		checker.Require(
		    tuning.market.consignmentFeePerToteDay >= 0, "market.consignmentFeePerToteDay",
		    "must not be below 0");
		checker.Require(tuning.market.reportPrice >= 0, "market.reportPrice", "must not be below 0");
		checker.Require(
		    tuning.market.forwardMarginBps >= 1 &&
		        tuning.market.forwardMarginBps <= static_cast<int>(Core::kWholeBps),
		    "market.forwardMarginBps", "must be 1 to 10,000");
		checker.Require(
		    tuning.market.forwardMostDays >= 1, "market.forwardMostDays", "must be at least 1");
		checker.Require(tuning.market.auctionDays >= 1, "market.auctionDays", "must be at least 1");
		checker.Require(tuning.market.loanMostDays >= 1, "market.loanMostDays", "must be at least 1");
		for (const auto &[bps, field] :
		     {std::pair{tuning.market.auctionReserveBps, "market.auctionReserveBps"},
		      std::pair{tuning.market.auctionRaiseBps, "market.auctionRaiseBps"}})
			checker.Require(
			    bps >= 1 && bps <= static_cast<int>(Core::kWholeBps), field, "must be 1 to 10,000");
		checker.Require(
		    tuning.market.consignmentCompanyTotes <= tuning.market.consignmentMarketTotes &&
		        tuning.market.consignmentMarketTotes <= Core::kMaxWarehouseTotes,
		    "market.consignmentMarketTotes",
		    "must be at least market.consignmentCompanyTotes and within a warehouse's totes");
		std::set<std::string, std::less<>> charged;
		for (const ClassChargesTuning &fees : tuning.charges.padClasses)
		{
			checker.Require(
			    registry.Find<Jettison::Dock::BerthClassDefinition>(fees.padClass) != nullptr,
			    "charges.padClasses", std::format("'{}' names no pad class", fees.padClass));
			checker.Require(
			    charged.insert(fees.padClass).second, "charges.padClasses",
			    std::format("'{}' is charged twice", fees.padClass));
			checker.Require(
			    fees.dockingFee >= 0 && fees.berthFeePerHour >= 0, "charges.padClasses",
			    std::format("'{}' has a fee below 0", fees.padClass));
		}
		for (const std::string &padClass : registry.Names<Jettison::Dock::BerthClassDefinition>())
			checker.Require(
			    charged.contains(padClass), "charges.padClasses",
			    std::format("pad class '{}' has no fees", padClass));
		checker.Require(
		    tuning.charges.berthFeePerOccupantHour >= 0, "charges.berthFeePerOccupantHour",
		    "must not be below 0");
		checker.Require(
		    tuning.charges.maxArrearsRateBps >= 0 && tuning.charges.maxArrearsRateBps <= 1'000'000,
		    "charges.maxArrearsRateBps", "must be in [0, 1000000]");
		checker.Require(
		    tuning.charges.arrearsRateBps >= 0 &&
		        tuning.charges.arrearsRateBps <= tuning.charges.maxArrearsRateBps,
		    "charges.arrearsRateBps", "must be in [0, charges.maxArrearsRateBps]");
		checker.Require(
		    tuning.charges.seizureGraceDays >= 0 && tuning.charges.seizureGraceDays <= 36'500,
		    "charges.seizureGraceDays", "must be in [0, 36500]");
		const PricingTuning &pricing = tuning.charges.pricing;
		checker.Require(
		    pricing.lowerBelowBps >= 0 && pricing.lowerBelowBps <= pricing.raiseAboveBps &&
		        pricing.raiseAboveBps <= Core::kWholeBps,
		    "charges.pricing", "needs 0 <= lowerBelowBps <= raiseAboveBps <= 10000");
		checker.Require(
		    pricing.stepBps >= 0 && pricing.stepBps <= 1'000'000 && pricing.minLevelBps >= 0 &&
		        pricing.minLevelBps <= Core::kWholeBps && pricing.maxLevelBps >= Core::kWholeBps &&
		        pricing.maxLevelBps <= 1'000'000,
		    "charges.pricing",
		    "needs stepBps in [0, 1000000] and 0 <= minLevelBps <= 10000 <= maxLevelBps <= 1000000");
		checker.Require(
		    tuning.credit.repayShareBps >= 0 &&
		        tuning.credit.repayShareBps <= tuning.credit.defaultShareBps &&
		        tuning.credit.defaultShareBps <= Core::kWholeBps,
		    "credit.repayShareBps", "needs 0 <= repayShareBps <= defaultShareBps <= 10000");
		checker.Require(
		    tuning.credit.graceDays >= 1 && tuning.credit.graceDays <= 36'500, "credit.graceDays",
		    "must be in [1, 36500]");
		checker.Require(
		    std::isfinite(tuning.credit.claimPerPerson) && tuning.credit.claimPerPerson >= 0.0,
		    "credit.claimPerPerson", "must be finite and at least 0");
		checker.Require(
		    tuning.credit.npcShareBps >= 0 && tuning.credit.npcShareBps <= Core::kWholeBps,
		    "credit.npcShareBps", "must be in [0, 10000]");
		checker.Require(
		    tuning.brokers.treasury >= 0 && tuning.brokers.treasury <= kMaxFunds, "brokers.treasury",
		    "must be in [0, 2^62]");
		checker.Require(
		    tuning.brokers.spreadBps >= 0 && tuning.brokers.spreadBps < Core::kHalfSpreadScale,
		    "brokers.spreadBps", std::format("must be in [0, {})", Core::kHalfSpreadScale));
		checker.Require(
		    FinitePositive(tuning.concessions.termHours) &&
		        tuning.concessions.termHours <= kMostConcessionHours,
		    "concessions.termHours", "must be above 0 and at most a century");
		const ExtractionTuning &extraction = tuning.extraction;
		checker.Require(
		    extraction.upkeep >= 0 && extraction.upkeep <= Core::kMaxCredits &&
		        extraction.totesPerHour > 0 && extraction.totesPerHour <= kMostReserveTotes,
		    "extraction", "needs an upkeep of 0 or more credits and totesPerHour above 0");
		CheckTotes(checker, registry, extraction.inputs, "extraction.inputs");
		checker.Require(
		    extraction.workers > 0 && extraction.workers <= kMostWorkers &&
		        extraction.wagePerWorkerHour >= 0 &&
		        extraction.wagePerWorkerHour <=
		            Core::kMaxCredits / static_cast<std::int64_t>(kMostWorkers) &&
		        extraction.workersPerRobot > 0 && extraction.workersPerRobot <= extraction.workers &&
		        FindAuthored(registry, extraction.robotItem, &Core::ItemNode::itemId) != nullptr,
		    "extraction",
		    "needs workers, a wage of 0 or more, a robot item and the workers a robot is");
		const HaulageTuning &haulage = tuning.haulage;
		checker.Require(
		    haulage.handlingBps >= 0 && haulage.handlingBps <= haulage.mostHandlingBps &&
		        haulage.mostHandlingBps <= Core::kWholeBps,
		    "haulage", "needs 0 <= handlingBps <= mostHandlingBps <= 10000");
		checker.Require(
		    haulage.crewBps >= 0 && haulage.crewBps <= haulage.haulBps &&
		        haulage.haulBps <= haulage.mostHaulBps && haulage.mostHaulBps <= Core::kWholeBps,
		    "haulage", "needs 0 <= crewBps <= haulBps <= mostHaulBps <= 10000");
		checker.Require(
		    FinitePositive(haulage.headroom) && haulage.headroom <= kMostHaulHeadroom &&
		        haulage.leastTotesPerHour > 0 && haulage.leastTotesPerHour <= kMostReserveTotes &&
		        haulage.pantryHours >= kLeastPantryHours && haulage.pantryHours <= kMostPantryHours,
		    "haulage",
		    std::format(
		        "needs a headroom above 0 and at most {}, leastTotesPerHour above 0 and pantryHours "
		        "in [{}, {}]",
		        kMostHaulHeadroom, kLeastPantryHours, kMostPantryHours));
		CheckTotes(checker, registry, tuning.colony.inputs, "colony.inputs");
		const ExpeditionTuning &expeditions = tuning.expeditions;
		checker.Require(
		    expeditions.services > 0 && expeditions.services <= Core::kMaxCredits / 2 &&
		        expeditions.mobilisationBps >= 0 && expeditions.mobilisationBps <= Core::kWholeBps &&
		        expeditions.contingencyBps >= 0 && expeditions.contingencyBps <= Core::kWholeBps &&
		        expeditions.workDays > 0 && expeditions.workDays < expeditions.deadlineDays &&
		        expeditions.deadlineDays <= kMostPortDays &&
		        std::isfinite(expeditions.priorityPremium) && expeditions.priorityPremium >= 0.0 &&
		        expeditions.publicEquipment >= 0,
		    "expeditions",
		    "needs services above 0, mobilisationBps and contingencyBps in [0, 10000], 0 < workDays < "
		    "deadlineDays <= 36500, a priorityPremium and a publicEquipment of 0 or more");
		checker.Require(
		    std::isfinite(expeditions.ftlMultiple) && expeditions.ftlMultiple > 1.0 &&
		        FinitePositive(expeditions.pacing) && FinitePositive(expeditions.leastLightYears) &&
		        FinitePositive(expeditions.commissioningHours) &&
		        expeditions.commissioningHours <= kMostConcessionHours &&
		        FiniteWithin(expeditions.laneSecondsPerLightYear, 0.0, kMaxIntervalSeconds),
		    "expeditions",
		    "needs an ftlMultiple above 1, a pacing, leastLightYears and commissioningHours above 0, "
		    "and laneSecondsPerLightYear of 0 or more");
		CheckTotes(checker, registry, expeditions.inputs, "expeditions.inputs");
		CheckTotes(checker, registry, {expeditions.crossing}, "expeditions.crossing");
		checker.Require(
		    FinitePositive(expeditions.crossingLightYears), "expeditions.crossingLightYears",
		    "must be above 0");
		checker.Require(
		    FinitePositive(tuning.colony.founders) && tuning.colony.founders <= kMostFounders &&
		        FiniteWithin(tuning.colony.growthPerDay, 0.0, 1.0) &&
		        FiniteWithin(tuning.colony.emigrationFloor, 0.0, kMostFounders),
		    "colony",
		    "needs founders above 0, a growthPerDay in [0, 1] and an emigrationFloor of 0 or more");
		checker.Require(
		    tuning.colony.deposit >= 0 && tuning.colony.deposit <= Core::kMaxCredits &&
		        tuning.colony.chargeBps >= 0 && tuning.colony.chargeBps <= Core::kWholeBps &&
		        tuning.colony.deadlineDays > 0 && tuning.colony.failDays > 0 &&
		        tuning.colony.portGraceDays > 0 && FiniteWithin(tuning.colony.shortShare, 0.0, 1.0),
		    "colony",
		    "needs a deposit of 0 or more, a chargeBps in [0, 10000], deadlineDays, failDays and "
		    "portGraceDays above 0, and a shortShare in [0, 1]");
		// Each a quarter at most of what is left beside a port's cost, so a company can hold them all
		// and its kind of world's treasury.
		const CapitalTuning &capital = tuning.colony.capital;
		const std::int64_t mostCapital = (Core::kMaxCredits - ports.cost) / 4;
		checker.Require(
		    std::min({capital.employer, capital.households, capital.broker}) >= 0 &&
		        std::max({capital.employer, capital.households, capital.broker}) <= mostCapital,
		    "colony.capital", "needs credits of 0 or more that a company can hold with a port's cost");
		std::set<WorldKind> kinds;
		double weights = 0.0;
		for (const ColonyWorld &world : tuning.colony.worlds)
		{
			checker.Require(
			    world.kind && world.kind != WorldKind::Developed && kinds.insert(*world.kind).second &&
			        FiniteNonNegative(world.weight) && world.treasury >= 0 &&
			        world.treasury <= mostCapital,
			    "colony.worlds",
			    "needs each a kind given once, none of them Developed, a weight of 0 or more and a "
			    "treasury a company can hold with a port's cost");
			weights += world.weight;

			// Its market's rows (L90), each made its region's: a good listed once, made from the land
			// alone.
			std::set<std::string, std::less<>> listed;
			for (const MarketEntry &entry : world.market)
				checker.Require(
				    FindAuthored(registry, entry.itemId, &Core::ItemNode::itemId) != nullptr &&
				        listed.insert(entry.itemId).second && entry.regionId.empty() &&
				        entry.recipeId.empty() && FiniteNonNegative(entry.production) &&
				        FiniteNonNegative(entry.demand) && entry.stock <= Core::kMaxWarehouseTotes,
				    "colony.worlds.market",
				    std::format(
				        "'{}' needs an item listed once, no region or recipe, rates of 0 or more and "
				        "the stock a warehouse holds",
				        entry.itemId));
		}
		checker.Require(FinitePositive(weights), "colony.worlds", "needs a weight above 0");
		const auto *pSettler =
		    FindAuthored(registry, tuning.colony.settlerItem, &Core::ItemNode::itemId);
		const auto settlers =
		    std::ranges::find(tuning.colony.inputs, tuning.colony.settlerItem, &ItemTotes::itemId);
		checker.Require(
		    pSettler && settlers != tuning.colony.inputs.end() &&
		        static_cast<double>(settlers->totes) * UnitsPerTote(*pSettler) ==
		            tuning.colony.founders,
		    "colony.settlerItem", "must be an item colony.inputs carry exactly the founders of");
		std::map<std::string, double, std::less<>> relieved;
		for (const TerraformStage &stage : tuning.colony.terraforming)
		{
			checker.Require(
			    !stage.stageId.empty() && stage.days > 0 && stage.days <= kMostPortDays &&
			        FiniteNonNegative(stage.growth),
			    "colony.terraforming",
			    "needs a stageId, days in [1, 36500] and a growth of 0 or more in each stage");
			CheckTotes(checker, registry, stage.inputsPerDay, "colony.terraforming.inputsPerDay");
			for (const ItemTotes &input : stage.inputsPerDay)
				checker.Require(
				    std::ranges::none_of(
				        tuning.needs,
				        [&](const NeedDefinition &need)
				        {
					        return std::ranges::find(
					                   need.items, input.itemId, &ItemSelection::itemId) !=
					               need.items.end();
				        }),
				    "colony.terraforming.inputsPerDay",
				    std::format("'{}' is a need's, which its people would use up", input.itemId));
			for (const NeedRelief &relief : stage.relief)
			{
				const double met = relieved[relief.needId] += relief.share;
				checker.Require(
				    FiniteNonNegative(relief.share) && met <= 1.0 &&
				        std::ranges::find(tuning.needs, relief.needId, &NeedDefinition::needId) !=
				            tuning.needs.end(),
				    "colony.terraforming.relief",
				    std::format("'{}' must be a need, its shares at most 1 in all", relief.needId));
			}
		}
		const FrontierTuning &frontier = tuning.frontier;
		checker.Require(
		    FiniteWithin(frontier.peoplePerShip, 0.0, kMostFounders) && frontier.intervalDays > 0 &&
		        frontier.intervalDays <= kMostPortDays && FinitePositive(frontier.edgeLightYears) &&
		        frontier.mostPlanets > 0 && frontier.mostPlanets <= kMostFrontierPlanets &&
		        frontier.mostSystems > 0 && frontier.mostSystems <= kMostFrontierSystems,
		    "frontier",
		    std::format(
		        "needs peoplePerShip of 0 or more, intervalDays and edgeLightYears above 0, "
		        "mostPlanets in [1, {}] and mostSystems in [1, {}]",
		        kMostFrontierPlanets, kMostFrontierSystems));
		CheckTotes(checker, registry, frontier.deposits, "frontier.deposits");
		checker.Require(
		    tuning.moongates.services > 0 && tuning.moongates.services <= Core::kMaxCredits / 2,
		    "moongates.services", "must be above 0 and at most 2^61");
		CheckTotes(checker, registry, tuning.moongates.inputs, "moongates.inputs");
		checker.Require(
		    FiniteWithin(tuning.procurement.performanceSecurityRate, 0.0, 1.0),
		    "procurement.performanceSecurityRate", "must be in [0, 1]");
		const ProcurementTuning &procurement = tuning.procurement;
		const auto window = [](std::uint32_t days, std::uint32_t least, std::uint32_t most)
		{ return least >= 1 && least <= days && days <= most; };
		checker.Require(
		    window(procurement.aiBidDays, procurement.minBidDays, procurement.maxBidDays) &&
		        window(
		            procurement.aiDeliveryDays, procurement.minDeliveryDays,
		            procurement.maxDeliveryDays),
		    "procurement",
		    "needs 1 <= minBidDays <= aiBidDays <= maxBidDays and the same of the delivery days");
		checker.Require(
		    procurement.maxOpenTenders >= 1 && procurement.maxBids >= 1 &&
		        procurement.keptClosed >= 1 && procurement.untakenDays >= 1,
		    "procurement", "needs maxOpenTenders, maxBids, keptClosed and untakenDays above 0");
		checker.Require(
		    procurement.mostBudgetTimes >= 1, "procurement.mostBudgetTimes", "must be at least 1");
		checker.Require(
		    FiniteWithin(procurement.corruption, 0.0, 1.0) &&
		        FiniteWithin(procurement.maxInfluenceShare, 0.0, 1.0),
		    "procurement", "needs corruption and maxInfluenceShare in [0, 1]");
		const CorruptionBandTuning &bands = procurement.corruptionBands;
		checker.Require(
		    FiniteWithin(bands.cleanBelow, 0.0, 1.0) && bands.cleanBelow < bands.lowBelow &&
		        bands.lowBelow < bands.moderateBelow && bands.moderateBelow < bands.highBelow &&
		        FiniteWithin(bands.highBelow, 0.0, 1.0),
		    "procurement.corruptionBands", "need ascending thresholds within [0, 1]");

		std::set<std::string, std::less<>> recipes;
		for (const RecipeDefinition &recipe : tuning.recipes)
		{
			checker.Require(!recipe.recipeId.empty(), "recipes", "a recipeId is required");
			checker.Require(
			    recipes.insert(recipe.recipeId).second, "recipes",
			    std::format("'{}' is given twice", recipe.recipeId));
			CheckTotes(checker, registry, recipe.inputs, "recipes");
			CheckTotes(checker, registry, recipe.outputs, "recipes");
			checker.Require(
			    std::isfinite(recipe.drawTimes) && recipe.drawTimes >= 0.0, "recipes",
			    std::format("'{}' drawTimes must be 0 or above", recipe.recipeId));
			checker.Require(
			    recipe.skillId.empty() || Ranked(registry, {recipe.skillId, 1}), "recipes",
			    std::format("'{}' needs '{}', which names no skill", recipe.recipeId, recipe.skillId));
		}
		std::set<std::string, std::less<>> projects;
		std::set<std::pair<std::string, int>> taught;
		bool port = false;
		for (const ProjectDefinition &project : tuning.projects)
		{
			checker.Require(!project.projectId.empty(), "projects", "a projectId is required");
			checker.Require(
			    projects.insert(project.projectId).second, "projects",
			    std::format("'{}' is given twice", project.projectId));
			for (const SkillRank &skill : project.requiredSkills)
				checker.Require(
				    Ranked(registry, skill), "projects",
				    std::format(
				        "'{}' requires '{}' at rank {}, which names no skill and rank",
				        project.projectId, skill.skillId, skill.rank));
			CheckTotes(checker, registry, project.inputs, "projects");
			checker.Require(
			    project.lotCredits >= 0, "projects",
			    std::format("'{}' lotCredits must not be below 0", project.projectId));
			checker.Require(
			    project.workDays > 0, "projects",
			    std::format("'{}' workDays must be above 0", project.projectId));
			checker.Require(
			    std::isfinite(project.priorityPremium) && project.priorityPremium >= 0.0, "projects",
			    std::format("'{}' priorityPremium must be 0 or above", project.projectId));
			checker.Require(
			    (project.unlocksRecipe.empty() ? 0 : 1) + (project.teachesSkill.empty() ? 0 : 1) +
			            (project.buildsPort ? 1 : 0) + (project.builds ? 1 : 0) ==
			        1,
			    "projects",
			    std::format(
			        "'{}' must unlock a recipe, teach a skill, build a port or build a facility, one "
			        "of the four",
			        project.projectId));
			checker.Require(
			    FiniteWithin(project.capability, 0.0, 1.0), "projects",
			    std::format("'{}' capability must be in [0, 1]", project.projectId));
			checker.Require(
			    !project.builds || project.builds == FacilityKind::ServerFarm ||
			        project.builds == FacilityKind::AiLab ||
			        project.builds == FacilityKind::Remediation ||
			        Contains(tuning.power.plants, project.builds, &PowerPlant::kind) ||
			        Contains(tuning.recipes, project.builds, &RecipeDefinition::facility),
			    "projects",
			    std::format(
			        "'{}' builds what is no power plant, server farm, AI lab or remediation and no "
			        "recipe is worked in",
			        project.projectId));
			checker.Require(
			    !project.buildsPort || !std::exchange(port, true), "projects",
			    std::format("'{}' builds a port, as another does", project.projectId));
			checker.Require(
			    project.unlocksRecipe.empty() || recipes.contains(project.unlocksRecipe), "projects",
			    std::format(
			        "'{}' unlocks '{}', which names no recipe", project.projectId,
			        project.unlocksRecipe));
			if (project.teachesSkill.empty())
				continue;
			checker.Require(
			    Ranked(registry, {project.teachesSkill, project.rank}), "projects",
			    std::format(
			        "'{}' teaches '{}' at rank {}, which names no skill and rank", project.projectId,
			        project.teachesSkill, project.rank));
			checker.Require(
			    taught.emplace(project.teachesSkill, project.rank).second, "projects",
			    std::format(
			        "'{}' teaches '{}' at rank {}, as another does", project.projectId,
			        project.teachesSkill, project.rank));
		}
		const RanksTuning &ranks = tuning.ranks;
		checker.Require(
		    std::isfinite(ranks.upkeepDays) && ranks.upkeepDays > 0.0 &&
		        std::isfinite(ranks.keptDays) && ranks.keptDays >= 1.0 &&
		        std::isfinite(ranks.upkeepMarkup) && ranks.upkeepMarkup > 0.0,
		    "ranks", "needs upkeepDays and upkeepMarkup above 0 and keptDays from 1");
		checker.Require(
		    FiniteWithin(ranks.upkeepFloor, 0.0, 1.0) && FiniteWithin(ranks.climbKept, 0.0, 1.0) &&
		        std::ranges::all_of(
		            ranks.recycled, [](double share) { return FiniteWithin(share, 0.0, 1.0); }),
		    "ranks", "upkeepFloor, climbKept and each of recycled must be in [0, 1]");
		checker.Require(
		    ranks.recycled.empty() ||
		        Ranked(registry, {ranks.recyclingSkill, static_cast<int>(ranks.recycled.size())}),
		    "ranks",
		    std::format("recyclingSkill '{}' has no rank for each of recycled", ranks.recyclingSkill));
		const auto itemsNamed = [&](const std::vector<ItemSelection> &items)
		{
			for (const ItemSelection &item : items)
			{
				const auto *pItem = FindAuthored(registry, item.itemId, &Core::ItemNode::itemId);
				checker.Require(
				    pItem != nullptr, "ranks", std::format("'{}' names no item", item.itemId));
			}
		};
		itemsNamed(ranks.recycledItems);
		checker.Require(
		    FiniteNonNegative(tuning.remediation.output), "remediation",
		    "needs an output of 0 or more");
		for (const ItemSelection &item : tuning.remediation.items)
			checker.Require(
			    FindAuthored(registry, item.itemId, &Core::ItemNode::itemId) != nullptr, "remediation",
			    std::format("'{}' names no item", item.itemId));
		std::set<std::string, std::less<>> ranked;
		for (const RankedSkill &skill : ranks.skills)
		{
			checker.Require(
			    Ranked(registry, {skill.skillId, 1}) && ranked.insert(skill.skillId).second, "ranks",
			    std::format("'{}' names no skill, or is given twice", skill.skillId));
			checker.Require(
			    FiniteNonNegative(skill.outputPerRank) && FiniteNonNegative(skill.happinessPerRank),
			    "ranks",
			    std::format(
			        "'{}' outputPerRank and happinessPerRank must be finite and not below 0",
			        skill.skillId));
			itemsNamed(skill.items);
			checker.Require(
			    std::ranges::all_of(
			        skill.facilities,
			        [&](const FacilitySelection &facility)
			        {
				        return facility.kind == FacilityKind::ServerFarm ||
				               (facility.kind &&
				                Contains(tuning.power.plants, facility.kind, &PowerPlant::kind));
			        }),
			    "ranks",
			    std::format(
			        "'{}' facilities must each be a power plant or a server farm", skill.skillId));
		}
	}
}


// Each selection names a definition of its type, once.
template <typename T, typename Selection>
void CheckSelections(
    Checker &checker, const Jettison::Sim::DefinitionRegistry &registry,
    const std::vector<Selection> &selections, std::string Selection::*selected, std::string T::*id,
    std::string_view field)
{
	std::set<std::string, std::less<>> seen;
	for (const Selection &selection : selections)
	{
		const std::string &wanted = selection.*selected;
		checker.Require(
		    FindAuthored(registry, wanted, id) != nullptr, field,
		    std::format("'{}' names nothing", wanted));
		checker.Require(seen.insert(wanted).second, field, std::format("selects '{}' twice", wanted));
	}
}


Core::Skills ResolveSkills(
    const Jettison::Sim::DefinitionRegistry &registry, const GameModeDefinition &mode)
{
	Core::Skills skills;
	for (const SkillSelection &skill : mode.skills)
	{
		Core::SkillNode &node =
		    skills.emplace_back(*registry.Find<Core::SkillNode>(RegistryName(skill.skillId)));
		if (node.displayName.empty())
			node.displayName = node.skillId;
	}
	return skills;
}


Core::GameModeNode Resolve(
    const Jettison::Sim::DefinitionRegistry &registry, const GameModeDefinition &mode)
{
	Core::GameModeNode resolved;
	for (const ItemSelection &item : mode.items)
		resolved.items.push_back(*registry.Find<Core::ItemNode>(RegistryName(item.itemId)));
	resolved.skills = ResolveSkills(registry, mode);
	return resolved;
}


void CheckGameModes(Checker &checker, const Jettison::Sim::DefinitionRegistry &registry)
{
	for (const std::string &name : registry.Names<GameModeDefinition>())
	{
		const GameModeDefinition &mode = *registry.Find<GameModeDefinition>(name);
		At<GameModeDefinition>(checker, name, name);
		checker.Require(!name.empty(), "name", "is required: the record's file has none");
		CheckSelections(
		    checker, registry, mode.ages, &AgeSelection::ageId, &Core::AgeNode::ageId, "ages");
		CheckSelections(
		    checker, registry, mode.items, &ItemSelection::itemId, &Core::ItemNode::itemId, "items");
		CheckSelections(
		    checker, registry, mode.skills, &SkillSelection::skillId, &Core::SkillNode::skillId,
		    "skills");
		CheckSelections(
		    checker, registry, mode.hulls, &HullSelection::hullId, &ShipClassSpec::hullId, "hulls");
		CheckSelections(
		    checker, registry, mode.drives, &DriveSelection::driveId, &DriveDefinition::driveId,
		    "drives");
		for (const HullSelection &selected : mode.hulls)
			if (const auto *pHull = registry.Find<ShipClassSpec>(RegistryName(selected.hullId)))
				checker.Require(
				    Contains(mode.drives, pHull->driveId, &DriveSelection::driveId), "hulls",
				    std::format(
				        "'{}' flies drive '{}', which the mode does not select", selected.hullId,
				        pHull->driveId));

		if (mode.cruise)
			for (const auto &[crew, profile] :
			     {std::pair{"manned", mode.cruise->manned},
			      std::pair{"unmanned", mode.cruise->unmanned}})
				RequireDock(
				    checker,
				    [&]
				    {
					    Manifest::Space::CheckCruiseDrive(
					        std::format("{} {}", name, crew),
					        Manifest::Space::CruiseDrive{.profile = profile});
				    });

		// The tree a mode selects must be one the game can play: prerequisites inside it, no cycle,
		// no branch out of reach.
		const Core::Skills skills = ResolveSkills(registry, mode);
		if (const std::optional<Core::SkillGraphError> error = Core::ValidateSkillGraph(skills))
			checker.Require(
			    false, "skills",
			    std::format(
			        "skill '{}': {} {}", skills[error->records.front()].skillId, error->field,
			        error->problem));
	}
}


// The IDs of one of a scenario's lists, each required and given once.
template <typename T>
std::set<std::string, std::less<>> ListIds(
    const Checker &checker, const std::vector<T> &list, std::string T::*id, std::string_view field)
{
	std::set<std::string, std::less<>> ids;
	for (const T &entry : list)
	{
		checker.Require(!(entry.*id).empty(), field, "an ID is required");
		checker.Require(
		    ids.insert(entry.*id).second, field, std::format("'{}' is given twice", entry.*id));
	}
	return ids;
}


// A region's projects, in their queue's order: prerequisites it knows or an earlier one teaches, its
// facility operational, and inputs some venue makes.
void CheckProjects(
    const Checker &checker, const ScenarioDefinition &scenario, const TuningDefinition &tuning,
    const RegionDefinition &region)
{
	std::vector<SkillRank> known = region.skills;
	for (const ProjectSelection &selection : region.projects)
	{
		const auto project =
		    std::ranges::find(tuning.projects, selection.projectId, &ProjectDefinition::projectId);
		checker.Require(
		    project != tuning.projects.end(), "regions",
		    std::format("'{}' project '{}' names no project", region.regionId, selection.projectId));
		for (const SkillRank &skill : SkillsNeeded(*project))
			checker.Require(
			    std::ranges::any_of(
			        known, [&](const SkillRank &held)
			        { return held.skillId == skill.skillId && held.rank >= skill.rank; }),
			    "regions",
			    std::format(
			        "'{}' project '{}' requires '{}' at rank {}, which the region does not know",
			        region.regionId, project->projectId, skill.skillId, skill.rank));
		checker.Require(
		    !project->facility ||
		        std::ranges::any_of(
		            region.facilities, [&](const FacilityDefinition &facility)
		            { return facility.kind == project->facility && facility.operational; }),
		    "regions",
		    std::format(
		        "'{}' project '{}' needs its facility operational", region.regionId,
		        project->projectId));

		std::vector<ItemTotes> needed = project->inputs;
		const auto recipe =
		    std::ranges::find(tuning.recipes, project->unlocksRecipe, &RecipeDefinition::recipeId);
		if (recipe != tuning.recipes.end())
			needed.insert(needed.end(), recipe->inputs.begin(), recipe->inputs.end());
		for (const ItemTotes &input : needed)
		{
			const bool made = std::ranges::any_of(
			    scenario.venues,
			    [&](const VenueDefinition &venue)
			    {
				    return std::ranges::any_of(
				        venue.market, [&](const MarketEntry &entry)
				        { return entry.itemId == input.itemId && entry.production > 0.0; });
			    });
			checker.Require(
			    made, "regions",
			    std::format(
			        "'{}' project '{}' needs '{}', which no venue produces", region.regionId,
			        project->projectId, input.itemId));
		}
		if (!project->teachesSkill.empty())
			known.push_back({project->teachesSkill, project->rank});
	}
}


// No good waits on itself: each a venue makes is made from the land, or by a recipe whose inputs, and
// those of the projects its region must finish first to work it, can be made before it, here or at
// another venue. A good no venue makes is only stock, and waited on by none.
void CheckSupply(
    const Checker &checker, const ScenarioDefinition &scenario, const TuningDefinition &tuning)
{
	std::vector<const MarketEntry *> rows;
	std::set<std::string, std::less<>> unmade;
	for (const VenueDefinition &venue : scenario.venues)
		for (const MarketEntry &entry : venue.market)
			if (entry.production > 0.0)
			{
				rows.push_back(&entry);
				unmade.insert(entry.itemId);
			}

	// The first good the row waits on, empty for none.
	const auto waitsOn = [&](const MarketEntry &entry) -> std::string
	{
		if (entry.recipeId.empty())
			return {};
		const RecipeDefinition &recipe =
		    *std::ranges::find(tuning.recipes, entry.recipeId, &RecipeDefinition::recipeId);
		const RegionDefinition &region =
		    *std::ranges::find(scenario.regions, entry.regionId, &RegionDefinition::regionId);
		const bool standing = !recipe.facility ||
		                      std::ranges::any_of(
		                          region.facilities, [&](const FacilityDefinition &facility)
		                          { return facility.kind == recipe.facility && facility.operational; });
		const bool known =
		    recipe.skillId.empty() || Contains(region.skills, recipe.skillId, &SkillRank::skillId);
		std::vector<ItemTotes> needed = recipe.inputs;
		for (const ProjectDefinition &project : tuning.projects)
			if (project.unlocksRecipe == recipe.recipeId ||
			    (!standing && project.builds == recipe.facility) ||
			    (!known && project.teachesSkill == recipe.skillId && project.rank == 1))
				needed.insert(needed.end(), project.inputs.begin(), project.inputs.end());
		const auto lacking = std::ranges::find_if(
		    needed, [&](const ItemTotes &input) { return unmade.contains(input.itemId); });
		return lacking == needed.end() ? std::string{} : lacking->itemId;
	};
	for (bool more = true; more;)
	{
		more = false;
		for (const MarketEntry *pRow : rows)
			if (unmade.contains(pRow->itemId) && waitsOn(*pRow).empty())
			{
				unmade.erase(pRow->itemId);
				more = true;
			}
	}
	for (const MarketEntry *pRow : rows)
		checker.Require(
		    !unmade.contains(pRow->itemId), "venues",
		    std::format(
		        "'{}' makes '{}' from '{}', which cannot be made before it", pRow->regionId,
		        pRow->itemId, waitsOn(*pRow)));
}


// A scenario's systems, resolved, in its order, and its galaxy of them and its lanes.
struct Prepared
{
	std::vector<Manifest::Space::StarSystem> systems;
	Manifest::Space::Galaxy galaxy;
};


// Checks every scenario, and returns each one's systems and galaxy by its name.
std::map<std::string, Prepared, std::less<>> CheckScenarios(
    Checker &checker, const Jettison::Sim::DefinitionRegistry &registry, const TuningDefinition &tuning,
    const Systems &starSystems)
{
	const Jettison::Dock::BerthClasses classes = PadClassesOf(registry);
	std::map<std::string, Prepared, std::less<>> prepared;
	for (const std::string &name : registry.Names<ScenarioDefinition>())
	{
		const ScenarioDefinition &scenario = *registry.Find<ScenarioDefinition>(name);
		At<ScenarioDefinition>(checker, name, name);

		const auto *pMode = registry.Find<GameModeDefinition>(scenario.gameMode);
		checker.Require(
		    pMode != nullptr, "gameMode", std::format("'{}' names no game mode", scenario.gameMode));
		const Core::Skills skills = ResolveSkills(registry, *pMode);
		std::set<std::string, std::less<>> items;
		for (const ItemSelection &item : scenario.items)
		{
			checker.Require(
			    Contains(pMode->items, item.itemId, &ItemSelection::itemId), "items",
			    std::format("'{}' is not one of mode '{}''s items", item.itemId, scenario.gameMode));
			checker.Require(
			    items.insert(item.itemId).second, "items",
			    std::format("selects '{}' twice", item.itemId));
		}

		const auto systems = ListIds(checker, scenario.systems, &SystemDefinition::systemId, "systems");
		std::set<std::uint64_t> frames;
		for (const std::string &system : systems)
			checker.Require(
			    frames.insert(Jettison::Sim::FrameId(system)).second, "systems",
			    std::format("'{}' has another system's frame ID", system));
		std::map<std::string, const Manifest::Space::StarSystem *, std::less<>> bodies;
		for (const SystemDefinition &system : scenario.systems)
		{
			const auto resolved = starSystems.find(system.systemId);
			checker.Require(
			    resolved != starSystems.end(), "systems",
			    std::format(
			        "'{}' has no Space.StarSystem '{}' that resolves", system.systemId,
			        RegistryName(system.systemId)));
			bodies.emplace(system.systemId, &resolved->second);
		}

		// The body of that name and kind in the system, or null.
		const auto bodyOf =
		    [&](std::string_view systemId, std::string_view name,
		        std::initializer_list<Manifest::Space::BodyKind> kinds) -> const Manifest::Space::Body *
		{
			const auto system = bodies.find(systemId);
			if (system == bodies.end())
				return nullptr;
			const int index = system->second->Find(name);
			const Manifest::Space::Body *pBody =
			    index < 0 ? nullptr : &system->second->bodies[static_cast<std::size_t>(index)];
			return pBody && std::ranges::find(kinds, pBody->kind) != kinds.end() ? pBody : nullptr;
		};

		const auto planets = ListIds(checker, scenario.planets, &PlanetDefinition::planetId, "planets");
		for (const PlanetDefinition &planet : scenario.planets)
		{
			checker.Require(
			    systems.contains(planet.systemId), "planets",
			    std::format("'{}' system '{}' names nothing", planet.planetId, planet.systemId));
			checker.Require(
			    !bodies.contains(planet.systemId) ||
			        bodyOf(
			            planet.systemId, planet.planetId,
			            {Manifest::Space::BodyKind::Planet, Manifest::Space::BodyKind::Moon}),
			    "planets",
			    std::format(
			        "'{}' is no planet or moon of system '{}'", planet.planetId, planet.systemId));
		}
		const auto systemOf = [&](std::string_view planetId)
		{
			return std::ranges::find(scenario.planets, planetId, &PlanetDefinition::planetId)->systemId;
		};

		(void)ListIds(checker, scenario.lanes, &LaneDefinition::laneId, "lanes");
		std::set<std::string> gates;
		for (const LaneDefinition &lane : scenario.lanes)
		{
			checker.Require(
			    lane.fromPlanetId != lane.toPlanetId, "lanes",
			    std::format("'{}' joins a planet to itself", lane.laneId));
			for (const auto &[planetId, gate] :
			     {std::pair{lane.fromPlanetId, lane.fromGate}, std::pair{lane.toPlanetId, lane.toGate}})
			{
				checker.Require(
				    planets.contains(planetId), "lanes",
				    std::format("'{}' planet '{}' names nothing", lane.laneId, planetId));
				const Manifest::Space::Body *pGate =
				    bodyOf(systemOf(planetId), gate, {Manifest::Space::BodyKind::JumpPoint});
				checker.Require(
				    pGate != nullptr && pGate->parent == planetId, "lanes",
				    std::format(
				        "'{}' gate '{}' is no jump point of planet '{}'", lane.laneId, gate, planetId));
				checker.Require(
				    gates.insert(gate).second, "lanes",
				    std::format("'{}' gate '{}' is another's name", lane.laneId, gate));
			}
			checker.Require(
			    systemOf(lane.fromPlanetId) != systemOf(lane.toPlanetId) || lane.transitSeconds == 0.0,
			    "lanes",
			    std::format("'{}' is moongates' and has a transit time of its own", lane.laneId));
		}
		Prepared &ready = prepared[name];
		for (const SystemDefinition &system : scenario.systems)
			ready.systems.push_back(*bodies.at(system.systemId));
		try
		{
			ready.galaxy = GalaxyOf(scenario, ready.systems);
		}
		catch (const Jettison::Serialise::FormatError &problem)
		{
			checker.Require(false, "galaxy", problem.what());
		}

		const auto civilisations = ListIds(
		    checker, scenario.civilisations, &CivilisationDefinition::civilisationId, "civilisations");
		for (const CivilisationDefinition &civilisation : scenario.civilisations)
		{
			const auto *pAge = FindAuthored(registry, civilisation.ageId, &Core::AgeNode::ageId);
			checker.Require(
			    pAge != nullptr, "civilisations",
			    std::format(
			        "'{}' age '{}' names nothing", civilisation.civilisationId, civilisation.ageId));
		}

		const auto organisations = ListIds(
		    checker, scenario.organisations, &OrganisationDefinition::organisationId, "organisations");
		for (const OrganisationDefinition &organisation : scenario.organisations)
			checker.Require(
			    organisation.kind.has_value(), "organisations",
			    std::format("'{}' kind is required", organisation.organisationId));
		for (const OrganisationDefinition &organisation : scenario.organisations)
			for (auto ban = organisation.bans.begin(); ban != organisation.bans.end(); ++ban)
			{
				const auto *pGood = FindAuthored(registry, ban->itemId, &Core::ItemNode::itemId);
				checker.Require(
				    organisation.kind == OrganisationKind::Polity && pGood != nullptr &&
				        Contains(scenario.items, ban->itemId, &ItemSelection::itemId) &&
				        std::none_of(
				            organisation.bans.begin(), ban, [&ban](const ItemSelection &earlier)
				            { return earlier.itemId == ban->itemId; }) &&
				        !Vital(tuning, *pGood) &&
				        std::ranges::none_of(
				            registry.Names<DriveDefinition>(),
				            [&](const std::string &drive)
				            {
					            return registry.Find<DriveDefinition>(drive)->pelletItemId ==
					                   ban->itemId;
				            }),
				    "organisations",
				    std::format(
				        "'{}' bans '{}', which no polity may ban, is no good of the scenario's, or is "
				        "banned "
				        "twice",
				        organisation.organisationId, ban->itemId));
			}
		for (const PlanetDefinition &planet : scenario.planets)
			checker.Require(
			    planet.gateOperatorId.empty() || organisations.contains(planet.gateOperatorId),
			    "planets",
			    std::format(
			        "'{}' gate operator '{}' names no organisation", planet.planetId,
			        planet.gateOperatorId));

		checker.Require(
		    !scenario.brokerTreasury ||
		        (*scenario.brokerTreasury >= 0 && *scenario.brokerTreasury <= kMaxFunds),
		    "brokerTreasury", "must be in [0, 2^62]");
		checker.Require(
		    !scenario.openShare || (FiniteWithin(scenario.openShare->least, 0.0, 1.0) &&
		                            FiniteWithin(scenario.openShare->most, 0.0, 1.0) &&
		                            scenario.openShare->least <= scenario.openShare->most),
		    "openShare", "needs least and most in [0, 1], least no more than most");

		const auto regions = ListIds(checker, scenario.regions, &RegionDefinition::regionId, "regions");
		for (const RegionDefinition &region : scenario.regions)
		{
			const auto problem = [&](std::string_view text)
			{ return std::format("'{}' {}", region.regionId, text); };
			checker.Require(
			    planets.contains(region.planetId), "regions",
			    problem(std::format("planet '{}' names nothing", region.planetId)));
			checker.Require(
			    civilisations.contains(region.civilisationId), "regions",
			    problem(std::format("civilisation '{}' names nothing", region.civilisationId)));
			checker.Require(
			    region.governorId.empty() || organisations.contains(region.governorId), "regions",
			    problem(std::format("governor '{}' names no organisation", region.governorId)));
			checker.Require(
			    FiniteNonNegative(region.population), "regions",
			    problem("population must be finite and not below 0"));
			checker.Require(
			    region.householdFunds >= 0 && region.publicFunds >= 0 && region.employerFunds >= 0 &&
			        region.householdFunds <= kMaxFunds && region.publicFunds <= kMaxFunds &&
			        region.employerFunds <= kMaxFunds,
			    "regions", problem("funds must be in [0, 2^62]"));
			for (const double condition : {region.health, region.happiness})
				checker.Require(
				    FiniteNonNegative(condition) && condition <= 100.0, "regions",
				    problem("health and happiness must be in [0, 100]"));
			checker.Require(
			    !region.corruption || FiniteWithin(*region.corruption, 0.0, 1.0), "regions",
			    problem("corruption must be in [0, 1]"));
			std::set<std::string, std::less<>> deposited;
			for (const ItemTotes &reserve : region.deposits)
				checker.Require(
				    FindAuthored(registry, reserve.itemId, &Core::ItemNode::itemId) != nullptr &&
				        deposited.insert(reserve.itemId).second && reserve.totes <= kMostReserveTotes,
				    "regions",
				    problem(
				        std::format(
				            "deposit '{}' names no item, is given twice or holds past the most",
				            reserve.itemId)));
			for (const SkillRank &skill : region.skills)
				checker.Require(
				    Ranked(registry, skill), "regions",
				    problem(
				        std::format("skill '{}' at rank {} names nothing", skill.skillId, skill.rank)));
			(void)ListIds(checker, region.skills, &SkillRank::skillId, "regions");
			(void)ListIds(checker, region.facilities, &FacilityDefinition::facilityId, "regions");
			for (const FacilityDefinition &facility : region.facilities)
				checker.Require(
				    facility.kind.has_value(), "regions",
				    problem(std::format("facility '{}' kind is required", facility.facilityId)));
			CheckProjects(checker, scenario, tuning, region);
		}

		const auto *pStarter = FindAuthored(registry, scenario.starterHull, &ShipClassSpec::hullId);
		const bool starterResolves = pStarter != nullptr;
		checker.Require(!scenario.starterHull.empty(), "starterHull", "is required");
		checker.Require(
		    starterResolves, "starterHull", std::format("'{}' names no hull", scenario.starterHull));
		checker.Require(
		    pStarter->mass.has_value(), "starterHull",
		    std::format("'{}' has no mass to fly with", scenario.starterHull));
		checker.Require(
		    Contains(pMode->hulls, scenario.starterHull, &HullSelection::hullId), "starterHull",
		    std::format(
		        "'{}' is not one of mode '{}''s hulls", scenario.starterHull, scenario.gameMode));

		// A hosted game finds what its ships breathe and burn among its mode's items (FindItem): the
		// tuning's supplies and the pellets of the hulls it starts ships in. The checks hold each hull
		// to a drive.
		const auto selected = [&](const std::string &itemId)
		{ return Contains(pMode->items, itemId, &ItemSelection::itemId); };
		for (const auto &[itemId, field] :
		     {std::pair{tuning.lifeSupport.oxygenItemId, "lifeSupport.oxygenItemId"},
		      {tuning.lifeSupport.cartridgeItemId, "lifeSupport.cartridgeItemId"},
		      {tuning.fuel.reactionMassItemId, "fuel.reactionMassItemId"}})
			checker.Require(
			    selected(itemId), field,
			    std::format(
			        "'{}', the balance tuning's, is not one of mode '{}''s items", itemId,
			        scenario.gameMode));
		const auto pelletOf = [&](const ShipClassSpec &hull) -> const std::string &
		{ return FindAuthored(registry, hull.driveId, &DriveDefinition::driveId)->pelletItemId; };
		checker.Require(
		    selected(pelletOf(*pStarter)), "starterHull",
		    std::format(
		        "'{}' burns '{}', which is not one of mode '{}''s items", scenario.starterHull,
		        pelletOf(*pStarter), scenario.gameMode));
		for (const HullSelection &sold : pMode->hulls)
			if (const auto &hull = *FindAuthored(registry, sold.hullId, &ShipClassSpec::hullId);
			    hull.price)
				checker.Require(
				    selected(pelletOf(hull)), "gameMode",
				    std::format(
				        "sells '{}', which burns '{}', not one of mode '{}''s items", sold.hullId,
				        pelletOf(hull), scenario.gameMode));

		(void)ListIds(checker, scenario.venues, &VenueDefinition::venueId, "venues");
		(void)ListIds(checker, scenario.traders, &TraderDefinition::principalId, "traders");


		// A port site serves regions a venue the scenario opens serves before it (L05), its own among
		// them, one site a region.
		std::set<std::string, std::less<>> opened;
		std::set<std::string, std::less<>> sited;
		for (const VenueDefinition &venue : scenario.venues)
		{
			const auto problem = [&](std::string_view text)
			{ return std::format("'{}' {}", venue.venueId, text); };
			if (venue.site.empty())
				for (const RegionSelection &selection : venue.regions)
					opened.insert(selection.regionId);
			else
			{
				checker.Require(
				    sited.insert(venue.site).second && !venue.isPublic &&
				        Contains(venue.regions, venue.site, &RegionSelection::regionId) &&
				        std::ranges::all_of(
				            venue.regions, [&](const RegionSelection &selection)
				            { return opened.contains(selection.regionId); }),
				    "venues",
				    problem(
				        std::format(
				            "is a private site of '{}', the region's only one, that serves it and "
				            "regions a venue before it serves",
				            venue.site)));
				checker.Require(
				    std::ranges::all_of(
				        venue.market, [](const MarketEntry &entry)
				        { return entry.production == 0.0 && entry.demand == 0.0 && entry.stock == 0; }),
				    "venues", problem("is a site, whose market makes, wants and holds nothing"));
			}
			checker.Require(
			    systems.contains(venue.systemId), "venues",
			    problem(std::format("system '{}' names nothing", venue.systemId)));
			checker.Require(
			    venue.planetId.empty() ||
			        (planets.contains(venue.planetId) && systemOf(venue.planetId) == venue.systemId),
			    "venues", problem(std::format("planet '{}' is not in its system", venue.planetId)));
			const Manifest::Space::Body *pStation =
			    bodyOf(venue.systemId, venue.venueId, {Manifest::Space::BodyKind::Station});
			checker.Require(
			    !bodies.contains(venue.systemId) || pStation != nullptr, "venues",
			    problem(std::format("is no station of system '{}'", venue.systemId)));
			checker.Require(
			    !pStation || venue.planetId.empty() || pStation->parent == venue.planetId, "venues",
			    problem(std::format("station does not orbit its planet '{}'", venue.planetId)));
			checker.Require(
			    !pStation || pStation->layout.empty(), "venues",
			    problem("station names a layout of its own; the venue names it"));
			checker.Require(
			    venue.site.empty() ? organisations.contains(venue.operatorId)
			                       : venue.operatorId.empty(),
			    "venues",
			    problem(
			        std::format(
			            "operator '{}' names no organisation, or a site names one", venue.operatorId)));
			checker.Require(
			    registry.Find<Jettison::Dock::PlatformLayout>(venue.layout) != nullptr, "venues",
			    problem(std::format("layout '{}' names nothing", venue.layout)));
			checker.Require(
			    venue.lifeSupportCapacity >= 0, "venues",
			    problem("lifeSupportCapacity must not be below 0"));
			checker.Require(
			    venue.haulersPerGood != 0U, "venues", problem("haulersPerGood must be above 0"));
			checker.Require(
			    venue.site.empty() || venue.upgrades.empty(), "venues",
			    problem("is a site, whose station starts with no upgrades"));
			checker.Require(
			    StationFits(skills, venue.upgrades), "venues",
			    problem(
			        "upgrades are not of the mode's yard skills, each within its tiers, once and "
			        "with what it requires"));
			std::set<std::string, std::less<>> served;
			for (const RegionSelection &selection : venue.regions)
			{
				checker.Require(
				    regions.contains(selection.regionId), "venues",
				    problem(std::format("region '{}' names nothing", selection.regionId)));
				checker.Require(
				    served.insert(selection.regionId).second, "venues",
				    problem(std::format("serves '{}' twice", selection.regionId)));
				const auto region = std::ranges::find(
				    scenario.regions, selection.regionId, &RegionDefinition::regionId);
				checker.Require(
				    region->planetId == venue.planetId, "venues",
				    problem(std::format("region '{}' is not on its planet", selection.regionId)));
			}
			std::set<std::string, std::less<>> goods;
			for (const MarketEntry &entry : venue.market)
			{
				checker.Require(
				    items.contains(entry.itemId), "venues",
				    problem(std::format("market item '{}' is not a scenario item", entry.itemId)));
				checker.Require(
				    goods.insert(entry.itemId).second, "venues",
				    problem(std::format("market lists '{}' twice", entry.itemId)));
				checker.Require(
				    FiniteNonNegative(entry.production) && FiniteNonNegative(entry.demand), "venues",
				    problem(
				        std::format("market '{}' rates must be finite and not below 0", entry.itemId)));
				checker.Require(
				    entry.regionId.empty() || served.contains(entry.regionId), "venues",
				    problem(
				        std::format(
				            "market '{}' region '{}' is not one it serves", entry.itemId,
				            entry.regionId)));
				checker.Require(
				    entry.production <= 0.0 || !entry.regionId.empty(), "venues",
				    problem(std::format("market '{}' production names no region", entry.itemId)));
				const auto recipe =
				    std::ranges::find(tuning.recipes, entry.recipeId, &RecipeDefinition::recipeId);
				checker.Require(
				    entry.recipeId.empty() ||
				        (entry.production > 0.0 && recipe != tuning.recipes.end() &&
				         recipe->outputs.size() == 1 && recipe->outputs[0].itemId == entry.itemId),
				    "venues",
				    problem(
				        std::format(
				            "market '{}' recipe '{}' is not one it makes the item alone by",
				            entry.itemId, entry.recipeId)));
				if (!entry.recipeId.empty())
					for (const ItemTotes &input : recipe->inputs)
						checker.Require(
						    Contains(venue.market, input.itemId, &MarketEntry::itemId), "venues",
						    problem(
						        std::format(
						            "market '{}' recipe needs '{}', which it does not trade",
						            entry.itemId, input.itemId)));
				const auto *pGood = registry.Find<Core::ItemNode>(RegistryName(entry.itemId));
				const auto operated = std::ranges::find(
				    scenario.organisations, venue.operatorId, &OrganisationDefinition::organisationId);
				checker.Require(
				    !pGood || !pGood->licensed ||
				        (operated != scenario.organisations.end() &&
				         operated->kind == OrganisationKind::Polity),
				    "venues",
				    problem(
				        std::format(
				            "market '{}' is licensed, which only a polity's venue trades",
				            entry.itemId)));
				checker.Require(
				    entry.stock <= Core::kMaxWarehouseTotes, "venues",
				    problem(
				        std::format(
				            "market '{}' stock is more than a warehouse holds, {} totes", entry.itemId,
				            Core::kMaxWarehouseTotes)));
			}
		}

		CheckSupply(checker, scenario, tuning);

		// Every region trades every essential at each venue serving it, at the least.
		for (const VenueDefinition &venue : scenario.venues)
			if (!venue.regions.empty())
				for (const NeedDefinition &need : tuning.needs)
					for (const ItemSelection &selection : need.items)
						checker.Require(
						    Contains(venue.market, selection.itemId, &MarketEntry::itemId), "venues",
						    std::format(
						        "'{}' serves a region but trades no '{}', which '{}' needs",
						        venue.venueId, selection.itemId, need.needId));

		const auto starter =
		    std::ranges::find(scenario.venues, scenario.starterVenue, &VenueDefinition::venueId);
		checker.Require(
		    starter != scenario.venues.end(), "starterVenue",
		    std::format("'{}' names none of the scenario's venues", scenario.starterVenue));
		checker.Require(
		    StartsPlayers(registry, classes, scenario, *starter), "starterVenue",
		    std::format(
		        "'{}' must be an operational public station that docks '{}' with life support to spare",
		        scenario.starterVenue, scenario.starterHull));
		for (const std::string &venueId :
		     ListIds(checker, scenario.starterVenues, &VenueSelection::venueId, "starterVenues"))
		{
			const auto other = std::ranges::find(scenario.venues, venueId, &VenueDefinition::venueId);
			checker.Require(
			    other != scenario.venues.end() && venueId != scenario.starterVenue &&
			        StartsPlayers(registry, classes, scenario, *other),
			    "starterVenues",
			    std::format("'{}' is no other venue that could be the starter venue", venueId));
		}

		// A grant's hull flies, is the mode's, and fits a pad of its venue, display ones aside (W22b).
		(void)ListIds(checker, scenario.grants, &GrantDefinition::grantId, "grants");
		for (const GrantDefinition &grant : scenario.grants)
		{
			const auto problem = [&](std::string_view text)
			{ return std::format("'{}' {}", grant.grantId, text); };
			const auto *pHull = FindAuthored(registry, grant.hullId, &ShipClassSpec::hullId);
			checker.Require(
			    pHull != nullptr && pHull->mass.has_value(), "grants",
			    problem(std::format("hull '{}' names no hull with a mass to fly with", grant.hullId)));
			checker.Require(
			    Contains(pMode->hulls, grant.hullId, &HullSelection::hullId), "grants",
			    problem(std::format("hull '{}' is not one of the mode's hulls", grant.hullId)));
			checker.Require(
			    selected(pelletOf(*pHull)), "grants",
			    problem(
			        std::format(
			            "hull '{}' burns '{}', which is not one of mode '{}''s items", grant.hullId,
			            pelletOf(*pHull), scenario.gameMode)));
			const auto venue =
			    std::ranges::find(scenario.venues, grant.venueId, &VenueDefinition::venueId);
			const auto *pDock =
			    registry.Find<Jettison::Dock::VehicleDefinition>(RegistryName(grant.hullId));
			const auto *pLayout = venue == scenario.venues.end()
			                          ? nullptr
			                          : registry.Find<Jettison::Dock::PlatformLayout>(venue->layout);
			checker.Require(
			    pDock != nullptr && pLayout != nullptr &&
			        std::ranges::any_of(
			            pLayout->berths,
			            [&](const Jettison::Dock::BerthLayout &pad)
			            {
				            return !pad.display &&
				                   Jettison::Dock::Fits(classes, *pDock, pad.berthClass);
			            }),
			    "grants",
			    problem(
			        std::format("hull '{}' fits no pad of venue '{}'", grant.hullId, grant.venueId)));
			checker.Require(grant.price >= 0, "grants", problem("price must not be below 0"));

			// Else a claim sold back would make money (D-208).
			checker.Require(
			    !pHull->price || grant.price >= Jettison::Math::MulDiv(
			                                        *pHull->price, tuning.stations.resaleBps,
			                                        Core::kWholeBps, Jettison::Math::Round::Down)
			                                        .value(),
			    "grants", problem("price must not be below what its hull is sold back for"));
			checker.Require(
			    venue == scenario.venues.end() || venue->site.empty(), "grants",
			    problem("is at a port site, which has no station yet"));
		}
	}
	return prepared;
}


// Loads every definition type and holds the whole set to its rules. Returns each scenario's systems
// and galaxy by its name.
std::map<std::string, Prepared, std::less<>> LoadChecked(Jettison::Sim::DefinitionRegistry &registry)
{
	LoadDefinitions(registry);

	Checker checker{registry};
	CheckAges(checker, registry);
	CheckCategories(checker, registry);
	CheckItems(checker, registry);
	CheckSkills(checker, registry);
	CheckNamePools(checker, registry);
	CheckDrives(checker, registry);
	CheckOxygenTanks(checker, registry);
	CheckHulls(checker, registry);
	CheckOffers(checker, registry);
	const Systems systems = CheckDocks(checker, registry);
	CheckTuning(checker, registry);
	CheckGameModes(checker, registry);
	const auto *pTuning = registry.Find<TuningDefinition>("balance");
	if (pTuning == nullptr)
		throw ContentError{std::format(
		    "{}: there is no balance tuning", TypeOf(entt::resolve<TuningDefinition>()).directory)};
	return CheckScenarios(checker, registry, *pTuning, systems);
}


// The set for a game mode of a checked registry, and the scenario selected, if one is, with its
// prepared systems and galaxy.
ContentSet Build(
    const Jettison::Sim::DefinitionRegistry &registry, std::string_view gameMode,
    std::string_view scenario, Prepared prepared)
{
	const auto *pMode = registry.Find<GameModeDefinition>(gameMode);
	if (pMode == nullptr)
		throw ContentError{std::format(
		    "{}: there is no game mode '{}'", TypeOf(entt::resolve<GameModeDefinition>()).directory,
		    gameMode)};

	ContentSet content;
	for (const AgeSelection &age : pMode->ages)
		content.ages.push_back(*registry.Find<Core::AgeNode>(RegistryName(age.ageId)));
	for (const Core::CategoryNode *pCategory : All<Core::CategoryNode>(registry))
	{
		Core::CategoryNode &category = content.categories.emplace_back(*pCategory);
		if (category.type.empty())
			category.type = category.categoryId;
		if (category.description.empty())
			category.description = category.displayName;
	}
	content.gameMode = Resolve(registry, *pMode);
	for (const NamePoolDefinition *pPool : All<NamePoolDefinition>(registry))
		content.names.emplace(pPool->pool, pPool->names);
	content.tuning = *registry.Find<TuningDefinition>("balance");
	for (const std::string &name : registry.Names<ScenarioDefinition>())
		content.scenarios.emplace(name, *registry.Find<ScenarioDefinition>(name));
	for (const ShipClassSpec *pHull : All<ShipClassSpec>(registry))
	{
		ShipClassSpec &hull = content.hulls.emplace_back(*pHull);
		if (hull.oxygenBank)
		{
			const OxygenTankDefinition &tank =
			    *FindAuthored(registry, hull.oxygenBank->tankId, &OxygenTankDefinition::tankId);
			hull.oxygenTanks = TanksOf(
			    hull.occupants.value_or(0), *hull.oxygenBank, tank,
			    content.tuning.lifeSupport.oxygenKilogramsPerOccupantDay);
			hull.oxygenTankMass = tank.dryMass;
		}
	}
	for (const HullSelection &hull : pMode->hulls)
		if (FindHull(content, hull.hullId)->price)
			content.hullsForSale.push_back(hull.hullId);
	std::ranges::stable_sort(
	    content.hullsForSale, {},
	    [&content](const std::string &hullId) { return *FindHull(content, hullId)->price; });
	for (const OfferDefinition *pOffer : All<OfferDefinition>(registry))
		content.offers.push_back(*pOffer);
	for (const DriveDefinition *pDrive : All<DriveDefinition>(registry))
		content.driveClasses.emplace(pDrive->driveId, *pDrive);
	content.padClasses = PadClassesOf(registry);
	for (const std::string &name : registry.Names<Jettison::Dock::VehicleDefinition>())
		content.dockHulls.emplace(name, *registry.Find<Jettison::Dock::VehicleDefinition>(name));
	for (const std::string &name : registry.Names<Jettison::Physics::PartsDefinition>())
		content.gear.emplace(name, *registry.Find<Jettison::Physics::PartsDefinition>(name));
	for (const std::string &name : registry.Names<Manifest::Space::CruiseDrive>())
	{
		Manifest::Space::CruiseDrive &drive =
		    content.drives.emplace(name, *registry.Find<Manifest::Space::CruiseDrive>(name))
		        .first->second;

		// The checks hold each drive to a hull of its name, and the hull to a drive class.
		const ShipClassSpec &hull = *registry.Find<ShipClassSpec>(name);
		const DriveDefinition &driveClass = content.driveClasses.at(hull.driveId);
		if (pMode->cruise)
		{
			const CruiseModel &model = driveClass.cruise ? *driveClass.cruise : *pMode->cruise;
			drive.profile = hull.occupants == 0 ? model.unmanned : model.manned;

			// A ship leaves a station's reach on steering (Space::ClearOf); the cruise crosses the
			// rest.
			drive.departureClearance =
			    driveClass.exclusionRadius - Manifest::Space::CruiseTravel::kStationReach;
			drive.arrivalClearance = drive.departureClearance;
			drive.crossingAcceleration = Manifest::Space::CruiseTravel::kCrossingAcceleration;
		}
	}
	for (const std::string &name : registry.Names<Jettison::Dock::PlatformLayout>())
		content.layouts.emplace(name, *registry.Find<Jettison::Dock::PlatformLayout>(name));
	content.scenario = scenario;
	if (const auto selected = content.scenarios.find(scenario); selected != content.scenarios.end())
	{
		content.systems = std::move(prepared.systems);
		content.galaxy = std::move(prepared.galaxy);
		content.routes = RoutesOf(content, selected->second);
	}
	content.policyScripts = ReadPolicyScripts(registry.Files());
	content.identity = BuildContentIdentity(registry, scenario);
	return content;
}
} // namespace


const std::vector<Jump> *RouteTo(
    const ContentSet &content, std::size_t system, std::string_view body, std::string_view venueId)
{
	const Manifest::Space::StarSystem &from = content.systems[system];
	const auto at = static_cast<std::size_t>(std::max(0, from.Find(body)));
	const auto route = content.routes.find({system, Orbited(from, at).name, std::string{venueId}});
	return route == content.routes.end() ? nullptr : &route->second;
}


std::optional<std::vector<Jump>> RouteOver(
    const ContentSet &content, const entt::registry &links, std::size_t system, std::string_view body,
    std::string_view venueId, const Manifest::Space::Takes &takes)
{
	// shortcut: planned again at each call once a pair is open; cache by the links' count if a
	// profile shows it.
	if (!takes && links.view<const Jettison::Transit::Link>().empty())
	{
		const std::vector<Jump> *pRoute = RouteTo(content, system, body, venueId);
		return pRoute ? std::optional{*pRoute} : std::nullopt;
	}
	const VenueDefinition *pVenue = FindVenue(content, venueId);
	const int destination = pVenue ? content.galaxy.Find(pVenue->systemId) : -1;
	if (destination < 0)
		return std::nullopt;
	const std::optional<Manifest::Space::Route> route = Manifest::Space::PlotRoute(
	    content.galaxy, links, {system, OrbitedBy(content.systems[system], &links, body).name},
	    {static_cast<std::size_t>(destination), std::string{venueId}}, CrossingOf(content, &links),
	    takes);
	if (!route || route->jumps.empty())
		return std::nullopt;
	return JumpsOf(system, *route);
}


ContentSet LoadContent(Jettison::Sim::DefinitionRegistry &registry, std::string_view gameMode)
{
	(void)LoadChecked(registry);
	return Build(registry, gameMode, {}, {});
}


ContentSet LoadScenario(Jettison::Sim::DefinitionRegistry &registry, std::string_view scenario)
{
	std::map<std::string, Prepared, std::less<>> prepared = LoadChecked(registry);
	const auto *pScenario = registry.Find<ScenarioDefinition>(scenario);
	if (pScenario == nullptr)
		throw ContentError{std::format(
		    "{}: there is no scenario '{}'", TypeOf(entt::resolve<ScenarioDefinition>()).directory,
		    scenario)};
	return Build(registry, pScenario->gameMode, scenario, std::move(prepared.find(scenario)->second));
}


ContentSet LoadContent(std::span<const Jettison::Vfs::Mount> sources, std::string_view gameMode)
{
	Jettison::Vfs::FileSystem files;
	for (const Jettison::Vfs::Mount &source : sources)
		files.AddMount({source.name, source.source});
	Jettison::Sim::DefinitionRegistry registry{files};
	return LoadContent(registry, gameMode);
}


std::string FeeClass(const ContentSet &content, std::string_view hullId)
{
	const auto found = content.dockHulls.find(RegistryName(hullId));
	return found == content.dockHulls.end() ? std::string{} : found->second.berthClass;
}


const DriveDefinition *DriveOf(const ContentSet &content, std::string_view hullId)
{
	const ShipClassSpec *pHull = FindHull(content, hullId);
	if (pHull == nullptr)
		return nullptr;
	const auto drive = content.driveClasses.find(pHull->driveId);
	JETTISON_VERIFY(drive != content.driveClasses.end());
	return &drive->second;
}


double KilogramsPerUnit(const Core::ItemNode &item)
{
	return item.unitType == Core::TradeUnit::Kilogram
	           ? 1.0
	           : PackedKilogramsPerCubicMetre(item) / item.unitsPerCubicMetre;
}


bool PadFits(const ContentSet &content, std::string_view venueId, std::string_view hullId)
{
	const VenueDefinition *pVenue = nullptr;
	for (const auto &[name, scenario] : content.scenarios)
		if (const auto venue = std::ranges::find(scenario.venues, venueId, &VenueDefinition::venueId);
		    venue != scenario.venues.end() && (!pVenue || name == content.scenario))
			pVenue = &*venue;
	const auto hull = content.dockHulls.find(RegistryName(hullId));
	if (!pVenue || hull == content.dockHulls.end())
		return false;
	const auto layout = content.layouts.find(pVenue->layout);
	return layout != content.layouts.end() &&
	       std::ranges::any_of(
	           layout->second.berths,
	           [&](const Jettison::Dock::BerthLayout &berth)
	           {
		           return !berth.display &&
		                  Jettison::Dock::Fits(content.padClasses, hull->second, berth.berthClass);
	           });
}


const Core::ItemNode &PelletItem(const ContentSet &content, const DriveDefinition &drive)
{
	const Core::ItemNode *pItem = FindItem(content, drive.pelletItemId);
	JETTISON_VERIFY(pItem != nullptr);
	return *pItem;
}


const ScenarioDefinition &SelectedScenario(const ContentSet &content)
{
	const auto selected = content.scenarios.find(content.scenario);
	if (selected == content.scenarios.end())
		throw std::invalid_argument{"the content set has no scenario selected"};
	return selected->second;
}


const Core::ItemNode *FindItem(const ContentSet &content, std::string_view itemId)
{
	const auto item = std::ranges::find(content.gameMode.items, itemId, &Core::ItemNode::itemId);
	return item == content.gameMode.items.end() ? nullptr : &*item;
}


bool Bannable(const ContentSet &content, std::string_view itemId)
{
	const Core::ItemNode *pItem = FindItem(content, itemId);
	return pItem != nullptr && !Vital(content.tuning, *pItem) &&
	       std::ranges::none_of(
	           content.driveClasses,
	           [&](const auto &drive) { return drive.second.pelletItemId == itemId; });
}


const Core::SkillNode *FindSkill(const ContentSet &content, std::string_view skillId)
{
	const auto skill = std::ranges::find(content.gameMode.skills, skillId, &Core::SkillNode::skillId);
	return skill == content.gameMode.skills.end() ? nullptr : &*skill;
}


std::vector<SkillRank> SkillsNeeded(const ProjectDefinition &project)
{
	std::vector<SkillRank> needed = project.requiredSkills;
	if (project.rank > 1)
		needed.push_back({project.teachesSkill, project.rank - 1});
	return needed;
}


std::vector<FacilityKind> WorkedAt(const TuningDefinition &tuning, const ProjectDefinition &project)
{
	if (project.facility)
		return {*project.facility};
	std::vector<FacilityKind> kinds;
	const auto ranked =
	    std::ranges::find(tuning.ranks.skills, project.teachesSkill, &RankedSkill::skillId);
	if (ranked != tuning.ranks.skills.end())
		for (const FacilitySelection &facility : ranked->facilities)
			kinds.push_back(*facility.kind);
	return kinds;
}


bool Repeats(const TuningDefinition &tuning, const ProjectDefinition &project)
{
	return project.builds == FacilityKind::ServerFarm ||
	       std::ranges::find(tuning.power.plants, project.builds, &PowerPlant::kind) !=
	           tuning.power.plants.end();
}


bool ShareAllowed(const StationTuning &tuning, int shareBps)
{
	return shareBps >= tuning.leastShareBps && shareBps <= tuning.mostShareBps &&
	       (shareBps - tuning.leastShareBps) % tuning.shareStepBps == 0;
}


bool StationFits(const Core::Skills &skills, std::span<const SkillRank> upgrades)
{
	std::set<std::string_view> effects;
	std::set<std::string_view> groups;
	return std::ranges::all_of(
	    upgrades,
	    [&](const SkillRank &upgrade)
	    {
		    const auto skill = std::ranges::find(skills, upgrade.skillId, &Core::SkillNode::skillId);
		    if (skill == skills.end() || skill->nodeType != Core::NodeType::Skill || upgrade.rank < 1 ||
		        upgrade.rank > skill->maxTiers)
			    return false;
		    const Core::EffectDefinition *pEffect =
		        Core::EffectCatalogue::Default().Find(skill->targetEffectID);
		    return pEffect != nullptr && pEffect->domain == Core::EffectDomain::Yard &&
		           effects.insert(skill->targetEffectID).second &&
		           (skill->exclusiveGroupId.empty() || groups.insert(skill->exclusiveGroupId).second) &&
		           std::ranges::all_of(
		               skill->requiredSkills,
		               [&](const Core::Prerequisite &needed)
		               {
			               return std::ranges::any_of(
			                   upgrades,
			                   [&](const SkillRank &held)
			                   {
				                   return held.skillId == needed.nodeId &&
				                          held.rank >= needed.requiredTier;
			                   });
		               });
	    });
}


const ShipClassSpec *FindHull(const ContentSet &content, std::string_view hullId)
{
	const auto hull = std::ranges::find(content.hulls, hullId, &ShipClassSpec::hullId);
	return hull == content.hulls.end() ? nullptr : &*hull;
}


std::vector<double> TanksOf(
    int occupants, const OxygenBank &bank, const OxygenTankDefinition &tank,
    double oxygenPerOccupantDay)
{
	const double needed = std::ceil(occupants * bank.endurance * oxygenPerOccupantDay / tank.oxygen);
	if (!(needed <= static_cast<double>(kMaxOxygenTanks)))
		return {};
	return std::vector<double>(
	    std::max(kMinOxygenTanks, static_cast<std::size_t>(std::max(needed, 0.0))), tank.oxygen);
}


const VenueDefinition *FindVenue(const ContentSet &content, std::string_view venueId)
{
	const auto selected = content.scenarios.find(content.scenario);
	if (selected == content.scenarios.end())
		return nullptr;
	const std::vector<VenueDefinition> &venues = selected->second.venues;
	const auto venue = std::ranges::find(venues, venueId, &VenueDefinition::venueId);
	return venue == venues.end() ? nullptr : &*venue;
}


const ColonyWorld *FindWorld(const ColonyTuning &colony, WorldKind kind)
{
	const auto world = std::ranges::find(colony.worlds, kind, &ColonyWorld::kind);
	return world == colony.worlds.end() ? nullptr : &*world;
}


double StageDone(const std::vector<TerraformStage> &stages, std::size_t at, std::uint64_t days)
{
	for (std::size_t before = 0; before < at; ++before)
		days -= std::min(days, stages[before].days);
	return std::min(1.0, static_cast<double>(days) / static_cast<double>(stages[at].days));
}


double Relieved(const std::vector<TerraformStage> &stages, std::string_view needId, std::uint64_t days)
{
	double given = 0.0;
	for (std::size_t at = 0; at < stages.size(); ++at)
		for (const NeedRelief &relief : stages[at].relief)
			if (relief.needId == needId)
				given += relief.share * StageDone(stages, at, days);
	return given;
}


std::uint64_t LitresPerTote(const Core::ItemNode &item)
{
	return item.container == Core::Container::Case ? Core::kLitresPerCase : Core::kLitresPerTote;
}


double CubicMetresPerTote(const Core::ItemNode &item)
{
	return static_cast<double>(LitresPerTote(item)) / static_cast<double>(Core::kLitresPerIbc);
}


double UnitsPerTote(const Core::ItemNode &item)
{
	return item.unitsPerCubicMetre * CubicMetresPerTote(item);
}


double PackedKilogramsPerCubicMetre(const Core::ItemNode &item)
{
	return item.density * item.packFactor * Core::kKilogramsPerTonne;
}
} // namespace Manifest::Content
