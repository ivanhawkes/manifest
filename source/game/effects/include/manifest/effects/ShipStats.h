#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include <manifest/effects/EffectCatalogue.h>
#include <manifest/types/EffectTypes.h>


namespace Manifest::Core
{
// A hull's oxygen bank as designed: its tanks' type (data/ships/oxygen-tanks.yaml) and its endurance,
// the days of oxygen it carries for its occupants.
struct OxygenBank
{
	std::string tankId;
	double endurance{0.0};
};


// A class of hull, as data/ships/hulls.yaml defines it: the stats every ship of it starts with,
// the systems it has a slot for, and its life support.
//
// The base is the hull that has bought none of the tree: what a long-haul trader is
// worth before the player spends a single tier on it. The ship systems of
// data/skill-tree/spaceship.yaml then improve these numbers a tier at a time, and the
// catalogue says by how much.
struct ShipClassSpec
{
	std::string hullId; // "HullTraderLongHaul", the id a ship's hullId names
	std::string className;
	std::string description;

	std::map<EffectStat, double> baseStats;

	// The effects the hull has a slot for, by effect id. A hull with no slot for an
	// effect refuses the system: a salvage rig cannot be fitted to a hull that has no
	// rig frame, and the shipyard tree is where the hulls with more slots come from.
	std::vector<std::string> fitableEffects;

	// Empty where the design has not selected the value (data/ships/hulls.yaml).
	std::optional<int> occupants;

	// The operating oxygen bank it is built with (D-050, L07), by its tank type and the days of oxygen
	// it carries for its occupants; and the bank as installed, each tank's capacity in kilograms, which
	// content makes from it (Content::TanksOf), not authored.
	std::optional<OxygenBank> oxygenBank;
	std::optional<std::vector<double>> oxygenTanks;
	std::optional<int> scrubberCartridges;

	// The pellets its drive's magazine holds, in kilograms (D-108), apart from the hold.
	std::optional<double> pelletMagazine;

	// The Manifest.Drive it flies, by driveId (D-108).
	std::string driveId;

	// In kilograms, as it flies: a ship of a hull with none cannot be spawned.
	std::optional<double> mass;
};


// A hull's stats from its base and the tier of each effect fitted to it, by effect id: the base
// with each effect's modifiers applied in sorted effect id order, so the same systems give the same
// numbers on every platform. An effect the catalogue does not define buys nothing. Company computes
// a hosted ship's stats here (docs/companies.md).
std::map<EffectStat, double> ShipStats(
    const EffectCatalogue &catalogue, const std::map<EffectStat, double> &base,
    const std::map<std::string, int> &tiers);
} // namespace Manifest::Core
