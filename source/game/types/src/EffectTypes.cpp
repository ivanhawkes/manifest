#include <manifest/types/EffectTypes.h>

#include <array>

#include <string>


namespace Manifest::Core
{
namespace
{
// A row for every enumerator before Count, each at its enumerator's index: none left out or out of
// order, so a stat's row is found by its index.
static_assert(kStatTable.size() == static_cast<std::size_t>(EffectStat::Count));
static_assert(
    []
    {
	    for (std::size_t at = 0; at < kStatTable.size(); ++at)
		    if (kStatTable[at].stat != static_cast<EffectStat>(at))
			    return false;
	    return true;
    }());


const StatInfo *FindStatInfo(EffectStat stat)
{
	const auto at = static_cast<std::size_t>(stat);

	return at < kStatTable.size() ? &kStatTable[at] : nullptr;
}
} // namespace


const char *DescribeEffectDomain(EffectDomain domain)
{
	switch (domain)
	{
		case EffectDomain::Ship: return "Ship";
		case EffectDomain::Yard: return "Yard";
		case EffectDomain::Route: return "Route";
		case EffectDomain::Survey: return "Survey";
		case EffectDomain::Market: return "Market";
		case EffectDomain::Body: return "Body";
	}

	return "Unknown";
}


const char *StatName(EffectStat stat)
{
	const StatInfo *info = FindStatInfo(stat);

	return info != nullptr ? info->name : "Unknown Stat";
}


const char *StatUnit(EffectStat stat)
{
	const StatInfo *info = FindStatInfo(stat);

	return info != nullptr ? info->unit : "";
}


EffectDomain StatDomain(EffectStat stat)
{
	const StatInfo *info = FindStatInfo(stat);

	return info != nullptr ? info->domain : EffectDomain::Ship;
}


void ApplyEffectModifiers(
    std::map<EffectStat, double> &stats, const EffectModifier &modifier, int tiers)
{
	if (tiers <= 0)
	{
		return;
	}

	double &target = stats[modifier.stat];
	const double current = target;

	switch (modifier.op)
	{
		case EffectOperator::Add:
			target = current + modifier.perTier * static_cast<double>(tiers);
			break;

		case EffectOperator::Multiply:
			target = current * (1.0 + modifier.perTier * static_cast<double>(tiers));
			break;

		case EffectOperator::Set:
			// A cap does not stack: buying a tier of it raises the ceiling, it does not
			// add the ceiling to itself.
			target = modifier.perTier;
			break;
	}
}


} // namespace Manifest::Core
