#include <manifest/trade/Economy.h>
#include <manifest/types/Units.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

#include <jettison/math/Integer.h>
#include <jettison/time/FixedStep.h>

namespace Manifest::Trade
{
namespace
{
// The bits of a double's mantissa after its leading one, and the points of its grid in one binary
// exponent's range.
constexpr int kMantissaBits = std::numeric_limits<double>::digits - 1;
constexpr double kGridPoints = 0x1p53;
} // namespace


double WorkRate(double health, double happiness, const Content::ConditionTuning &tuning)
{
	const auto factor = [](double condition, double floor)
	{ return floor + (1.0 - floor) * std::clamp(condition, 0.0, 100.0) / 100.0; };
	return factor(health, tuning.healthWorkFloor) * factor(happiness, tuning.happinessWorkFloor);
}


double Overworked(int quotaBps, const Content::OverworkTuning &tuning)
{
	return static_cast<double>(quotaBps - Core::kWholeBps) /
	       static_cast<double>(tuning.maxBps - Core::kWholeBps);
}


double Wearied(double fatigue, double overworked, double days, const Content::OverworkTuning &tuning)
{
	return fatigue < overworked ? std::min(overworked, fatigue + overworked * days / tuning.wearyDays)
	                            : std::max(overworked, fatigue - days / tuning.restDays);
}


Served Shared(double made, double households, double industry, double dataCentres)
{
	const auto share = [](double had, double drawn)
	{ return drawn > 0.0 ? std::clamp(had / drawn, 0.0, 1.0) : 1.0; };
	return {
	    share(made, households), share(made - households, industry),
	    share(made - households - industry, dataCentres)};
}


double KeptShare(const World::SkillRank &skill, const Content::RanksTuning &ranks)
{
	return ranks.upkeepFloor + (1.0 - ranks.upkeepFloor) * skill.kept;
}


double FacilityRate(
    const World::Knowledge &knowledge, Content::FacilityKind kind, const Content::RanksTuning &ranks)
{
	double rate = 1.0;
	for (const Content::RankedSkill &skill : ranks.skills)
		if (std::ranges::find(skill.facilities, kind, &Content::FacilitySelection::kind) !=
		    skill.facilities.end())
			if (const World::SkillRank *pKnown = World::Find(knowledge, skill.skillId))
				rate *= KeptShare(*pKnown, ranks) * (1.0 + skill.outputPerRank * pKnown->rank);
	return rate;
}


double Unstored(
    const World::Facilities &facilities, const World::Knowledge &knowledge,
    const Content::TuningDefinition &tuning)
{
	double megawatts = 0.0;
	for (const Content::PowerPlant &plant : tuning.power.plants)
		if (plant.fuelItem.empty())
			megawatts += (plant.stores ? -1.0 : 1.0) * plant.megawatts *
			             static_cast<double>(std::ranges::count(
			                 facilities.facilities, *plant.kind, &World::Facility::kind)) *
			             FacilityRate(knowledge, *plant.kind, tuning.ranks);
	return megawatts;
}


double WantedCompute(double population, const Content::ComputeTuning &tuning)
{
	return population / 1'000.0 * tuning.computePerThousand;
}


double PoweredRate(double industryServed, const Content::PowerTuning &tuning)
{
	return std::lerp(tuning.unpoweredWork, tuning.poweredWork, industryServed);
}


namespace
{
// The share of a need gone unmet, 0 to 1.
double UnmetShare(const NeedMet &need)
{
	return 1.0 - std::min(1.0, need.satisfied / need.required);
}
} // namespace


double Severity(std::span<const NeedMet> needs)
{
	double weights = 0.0;
	double unmet = 0.0;
	for (const NeedMet &need : needs)
	{
		if (need.required <= 0.0)
			continue;
		weights += need.weight;
		unmet += need.weight * UnmetShare(need);
	}
	return weights > 0.0 ? unmet / weights : 0.0;
}


double HealthLost(std::span<const NeedMet> needs)
{
	double lost = 0.0;
	for (const NeedMet &need : needs)
		if (need.required > 0.0)
			lost += need.healthLost * UnmetShare(need);
	return lost;
}


Condition Updated(
    Condition condition, double healthLost, double happiness, double hours,
    const Content::ConditionTuning &tuning)
{
	const auto moved = [&](double from, double to, double perHour)
	{ return std::clamp(from + (to - from) * std::min(1.0, perHour * hours), 0.0, 100.0); };
	return {
	    moved(condition.health, 100.0 - healthLost, tuning.healthPerHour),
	    moved(condition.happiness, happiness, tuning.happinessPerHour)};
}


void Earn(
    std::span<World::ClassHome> homes, std::span<const Content::PopulationClass> classes,
    double credits)
{
	for (std::size_t at = 0; at < homes.size(); ++at)
		homes[at].funds += credits * classes[at].income;
}


std::int64_t BasicIncomeDue(
    std::int64_t perThousand, double population, std::uint64_t turn, double days)
{
	const double each = static_cast<double>(perThousand) * population / 1'000.0 * days;
	return static_cast<std::int64_t>(
	    std::floor(each * static_cast<double>(turn + 1)) -
	    std::floor(each * static_cast<double>(turn)));
}


std::int64_t SteeredIncome(
    std::int64_t perThousand, double worked, bool wanting, double spare, double population,
    const Content::BasicIncomeTuning &tuning)
{
	if (population <= 0.0)
		return 0;
	if (worked < tuning.needBelow && wanting)
		perThousand += tuning.step;
	else if (worked > tuning.enoughAbove || !wanting)
		perThousand -= tuning.step;
	const double affordable = std::max(0.0, spare) / tuning.reserveDays / (population / 1'000.0);
	return static_cast<std::int64_t>(std::clamp(
	    static_cast<double>(perThousand), 0.0, std::min(affordable, static_cast<double>(tuning.most))));
}


int SteeredMinimumWage(
    int minimumBps, double happiness, std::int64_t gains, std::int64_t wages,
    const Content::MinimumWageTuning &tuning)
{
	const double gained = static_cast<double>(gains) * static_cast<double>(Core::kWholeBps);
	const auto paid = static_cast<double>(wages);
	if (wages > 0 && happiness < tuning.happinessBelow && gained >= paid * tuning.raiseGainsBps)
		minimumBps += tuning.stepBps;
	else if (wages == 0 || gained <= paid * tuning.lowerGainsBps)
		minimumBps -= tuning.stepBps;
	return std::clamp(minimumBps, static_cast<int>(Core::kWholeBps), tuning.mostBps);
}


void PayTogether(std::span<World::ClassHome> homes, std::span<const double> weights, double credits)
{
	const double total = std::accumulate(weights.begin(), weights.end(), 0.0);
	double unpaid = credits;
	for (std::size_t at = 0; at < homes.size() && total > 0.0; ++at)
	{
		const double paid = std::min(homes[at].funds, credits * weights[at] / total);
		homes[at].funds -= paid;
		unpaid -= paid;
	}
	double left = 0.0;
	for (const World::ClassHome &home : homes)
		left += home.funds;
	if (unpaid <= 0.0 || left <= 0.0)
		return;
	const double kept = std::max(0.0, 1.0 - unpaid / left);
	for (World::ClassHome &home : homes)
		home.funds *= kept;
}


double Afforded(double spend, double cost)
{
	return cost > 0.0 ? std::min(1.0, spend / cost) : 1.0;
}


World::ClassHome Furnished(
    World::ClassHome home, double bought, double days, const Content::HappinessTuning &tuning)
{
	const auto moved = [&](double from, double over)
	{ return std::clamp(from + (bought - from) * std::min(1.0, days / over), 0.0, 1.0); };
	home.possessions = moved(home.possessions, tuning.wearDays);
	home.lately = moved(home.lately, tuning.newDays);
	return home;
}


double Contentment(
    std::span<const World::ClassHome> homes, std::span<const Content::PopulationClass> classes,
    double variety, const Content::HappinessTuning &tuning)
{
	double points = tuning.variety * variety;
	for (std::size_t at = 0; at < homes.size(); ++at)
		points += classes[at].people *
		          (tuning.possessions * homes[at].possessions + tuning.somethingNew * homes[at].lately);
	return points;
}


Withholding Withhold(std::int64_t gross, std::int64_t carry, int rateBps)
{
	// The carry is below a credit and the rate at most a whole, so the withheld credits cannot pass
	// gross; the product passes the credits' range, so in 128 bits.
	const __int128 total = static_cast<__int128>(gross) * rateBps + carry;
	const auto withheld = static_cast<std::int64_t>(total / Core::kWholeBps);
	return {gross - withheld, withheld, static_cast<std::int64_t>(total % Core::kWholeBps)};
}


std::int64_t Earned(std::int64_t wages, double progress, double duration)
{
	if (wages <= 0 || duration <= 0.0 || progress <= 0.0)
		return 0;
	if (progress >= duration)
		return wages;

	// Compared as a double first: near the credits' limit the product can round to 2^63.
	const double earned = std::floor(static_cast<double>(wages) * (progress / duration));
	return earned < static_cast<double>(wages) ? static_cast<std::int64_t>(earned) : wages;
}


// Within one binary exponent's range a double's values are a grid of one spacing, so adding the same
// work to a point of it moves it by the same whole number of spacings each time, the work rounded to
// the grid, unless the work is exactly half a spacing over a whole number of them, when the rounding
// to even depends on the point. Those additions are made at once; a tie, an addition leaving the
// range and a subnormal progress are made one at a time.
std::uint64_t DrawsKept(double periodSeconds, double hours)
{
	return Jettison::Math::SaturatingCast<std::uint64_t>(
	    1.0 + std::floor(hours * Jettison::Time::kSecondsPerHour / periodSeconds));
}


std::vector<std::uint64_t> Rationed(std::span<const std::uint64_t> wanted, std::uint64_t room)
{
	const std::uint64_t all = std::accumulate(wanted.begin(), wanted.end(), std::uint64_t{0});
	std::vector<std::uint64_t> given{wanted.begin(), wanted.end()};
	if (all <= room)
		return given;
	std::uint64_t left = room;
	for (std::uint64_t &each : given)
	{
		each = static_cast<std::uint64_t>(static_cast<unsigned __int128>(each) * room / all);
		left -= each;
	}
	for (std::size_t at = 0; at < given.size() && left > 0; ++at)
	{
		const std::uint64_t more = std::min(left, wanted[at] - given[at]);
		given[at] += more;
		left -= more;
	}
	return given;
}


double Added(double progress, double work, std::uint64_t times)
{
	while (times > 0)
	{
		const double next = progress + work;

		// The work rounds away, and so it does every time after.
		if (next == progress)
			return progress;
		if (!std::isnormal(progress))
		{
			progress = next;
			--times;
			continue;
		}
		const int exponent = std::ilogb(progress);
		const double spacing = std::ldexp(1.0, exponent - kMantissaBits);
		const double step = next - progress;
		if (next >= std::ldexp(1.0, exponent + 1) || 2.0 * std::abs(work - step) == spacing)
		{
			progress = next;
			--times;
			continue;
		}

		// In spacings: the point, the step and how many steps stay in the range.
		const double units = progress / spacing;
		const double stride = step / spacing;
		auto steps = static_cast<std::uint64_t>(std::floor((kGridPoints - 1.0 - units) / stride));
		steps = std::min(steps, times);
		while (steps > 0 && units + static_cast<double>(steps) * stride > kGridPoints - 1.0)
			--steps;
		if (steps == 0)
		{
			progress = next;
			--times;
			continue;
		}
		progress = (units + static_cast<double>(steps) * stride) * spacing;
		times -= steps;
	}
	return progress;
}
} // namespace Manifest::Trade
