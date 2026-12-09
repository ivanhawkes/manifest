#include <manifest/types/EffectTypes.h>

#include <array>

#include <sstream>
#include <string>


namespace Manifest::Core
{
namespace
{
// Each row at its enumerator's index, and the last enumerator the last row: none left out or out of
// order.
static_assert(
    []
    {
	    for (std::size_t at = 0; at < kStatTable.size(); ++at)
		    if (kStatTable[at].stat != static_cast<EffectStat>(at))
			    return false;
	    return kStatTable.back().stat == EffectStat::EducationCoverage;
    }());


const StatInfo *FindStatInfo(EffectStat stat)
{
	for (const auto &info : kStatTable)
	{
		if (info.stat == stat)
		{
			return &info;
		}
	}

	return nullptr;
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


const char *DescribeEffectOperator(EffectOperator Operator)
{
	switch (Operator)
	{
		case EffectOperator::Add: return "add";
		case EffectOperator::Multiply: return "multiply";
		case EffectOperator::Set: return "set";
	}

	return "unknown";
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


const std::vector<EffectStat> &AllEffectStats()
{
	// Built once, in the table order, so the caller never pays for it per call and
	// the order is the declaration order of the enum.
	static const std::vector<EffectStat> stats = []
	{
		std::vector<EffectStat> built;
		built.reserve(kStatTable.size());

		for (const auto &info : kStatTable)
		{
			built.push_back(info.stat);
		}

		return built;
	}();

	return stats;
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


std::string FormatEffectStatValue(double value)
{
	std::ostringstream out;

	// Six significant digits, so 1500.0 m3 prints as 1500 and 1.2 GFLOP/s as 1.2,
	// and the whole number of a stat that counts in integers stays a whole number.
	out.precision(6);
	out << value;

	return out.str();
}


std::string DescribeEffectModifier(const EffectModifier &modifier)
{
	std::ostringstream out;

	out << DescribeEffectOperator(modifier.op) << " " << StatName(modifier.stat);

	const std::string unit = StatUnit(modifier.stat);

	if (!unit.empty())
	{
		out << " (" << unit << ")";
	}

	out << " " << FormatEffectStatValue(modifier.perTier) << " per tier";

	return out.str();
}
} // namespace Manifest::Core
