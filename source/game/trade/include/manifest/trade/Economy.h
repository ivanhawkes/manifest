#pragma once

#include <algorithm>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <manifest/content/Definitions.h>
#include <manifest/world/State.h>

namespace Manifest::Trade
{
// The regional economy (W04), the step's second system (docs/architecture.md, "The step, in order"),
// which Register adds. Each step every region's employer works its batches at its region's work rate,
// as its condition was at the end of the step before; on the last step of each economic turn it pays
// the wages earned, sells what it has made to the venue's broker at its bid, its households buy and
// consume their essentials and then, met or not, their optional goods as far as each class will
// spend (D-142), and the region's health and happiness move with the interval's shortage and what
// they own. As each simulation day's last step ends, after
// its turn, each region whose governor the AI runs steers its wage-tax rate (D-120): up
// economy.wageTax.stepBps while its public account holds less than reservePerPerson credits for each
// of its people, down by it while it holds more than surplusBps of that, within minBps and maxBps,
// so the day's payroll was paid at the rate it had.
inline constexpr std::string_view kEconomy = "manifest.economy";

// The share of its full rate a region's production works at: each condition's factor runs from its own
// floor at 0 to 1 at 100, and the two multiply (docs/economy.md, "Production").
double WorkRate(double health, double happiness, const Content::ConditionTuning &tuning);

// How far a quota drives people past the normal rate, 0 at kWholeBps to 1 at the tuning's maxBps.
double Overworked(int quotaBps, const Content::OverworkTuning &tuning);

// A region's fatigue, 0 to 1, after the days given of being driven that far past the normal rate, 0
// to 1. It grows evenly to as much as it is driven, over wearyDays, and past that it rests, wholly in
// restDays.
double Wearied(double fatigue, double overworked, double days, const Content::OverworkTuning &tuning);

// The shares, 0 to 1, of what a region's households, its industry and its data centres each draw that
// they have of the megawatts made (D-103), in that order; one that draws nothing has all of it.
struct Served
{
	double households{1.0};
	double industry{1.0};
	double dataCentres{1.0};
};
Served Shared(double made, double households, double industry, double dataCentres);

// The share of what a rank gives that its upkeep leaves it (D-139).
double KeptShare(const World::SkillRank &skill, const Content::RanksTuning &ranks);

// What the region's ranks have a facility of the kind make, in times what one makes at rank 0 (L31f):
// 1 for a kind that no rank it knows raises.
double FacilityRate(
    const World::Knowledge &knowledge, Content::FacilityKind kind, const Content::RanksTuning &ranks);

// The megawatts the region's plants that burn no fuel make beyond what its storage already keeps
// (L31e).
double Unstored(
    const World::Facilities &facilities, const World::Knowledge &knowledge,
    const Content::TuningDefinition &tuning);

// The exaflops a region's AI lab wants for its people (L31d).
double WantedCompute(double population, const Content::ComputeTuning &tuning);

// The rate its power has a region's industry work at, of one's without power: from the tuning's
// unpoweredWork with none of what it draws to its poweredWork with all of it.
double PoweredRate(double industryServed, const Content::PowerTuning &tuning);

// One need's interval: its weight, what it required and what was consumed, in its unit.
struct NeedMet
{
	double weight{0.0};
	double required{0.0};
	double satisfied{0.0};

	// The points of health the lack of all of it takes (Content::NeedDefinition::healthLost).
	double healthLost{0.0};
};

// The weighted share of the required needs gone unmet, each need's fulfilment capped at all of it so
// that a surplus of one cannot make up for another: 0 to 1, and 0 when nothing is required.
double Severity(std::span<const NeedMet> needs);

// The points of health the needs' unmet shares take, each need's at most its healthLost (D-141).
double HealthLost(std::span<const NeedMet> needs);

struct Condition
{
	double health{0.0};
	double happiness{0.0};
};

// The condition after an interval of the hours given, each moved its share of the way to the level the
// region's supplies keep it at (D-138), 100 with every need met, and held to [0, 100]. Health's is
// healthLost below that (D-141), and happiness's is the one given (Contentment, with what the ranks
// give).
Condition Updated(
    Condition condition, double healthLost, double happiness, double hours,
    const Content::ConditionTuning &tuning);

// Credits come to a region's classes, each its share of the income (L80). The homes are the tuning's
// classes, in its order.
void Earn(
    std::span<World::ClassHome> homes, std::span<const Content::PopulationClass> classes,
    double credits);

// What each load has of the room for them all (L49): all it wants while there is room, else a share of
// the room as its is of what they all want, the few totes left by rounding to the first of them.
std::vector<std::uint64_t> Rationed(std::span<const std::uint64_t> wanted, std::uint64_t room);

// How many draws of a good its user keeps in store (L128), one made each so many seconds and never at
// an infinity of them: the next, and every further one that falls in the hours given, which must be
// more than the two a tote can take from its buying to the ground.
std::uint64_t DrawsKept(double periodSeconds, double hours);

// A household's consumption of one item, in the need's unit, the one rule the economy's households and
// a colony's people (L13) both eat by: the quantity left is taken from the tote the pantry has opened,
// and then from whole totes opened one at a time for as long as take() gives one (it takes a tote from
// the household's stock, whether it held one), each holding unitsPerTote. What is left of the quantity,
// 0 when all was consumed; a tote used up leaves the pantry.
template <typename Take>
double Eaten(
    World::Pantry &pantry, const std::string &itemId, double unitsPerTote, double left, Take take)
{
	auto opened = std::ranges::find(pantry.opened, itemId, &World::Opened::itemId);
	while (left > 0.0)
	{
		if (opened == pantry.opened.end() || opened->quantity <= 0.0)
		{
			if (!take())
				break;
			if (opened == pantry.opened.end())
				opened = pantry.opened.insert(
				    std::ranges::lower_bound(pantry.opened, itemId, {}, &World::Opened::itemId),
				    {itemId, 0.0});
			opened->quantity += unitsPerTote;
		}
		const double taken = std::min(left, opened->quantity);
		opened->quantity -= taken;
		left -= taken;
	}
	std::erase_if(pantry.opened, [](const World::Opened &each) { return each.quantity <= 0.0; });
	return left;
}

// What a basic income of the credits given for each thousand people a day comes to in a turn, the turns
// counted from 0 and each the days given long: whole credits, the parts of one made up over the turns.
std::int64_t BasicIncomeDue(
    std::int64_t perThousand, double population, std::uint64_t turn, double days);

// The basic income an AI governor pays after a day of the one given, its people working at the share of
// their full rate given (Content::BasicIncomeTuning); 0 for none. It rises only while more money would
// buy its people what they lack (wanting), the one way it moves their work, and falls while it would
// not; and it is no more than the treasury's spare, what it holds above its governor's reserve, pays
// for reserveDays (L91).
std::int64_t SteeredIncome(
    std::int64_t perThousand, double worked, bool wanting, double spare, double population,
    const Content::BasicIncomeTuning &tuning);

// The minimum wage a governor no player directs sets after a day of the one given, in basis points of
// the normal wage (Content::MinimumWageTuning), by its people's happiness and their employer's gains
// and wages of late: never below the normal wage, and down again where the employer pays more than it
// gains or employs no one, so that it is not what keeps them from work.
int SteeredMinimumWage(
    int minimumBps, double happiness, std::int64_t gains, std::int64_t wages,
    const Content::MinimumWageTuning &tuning);

// The classes pay the credits by the weights given, each no more than it has, and what that leaves
// unpaid by what each has left.
void PayTogether(std::span<World::ClassHome> homes, std::span<const double> weights, double credits);

// How much of what it wants a class buys, 0 to 1: what it will spend in a day over what that costs a
// day, and all of it when it costs nothing.
double Afforded(double spend, double cost);

// What a class's possessions and what it has bought lately become over the days given, having bought
// the share of what it wants: what it owns wears out over wearDays and what is new pleases for newDays.
World::ClassHome Furnished(
    World::ClassHome home, double bought, double days, const Content::HappinessTuning &tuning);

// The points of happiness the classes have from what they own and have bought lately, by their people,
// and from the variety on sale, 0 to 1.
double Contentment(
    std::span<const World::ClassHome> homes, std::span<const Content::PopulationClass> classes,
    double variety, const Content::HappinessTuning &tuning);

// A gross wage payment split between the households and the treasury at the rate, in basis points of
// it, 0 to Core::kWholeBps: the whole credits of the gross times the rate, with the carry, withheld,
// and the part of a credit left carried to the next payment by the same employer, in 1 / kWholeBps of
// a credit, so that ten one-credit payments withhold what one ten-credit payment does. The carry given
// is below kWholeBps.
struct Withholding
{
	std::int64_t households{0};
	std::int64_t treasury{0};
	std::int64_t carry{0};
};

Withholding Withhold(std::int64_t gross, std::int64_t carry, int rateBps);

// The whole credits of a batch's gross wage bill its progress has earned, rounded down.
std::int64_t Earned(std::int64_t wages, double progress, double duration);

// The progress after the work, at least 0, is added to it the times given one addition at a time, as
// each step adds it: to the bit, the additions within a binary exponent's range worked out at once.
double Added(double progress, double work, std::uint64_t times);
} // namespace Manifest::Trade
