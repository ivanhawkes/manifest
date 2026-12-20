#pragma once

#include <map>
#include <string>

#include <manifest/effects/EffectCatalogue.h>
#include <manifest/effects/EffectTypes.h>


namespace Manifest::Core
{
// One of a hull's stats, from its base, 0 for a stat it does not list, and the tier of each effect
// fitted to it, by effect id: each effect's modifiers of the stat applied in sorted effect id order,
// so the same systems give the same number on every platform. An effect the catalogue does not define
// buys nothing. Company reads a hosted ship's stats here (docs/companies.md).
double ShipStat(
    const EffectCatalogue &catalogue, const std::map<EffectStat, double> &base,
    const std::map<std::string, int> &tiers, EffectStat stat);
} // namespace Manifest::Core
