#include <manifest/effects/ShipStats.h>


namespace Manifest::Core
{
std::map<EffectStat, double> ShipStats(
    const EffectCatalogue &catalogue, const std::map<EffectStat, double> &base,
    const std::map<std::string, int> &tiers)
{
	std::map<EffectStat, double> stats = base;

	// In effect id order: a Multiply and a Set depend on what a previous effect left behind, so an
	// order that moved between runs would move the hull with it.
	for (const auto &[effectId, tier] : tiers)
	{
		const EffectDefinition *definition = catalogue.Find(effectId);

		// A catalogue swap, mid-game: the system stays fitted and buys nothing.
		if (definition == nullptr)
			continue;

		for (const auto &modifier : definition->modifiers)
			ApplyEffectModifiers(stats, modifier, tier);
	}

	return stats;
}
} // namespace Manifest::Core
