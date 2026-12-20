#include <manifest/effects/ShipStats.h>


namespace Manifest::Core
{
double ShipStat(
    const EffectCatalogue &catalogue, const std::map<EffectStat, double> &base,
    const std::map<std::string, int> &tiers, EffectStat stat)
{
	const auto listed = base.find(stat);
	double value = listed == base.end() ? 0.0 : listed->second;

	// In effect id order: a Multiply depends on what a previous effect left behind, so an order that
	// moved between runs would move the hull with it.
	for (const auto &[effectId, tier] : tiers)
	{
		const EffectDefinition *definition = catalogue.Find(effectId);

		// A catalogue swap, mid-game: the system stays fitted and buys nothing.
		if (definition == nullptr || tier <= 0)
			continue;

		for (const EffectModifier &modifier : definition->modifiers)
		{
			if (modifier.stat != stat)
				continue;
			const double worth = modifier.perTier * static_cast<double>(tier);
			switch (modifier.op)
			{
				case EffectOperator::Add: value += worth; break;
				case EffectOperator::Multiply: value *= 1.0 + worth; break;
			}
		}
	}

	return value;
}
} // namespace Manifest::Core
