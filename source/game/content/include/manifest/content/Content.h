#pragma once

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include <entt/entity/fwd.hpp>

#include <jettison/dock/Definitions.h>
#include <jettison/physics/Parts.h>
#include <jettison/vfs/Mount.h>
#include <manifest/space/Cruise.h>
#include <manifest/space/Galaxy.h>
#include <manifest/space/Routes.h>
#include <manifest/space/StarSystem.h>

#include <manifest/config/NamePools.h>
#include <manifest/config/SimulationConfig.h>
#include <manifest/content/ContentIdentity.h>
#include <manifest/content/Definitions.h>
#include <manifest/content/NameFilter.h>
#include <manifest/content/PolicyScripts.h>

namespace Jettison::Sim
{
class DefinitionRegistry;
}

namespace Manifest::Content
{
// A rule the loaded definitions break, naming the record's virtual path, its type and ID, the field
// and the mounts that gave the record, bottom first.
class ContentError : public std::runtime_error
{
  public:
	using std::runtime_error::runtime_error;
};

// A lane as a route takes it: the gate it enters by and the one it leaves by, each with its system, an
// index in ContentSet::systems.
struct Jump
{
	std::size_t system{0};
	std::string gate;
	std::size_t arrivalSystem{0};
	std::string arrivalGate;
	double transitSeconds{0.0};
	std::int64_t toll{0};
};

// What a game runs on: every definition loaded and checked, resolved for one game mode, and the
// identity of the whole set. It holds no reference to the files or the registry it was read from.
struct ContentSet
{
	// In the mode's order.
	Core::Ages ages;

	// Every category, in registry order: their order has no meaning to the game.
	Core::Categories categories;

	// The mode's items and skills, in its order.
	Core::GameModeNode gameMode;
	Core::UniverseNamePools names;

	// Every hull, in registry order.
	std::vector<ShipClassSpec> hulls;

	// The mode's hulls with a price, the cheapest first: what a dry dock sells (D-208).
	std::vector<std::string> hullsForSale;

	// Every offer a company may buy, in registry order.
	std::vector<OfferDefinition> offers;

	// Every drive class, by driveId.
	std::map<std::string, DriveDefinition, std::less<>> driveClasses;

	// Jettison's docks as authored (D-062), by record name: the pad classes, each hull's dock hull and
	// cruise drive, by its Manifest.Hull's record name, and the station layouts.
	Jettison::Dock::BerthClasses padClasses;
	std::map<std::string, Jettison::Dock::VehicleDefinition, std::less<>> dockHulls;

	// The landing gear of the hulls that have any, by the same name (Gear.h).
	std::map<std::string, Jettison::Physics::PartsDefinition, std::less<>> gear;
	std::map<std::string, Manifest::Space::CruiseDrive, std::less<>> drives;
	std::map<std::string, Jettison::Dock::PlatformLayout, std::less<>> layouts;

	// The balance record, tuning/balance.
	TuningDefinition tuning;

	// Every scenario by its name, checked against its own game mode, which need not be this set's.
	std::map<std::string, ScenarioDefinition, std::less<>> scenarios;

	// The scenario selected, by its name; empty for a set selected by game mode alone.
	std::string scenario;

	// The scenario's star systems, resolved, in its order; none with no scenario selected.
	std::vector<Manifest::Space::StarSystem> systems;

	// The systems and the scenario's lanes as a galaxy, its systems in the same order.
	Manifest::Space::Galaxy galaxy;

	// The lanes a ship at each body but a station or a gate takes to each venue of another planet, in
	// order, by the body's system (an index in systems), its name and the venue's ID; none for a venue
	// no lanes lead to, or one of the same system quicker to cruise to. The quickest, a crossing
	// between two planets taken as two days whatever they are, so that no route changes as the planets
	// move (RouteTo).
	std::map<std::tuple<std::size_t, std::string, std::string>, std::vector<Jump>> routes;

	// Over every definition loaded, the mode's or not, and the scenario selected.
	ContentIdentity identity;

	// The scripts a standing policy may rank its trades by, the mods' (L39).
	PolicyScripts policyScripts;

	// The words no name may have, a host's to read (ReadNameFilter) and in no identity; none refused
	// for a set loaded without one.
	NameFilter nameFilter;
};

// Loads every definition type into the registry, which reads through its file system, holds the
// whole set to the schema's rules (docs/content.md, "Loading and validation"), every game mode
// included, and builds the content set for the mode, a game-mode record's name. The defaults one field
// takes from another (an empty skill display name is its ID) are filled in the set, not the registry.
// Throws Jettison::Serialise::FormatError for a record that does not read, and ContentError for a
// broken rule; the registry is then to be discarded.
ContentSet LoadContent(Jettison::Sim::DefinitionRegistry &registry, std::string_view gameMode);

// The same for a scenario, a scenario record's name: the set is for its game mode, and its name is
// in the set's identity. What a host and the validator run.
ContentSet LoadScenario(Jettison::Sim::DefinitionRegistry &registry, std::string_view scenario);

// The same as LoadContent, over the sources mounted read-only in order, a later one over an earlier, in
// a file system and a registry of its own that are gone when it returns: a failure anywhere leaves
// nothing behind, so a caller's working content is kept by keeping its own set.
ContentSet LoadContent(std::span<const Jettison::Vfs::Mount> sources, std::string_view gameMode);

// The lanes from the body of the system, an index in ContentSet::systems, to a venue of another planet:
// a station's or a gate's are its planet's, and a body's the system has not its star's. Null where none
// lead.
const std::vector<Jump> *RouteTo(
    const ContentSet &content, std::size_t system, std::string_view body, std::string_view venueId);

// RouteTo over the stargate pairs joined in the registry too (Jettison::Transit::Link, L10), planned
// again from the registry as it is, at the same crossings, where it holds any or the ways are limited;
// RouteTo's otherwise. A gate site added to a system while the world runs (Space::GateSites, L11) is at
// its planet, as a system's own gates are. Given what it takes, over those ways alone
// (Space::PlotRoute).
std::optional<std::vector<Jump>> RouteOver(
    const ContentSet &content, const entt::registry &links, std::size_t system, std::string_view body,
    std::string_view venueId, const Manifest::Space::Takes &takes = {});

// A ship's fee class (D-100), the pad class of its hull's dock hull, which venues charge it by
// (ChargesTuning, World::Fees); empty for a hull with no dock hull.
std::string FeeClass(const ContentSet &content, std::string_view hullId);

// The drive class a hull flies (ShipClassSpec::driveId), or null for a hull the set does not
// have; content holds every hull's to a drive class.
const DriveDefinition *DriveOf(const ContentSet &content, std::string_view hullId);

// The kilograms in one of the item's traded units: 1 for an item traded by the kilogram, and else its
// density and pack factor over its units to the cubic metre (100 for a pulse unit). A magazine and a
// burn are in kilograms; an item is bought, carried and priced by its unit.
double KilogramsPerUnit(const Core::ItemNode &item);

// Whether a pad of the venue's station layout, display ones aside, takes the hull's dock hull
// (Jettison::Dock::Fits): what a journey to the venue and a policy's choice of it are held to. The
// venue is the selected scenario's, or with none selected any scenario's; false for a venue of none or
// a hull with no dock hull.
bool PadFits(const ContentSet &content, std::string_view venueId, std::string_view hullId);

// The drive's pellet item in the set, which content holds every drive's to.
const Core::ItemNode &PelletItem(const ContentSet &content, const DriveDefinition &drive);

// The selected scenario. Throws std::invalid_argument for a set with none selected.
const ScenarioDefinition &SelectedScenario(const ContentSet &content);

// The game mode's item by its ID, or null for none.
const Core::ItemNode *FindItem(const ContentSet &content, std::string_view itemId);

// Whether a polity may ban the item (L120): one of the game mode's that is not licensed, that no need
// is met by and no ship lives or flies on, its oxygen, cartridges, reaction mass and any drive's
// pellets, so that no ban starves a region or strands a ship.
bool Bannable(const ContentSet &content, std::string_view itemId);

// The game mode's skill by its ID, or null for none.
const Core::SkillNode *FindSkill(const ContentSet &content, std::string_view skillId);

// What a region must know before the project starts: the skills it requires and, for a rank past the
// first, the rank below.
std::vector<SkillRank> SkillsNeeded(const ProjectDefinition &project);

// What the project is worked at, any one of them: its own facility, or those its skill's ranks raise
// (L31f); none for one worked on the land.
std::vector<FacilityKind> WorkedAt(const TuningDefinition &tuning, const ProjectDefinition &project);

// Whether the project is worked again once done, for another power plant or server farm.
bool Repeats(const TuningDefinition &tuning, const ProjectDefinition &project);

// Whether a station may hold the upgrades (L115): each a Skill node, among the skills, of a yard effect
// no other of them has, at a tier up to its maxTiers and with its prerequisites among them. What a
// venue starts with, a station buys (Company::UpgradeStation) and a save holds are all held to.
bool StationFits(const Core::Skills &skills, std::span<const SkillRank> upgrades);

// Whether a station's operator may post the share of upgrades: within the tuning's bounds, on its step.
bool ShareAllowed(const StationTuning &tuning, int shareBps);

// The hull by its ID, or null for none.
const ShipClassSpec *FindHull(const ContentSet &content, std::string_view hullId);

// The fewest tanks a hull's oxygen bank holds, so that one is serviced while another supplies (D-050),
// and the most.
inline constexpr std::size_t kMinOxygenTanks = 2;
inline constexpr std::size_t kMaxOxygenTanks = 64;

// A bank's tanks as installed (L07): as many of its tank type as the hull's occupants breathe at the
// rate, in kilograms an occupant-day, over its endurance, at least kMinOxygenTanks, each holding the
// tank's oxygen; none for more than kMaxOxygenTanks.
std::vector<double> TanksOf(
    int occupants, const OxygenBank &bank, const OxygenTankDefinition &tank,
    double oxygenPerOccupantDay);

// The selected scenario's venue by its ID, or null for none or with no scenario selected.
const VenueDefinition *FindVenue(const ContentSet &content, std::string_view venueId);

// The kind of world's part of the colony tuning (L33), or null for a kind the frontier generates none
// of.
const ColonyWorld *FindWorld(const ColonyTuning &colony, WorldKind kind);

// How much of the stage of terraforming at the place given is done, 0 to 1, after the days of work
// given on a world, those of the stages before it first.
double StageDone(const std::vector<TerraformStage> &stages, std::size_t at, std::uint64_t days);

// The share of the need a world terraformed for the days given meets itself (L90): each stage's relief
// of it by how much of that stage is done.
double Relieved(const std::vector<TerraformStage> &stages, std::string_view needId, std::uint64_t days);

// The litres each count of the item fills, its tote's or its case's; the same in cubic metres; and its
// traded units in one.
std::uint64_t LitresPerTote(const Core::ItemNode &item);
double CubicMetresPerTote(const Core::ItemNode &item);
double UnitsPerTote(const Core::ItemNode &item);

// A cubic metre of the item as packed, in kilograms: its density, water's 1 a tonne to it, by its
// pack factor.
double PackedKilogramsPerCubicMetre(const Core::ItemNode &item);
} // namespace Manifest::Content
