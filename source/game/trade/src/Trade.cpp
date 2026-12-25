#include <manifest/trade/Trade.h>

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <format>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <numbers>
#include <numeric>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include <jettison/core/Assert.h>
#include <jettison/ecs/Scheduler.h>
#include <jettison/math/Integer.h>
#include <jettison/profile/Profile.h>
#include <jettison/reflect/Reflect.h>
#include <jettison/sim/Order.h>
#include <jettison/spatial/FrameIndices.h>
#include <jettison/time/FixedStep.h>

#include <manifest/trade/Credit.h>
#include <manifest/trade/Economy.h>
#include <manifest/travel/Travel.h>
#include <manifest/types/Decimal.h>
#include <manifest/types/Pricing.h>
#include <manifest/types/Units.h>
#include <manifest/world/Customs.h>
#include <manifest/world/FromContent.h>
#include <manifest/world/Haulage.h>
#include <manifest/world/LifeSupport.h>
#include <manifest/world/Markets.h>
#include <manifest/world/Periods.h>
#include <manifest/world/Social.h>
#include <manifest/world/World.h>

namespace Manifest::Trade
{
namespace
{
using Command::Actor;
using Command::Result;
using Core::Decimal;
using Jettison::Sim::SimWorld;
using Jettison::Time::kSecondsPerDay;
using Jettison::Time::kSecondsPerHour;
using World::Kind;
using World::Side;


// A good a venue's broker prices (D-102): its native price, the curve's reference, and the stock it
// is quoted at, the scenario's seeded totes, at least one.
struct Good
{
	std::string itemId;
	Decimal native;
	std::uint64_t target{1};

	// The count of its units a tote holds.
	double unitsPerTote{0.0};
};


struct Venue
{
	// The venue's market's goods in its order, and each one's place in it by its item.
	std::vector<Good> goods;
	std::unordered_map<std::string_view, std::size_t> goodIndex;
};


// A skill whose rank raises a made row's rate, and the rank its region starts at, which the row's rate
// is given for (D-139).
struct Raised
{
	const Content::RankedSkill *pSkill{nullptr};
	int from{0};
};


// A market row a region's employer makes, or its households want, in the item's unit per day: an
// optional good's at its bucket's share of its demand, bought at up to its premium over the native
// price (D-102).
struct Row
{
	std::string venueId;
	std::string itemId;
	double perDay{0.0};
	double premium{0.0};

	// The recipe a made row works, null for one made from the land; what its inputs cost a unit of the
	// item at base prices, raw microcredits; the project that unlocks it, null for one known to all.
	const Content::RecipeDefinition *pRecipe{nullptr};
	std::int64_t inputPrice{0};
	const Content::ProjectDefinition *pUnlock{nullptr};
	std::vector<Raised> raised{};

	// Whether a ruined region's remediation makes more of it (L33).
	bool restored{false};

	// A made row's planned batch (Plan): the rules alone decide it, so it is worked out with them.
	std::optional<World::Batch> planned{};
};


// A region's part in the economy, from its venues' markets.
struct Economy
{
	std::string regionId;

	// Where its households buy and keep their goods: the first venue serving it; empty for none.
	std::string venueId;

	// In (venue, item) order, as its employer's batches are.
	std::vector<Row> made;

	// Its households' optional goods at its venue, in the market's order.
	std::vector<Row> wanted;
};


struct Need
{
	std::string needId;
	double weight{0.0};
	double healthLost{0.0};
	double perThousandPerDay{0.0};

	// Those the scenario trades, in the need's order.
	std::vector<std::string> items;
};


// What the commands and systems run on, worked out once from the content.
struct Rules
{
	World::Identities &identities;

	// The scenario's items, each the count of its units a tote holds.
	std::map<std::string, double, std::less<>> unitsPerTote;
	std::map<std::string, Venue, std::less<>> venues;

	// The venues in the scenario's order.
	std::vector<std::string> venueOrder;

	// The first of them that the scenario opens with, before any its world generated (L90).
	std::size_t authored{0};
	std::uint64_t lifeSteps{0};
	std::uint64_t turnSteps{0};
	std::uint64_t windowSteps{0};

	// How long after it is taken a market's report is published in its system, and how often one is
	// taken; and how many of those published before it are kept, the last for everyone else.
	std::uint64_t reportSteps{0};
	std::size_t olderReports{0};

	int feeBps{0};
	int spreadBps{0};

	// The regions in the scenario's order, and the needs in the tuning's.
	std::vector<Economy> economies;
	std::vector<Need> needs;

	// The project that teaches each rank of each skill in ranks.skills, whose inputs its upkeep is a
	// share of.
	std::map<std::pair<std::string, int>, const Content::ProjectDefinition *, std::less<>> taughtBy;

	// Each scenario item's base price, raw microcredits per its unit.
	std::map<std::string, std::int64_t, std::less<>> basePrices;
	double intervalSeconds{0.0};
	std::uint64_t hourSteps{0};
	std::uint64_t daySteps{0};
	Content::WageTaxTuning wageTax;
	Content::ProductionTuning production;
	Content::ConditionTuning condition;

	// The content, for who may buy a licensed item (MayBuy).
	const Content::ContentSet *pContent{nullptr};
};


constexpr double kLocalBias =
    static_cast<double>(Core::kVenueBiasBps) / static_cast<double>(Core::kWholeBps);

// As many runs of a recipe as a batch plans.
constexpr std::uint64_t kPlannedRuns = std::numeric_limits<std::uint64_t>::max();


std::optional<World::Batch> Planned(const Rules &rules, const Row &row, std::uint64_t runs);


// The row's recipe, which the content set holds it to naming.
void SetRecipe(
    Row &row, const Rules &rules, const Content::TuningDefinition &tuning, const std::string &recipeId)
{
	const auto recipe =
	    std::ranges::find(tuning.recipes, recipeId, &Content::RecipeDefinition::recipeId);
	JETTISON_VERIFY(recipe != tuning.recipes.end());
	row.pRecipe = &*recipe;
	double inputs = 0.0;
	for (const Content::ItemTotes &input : recipe->inputs)
		inputs += static_cast<double>(rules.basePrices.at(input.itemId)) *
		          rules.unitsPerTote.at(input.itemId) * static_cast<double>(input.totes);
	row.inputPrice = std::llround(
	    inputs /
	    (rules.unitsPerTote.at(row.itemId) * static_cast<double>(recipe->outputs.front().totes)));
	const auto unlock =
	    std::ranges::find(tuning.projects, recipeId, &Content::ProjectDefinition::unlocksRecipe);
	if (unlock != tuning.projects.end())
		row.pUnlock = &*unlock;
}


// Defined with the market's lookups below.
const Good *GoodAt(const Rules &rules, const std::string &venueId, const std::string &itemId);


Rules MakeRules(
    const SimWorld &world, World::Identities &identities, const Content::ContentSet &content)
{
	const Content::ScenarioDefinition &scenario = Content::SelectedScenario(content);
	Rules rules(identities);
	rules.pContent = &content;

	std::map<std::string, const Core::ItemNode *, std::less<>> items;
	for (const Content::ItemSelection &selection : scenario.items)
	{
		const Core::ItemNode *pItem = Content::FindItem(content, selection.itemId);
		JETTISON_VERIFY(pItem != nullptr);
		items.emplace(selection.itemId, pItem);
		rules.unitsPerTote.emplace(selection.itemId, Content::UnitsPerTote(*pItem));
		const std::optional<Decimal> base = Core::BasePrice(pItem->basePrice);
		JETTISON_VERIFY(base.has_value());
		rules.basePrices.emplace(selection.itemId, base->Raw());
	}

	for (const Content::RegionDefinition &region : scenario.regions)
	{
		Economy &economy = rules.economies.emplace_back();
		economy.regionId = region.regionId;
		for (const Content::VenueDefinition &venue : scenario.venues)
		{
			const bool serves = std::ranges::find(
			                        venue.regions, region.regionId,
			                        &Content::RegionSelection::regionId) != venue.regions.end();
			if (serves && economy.venueId.empty())
				economy.venueId = venue.venueId;
			for (const Content::MarketEntry &entry : venue.market)
				if (entry.regionId == region.regionId && entry.production > 0.0)
				{
					Row &row = economy.made.emplace_back(venue.venueId, entry.itemId, entry.production);
					if (!entry.recipeId.empty())
						SetRecipe(row, rules, content.tuning, entry.recipeId);
					row.restored =
					    std::ranges::find(
					        content.tuning.remediation.items, entry.itemId,
					        &Content::ItemSelection::itemId) != content.tuning.remediation.items.end();
					for (const Content::RankedSkill &skill : content.tuning.ranks.skills)
						if (std::ranges::find(
						        skill.items, entry.itemId, &Content::ItemSelection::itemId) !=
						    skill.items.end())
						{
							const auto known = std::ranges::find(
							    region.skills, skill.skillId, &Content::SkillRank::skillId);
							row.raised.push_back(
							    {&skill, known == region.skills.end() ? 0 : known->rank});
						}
				}
		}
		std::ranges::sort(
		    economy.made, {}, [](const Row &row) { return std::tie(row.venueId, row.itemId); });
		if (const Content::VenueDefinition *pHome = Content::FindVenue(content, economy.venueId))
			for (const Content::MarketEntry &entry : pHome->market)
				// A need's good is wanted by its need, its row's demand only pricing it.
				if (entry.regionId == region.regionId && entry.demand > 0.0 &&
				    std::ranges::none_of(
				        content.tuning.needs,
				        [&](const Content::NeedDefinition &need)
				        {
					        return std::ranges::find(
					                   need.items, entry.itemId, &Content::ItemSelection::itemId) !=
					               need.items.end();
				        }))
				{
					// A category in no bucket is bought at its native price, all of its demand.
					double premium = 0.0;
					double share = 1.0;
					for (const Content::DemandBucket &bucket : content.tuning.optionalGoods)
						if (std::ranges::find(
						        bucket.categories, items.at(entry.itemId)->categoryId,
						        &Content::CategorySelection::categoryId) != bucket.categories.end())
						{
							premium = bucket.premium;
							share = bucket.demandShare;
						}
					economy.wanted.push_back(
					    {pHome->venueId, entry.itemId, entry.demand * share, premium});
				}
	}
	for (const Content::NeedDefinition &need : content.tuning.needs)
	{
		Need &rule =
		    rules.needs.emplace_back(need.needId, need.weight, need.healthLost, need.perThousandPerDay);
		for (const Content::ItemSelection &item : need.items)
			if (items.contains(item.itemId))
				rule.items.push_back(item.itemId);
	}
	for (const Content::ProjectDefinition &project : content.tuning.projects)
		if (std::ranges::find(
		        content.tuning.ranks.skills, project.teachesSkill, &Content::RankedSkill::skillId) !=
		    content.tuning.ranks.skills.end())
			rules.taughtBy.try_emplace({project.teachesSkill, project.rank}, &project);
	rules.intervalSeconds = content.tuning.economy.intervalSeconds;
	rules.wageTax = content.tuning.economy.wageTax;
	rules.production = content.tuning.production;
	rules.condition = content.tuning.condition;

	// The whole market's scarcity (Core::MarketPrice), then each venue's own making and needing,
	// up to kLocalBias of it either way: a venue that only makes a good prices it lowest, one that only
	// wants it highest, however many venues trade it.
	std::map<std::string, double, std::less<>> supply;
	std::map<std::string, double, std::less<>> demand;
	for (const Content::VenueDefinition &venue : scenario.venues)
		for (const Content::MarketEntry &entry : venue.market)
		{
			supply[entry.itemId] += entry.production;
			demand[entry.itemId] += entry.demand;
		}
	std::map<std::string, double, std::less<>> marketPrices;
	for (const auto &[itemId, base] : rules.basePrices)
		marketPrices.emplace(
		    itemId,
		    Core::MarketPrice(Decimal::FromRaw(base), supply[itemId], demand[itemId]).ToDouble());
	for (const Content::VenueDefinition &venue : scenario.venues)
	{
		Venue &hosted = rules.venues[venue.venueId];
		rules.venueOrder.push_back(venue.venueId);
		if (std::ranges::find(scenario.systems, venue.systemId, &Content::SystemDefinition::systemId) !=
		    scenario.systems.end())
			++rules.authored;
		for (const Content::MarketEntry &entry : venue.market)
		{
			const double own = entry.production + entry.demand;
			const double bias = own > 0.0 ? kLocalBias * (entry.demand - entry.production) / own : 0.0;
			const std::optional<Decimal> local =
			    Decimal::TryFromDouble(marketPrices.at(entry.itemId) * (1.0 + bias));
			JETTISON_VERIFY(local.has_value());
			hosted.goods.push_back(
			    {entry.itemId, *local, std::max<std::uint64_t>(entry.stock, 1),
			     rules.unitsPerTote.at(entry.itemId)});
		}
		for (std::size_t at = 0; at < hosted.goods.size(); ++at)
			hosted.goodIndex.emplace(hosted.goods[at].itemId, at);
	}

	const World::MarketSteps market = World::MarketStepsOf(world.FixedStep(), content.tuning.market);
	const World::Periods periods =
	    World::PeriodsOf(world.FixedStep(), content.tuning.economy.intervalSeconds);
	rules.lifeSteps = market.lifeSteps;
	rules.turnSteps = periods.turnSteps;
	rules.hourSteps = periods.hourSteps;
	rules.daySteps = periods.daySteps;
	rules.windowSteps = market.windowSteps;
	rules.reportSteps = market.reportSteps;
	rules.olderReports = market.olderReports;
	rules.feeBps = content.tuning.market.listingFeeBps;
	rules.spreadBps = content.tuning.brokers.spreadBps;

	// A good priced at nothing where it is wanted (a base price of 0, valid for one no broker quotes)
	// is no household's optional want: nothing sells it at a price to want it at.
	for (Economy &economy : rules.economies)
		std::erase_if(
		    economy.wanted,
		    [&](const Row &row) { return GoodAt(rules, row.venueId, row.itemId) == nullptr; });
	for (Economy &economy : rules.economies)
		for (Row &row : economy.made)
			row.planned = Planned(rules, row, kPlannedRuns);
	return rules;
}


// A world's rules, in its registry's context: made from its content and identities, again as the world
// grows its content (World::Identities::Grow), and shared by its systems, commands, buyers and pricers.
// Not saved: a world just loaded makes them again when next asked, and a different content or
// identities makes them afresh.
struct Compiled
{
	World::FromContent<Rules> rules;
};


// An opened tote, in a hold or a pantry, of an item the world does not trade or holding more than a
// tote of it, or loose goods at a warehouse of a tote or more (World::Loose); none for none.
std::optional<std::string> Overfilled(const Rules &rules, const entt::registry &loaded)
{
	const auto overfilled = [&](const std::vector<World::Opened> &opened) -> std::optional<std::string>
	{
		for (const World::Opened &each : opened)
			if (const auto perTote = rules.unitsPerTote.find(each.itemId);
			    perTote == rules.unitsPerTote.end() || each.quantity > perTote->second)
				return std::format("an opened tote holds more than a tote of '{}'", each.itemId);
		return std::nullopt;
	};
	for (const auto [entity, cargo] : loaded.view<const World::Cargo>().each())
		if (std::optional<std::string> problem = overfilled(cargo.opened))
			return problem;
	for (const auto [entity, pantry] : loaded.view<const World::Pantry>().each())
		if (std::optional<std::string> problem = overfilled(pantry.opened))
			return problem;
	for (const auto [entity, stock] : loaded.view<const World::Stock>().each())
		for (const World::Loose &loose : stock.loose)
			if (const auto perTote = rules.unitsPerTote.find(loose.itemId);
			    perTote == rules.unitsPerTote.end() || loose.quantity >= perTote->second)
				return std::format("a loose good is a tote or more of '{}'", loose.itemId);
	return std::nullopt;
}


// A bought report observed after the step the world was saved at; none for none.
std::optional<std::string> Unobserved(const entt::registry &loaded, std::uint64_t step)
{
	for (const auto [entity, bought] : loaded.view<const World::BoughtReports>().each())
		for (const World::Report &report : bought.reports)
			if (report.observed > step)
				return std::format(
				    "the report bought of '{}' was observed after the saved step", report.venueId);
	return std::nullopt;
}


World::FromContent<Rules> RulesOf(
    SimWorld &world, World::Identities &identities, const Content::ContentSet &content)
{
	auto &context = world.Registry().ctx();
	if (const Compiled *pCompiled = context.find<Compiled>();
	    pCompiled && pCompiled->rules->pContent == &content &&
	    &pCompiled->rules->identities == &identities)
		return pCompiled->rules;
	World::FromContent<Rules> rules{
	    identities, [&world, &identities, &content] { return MakeRules(world, identities, content); }};
	context.insert_or_assign(Compiled{rules});
	return rules;
}


} // namespace


// ─── Money ───
// The market price rules (docs/pricing.md, "From a price to credits"), over totes (D-083, D-087).


std::optional<std::int64_t> Fee(std::int64_t gross, int feeBps)
{
	if (gross <= 0 || feeBps <= 0)
		return 0;
	return Jettison::Math::MulDiv(gross, feeBps, Core::kWholeBps, Jettison::Math::Round::Up);
}


namespace
{
// The significant digits a count of units is read to: every decimal of this many digits survives a
// trip through a double, so an authored quantity, or a whole number of totes of it, reads as authored.
constexpr int kUnitDigits = std::numeric_limits<double>::digits10;

// The decimal places of a raw price.
constexpr int kPriceDigits = 6;

// One past the largest whole count of units 64 bits hold, exactly 2^64.
constexpr double kPastWholeUnits =
    static_cast<double>(std::uint64_t{1} << (std::numeric_limits<std::uint64_t>::digits - 1)) * 2.0;

// The largest power of 10 in 128 bits. A raw price times a count, whole or of 15 digits, is under
// 2^127, so divided by more than this it is under half a credit.
constexpr int kMaxPowerOfTen = 38;


unsigned __int128 PowerOfTen(int exponent)
{
	unsigned __int128 power = 1;
	for (int at = 0; at < exponent; ++at)
		power *= 10;
	return power;
}


// A count of units that is not whole, as Cost reads it: its decimal's 15 significant digits as a whole
// number, and the power of 10 that scales them.
struct UnitDecimal
{
	std::uint64_t digits{0};
	int power{0};
};


UnitDecimal ReadUnits(double units)
{
	// "d.dddddddddddddde+dd", rounded as printf rounds, which every standard library does alike.
	std::array<char, 32> text{};
	const std::to_chars_result written = std::to_chars(
	    text.data(), text.data() + text.size(), units, std::chars_format::scientific, kUnitDigits - 1);
	JETTISON_VERIFY(written.ec == std::errc{});
	UnitDecimal read;
	const char *pAt = text.data();
	for (; *pAt != 'e'; ++pAt)
		if (*pAt != '.')
			read.digits = read.digits * 10 + static_cast<unsigned>(*pAt - '0');
	int exponent = 0;
	JETTISON_VERIFY(std::from_chars(pAt + 2, written.ptr, exponent).ec == std::errc{});
	read.power = (pAt[1] == '-' ? -exponent : exponent) - (kUnitDigits - 1);
	return read;
}


// The reads kept, by a count's bits: printing one was most of Cost's time (7% of a company suite's
// expedition case), and a few counts recur, a tote of each item and a fill's totes of it. A kept read
// is the read itself, so a hit is exact. One table a thread, so no lock and no thread sees another's.
constexpr std::size_t kKeptReads = 1024;

// The 64-bit golden ratio, which spreads a count's bits over the table.
constexpr std::uint64_t kReadMix = 0x9E37'79B9'7F4A'7C15;


UnitDecimal KeptRead(double units)
{
	struct Kept
	{
		std::uint64_t bits{0};
		UnitDecimal read;
		bool held{false};
	};
	thread_local std::array<Kept, kKeptReads> kept{};
	const auto bits = std::bit_cast<std::uint64_t>(units);
	Kept &slot = kept
	    [(bits * kReadMix) >>
	     (std::numeric_limits<std::uint64_t>::digits - std::countr_zero(kKeptReads))];
	if (!slot.held || slot.bits != bits)
		slot = {bits, ReadUnits(units), true};
	return slot.read;
}
} // namespace


// Whole credits for a count of the item's units at a price: the price times the units, rounded up
// or to the nearest, a half up. A whole count is taken as it is and any other read as its decimal to
// 15 significant digits, so the product is exact in 128 bits and rounded once (D-083).
std::optional<std::int64_t> Cost(std::int64_t price, double units, bool roundUp)
{
	if (price < 0 || !std::isfinite(units) || units < 0.0)
		return std::nullopt;

	// The units as a whole count times 10 to a power, then the credits as the product times 10 to it.
	unsigned __int128 product = 0;
	int power = -kPriceDigits;
	if (units == std::floor(units) && units < kPastWholeUnits)
		product = static_cast<std::uint64_t>(units);
	else
	{
		const UnitDecimal read = KeptRead(units);
		product = read.digits;
		power += read.power;
	}
	product *= static_cast<std::uint64_t>(price);
	if (product == 0)
		return 0;

	if (power >= 0)
	{
		for (int at = 0; at < power; ++at)
		{
			if (product > static_cast<unsigned __int128>(Core::kMaxCredits))
				return std::nullopt;
			product *= 10;
		}
		if (product > static_cast<unsigned __int128>(Core::kMaxCredits))
			return std::nullopt;
		return static_cast<std::int64_t>(product);
	}
	if (-power > kMaxPowerOfTen)
		return roundUp ? 1 : 0;

	const unsigned __int128 divisor = PowerOfTen(-power);
	unsigned __int128 whole = product / divisor;
	const unsigned __int128 rest = product % divisor;
	if (roundUp ? rest != 0 : rest >= divisor - rest)
		++whole;
	if (whole > static_cast<unsigned __int128>(Core::kMaxCredits))
		return std::nullopt;
	return static_cast<std::int64_t>(whole);
}


// What a buy order holds in escrow for each tote: a tote's cost at its limit, rounded up, and the fee
// on that. A fill of n totes at a price at or under the limit costs at most n of these, its gross
// rounded to the nearest and its fee rounded up, so the escrow always pays for what is left.
std::optional<std::int64_t> PerTote(std::int64_t limit, double unitsPerTote, int feeBps)
{
	const std::optional<std::int64_t> cost = Cost(limit, unitsPerTote, true);
	const std::optional<std::int64_t> fee = cost ? Fee(*cost, feeBps) : std::nullopt;
	if (!fee || *cost > Core::kMaxCredits - *fee)
		return std::nullopt;
	return *cost + *fee;
}


namespace
{
// Copies of what one unit of work changes, written back together by Commit: everything a command or
// a system decides is planned here, so an expected refusal leaves the world as it was. An account
// or an owner reached twice, by a self-trade or a broker's own venue, is the one copy.
class Ledger
{
  public:
	Ledger(entt::registry &registry, World::Identities &identities)
	    : m_pReads{&registry}, m_pNames{&identities}, m_pRegistry{&registry}, m_pIdentities{&identities}
	{
	}


	// A ledger staged from a registry several threads read at once (SimWorld::ComputeThenApply), which
	// only CommitTo writes back, on the stepping thread.
	Ledger(const entt::registry &registry, const World::Identities &identities)
	    : m_pReads{&registry}, m_pNames{&identities}
	{
	}


	World::Account &Account(Kind kind, const std::string &id)
	{
		const entt::entity entity = m_pNames->Require(kind, id);
		return m_accounts.try_emplace(entity, m_pReads->get<const World::Account>(entity))
		    .first->second;
	}


	// Whether the account holds the credit as well as what it has.
	[[nodiscard]] bool Credit(Kind kind, const std::string &id, std::int64_t amount)
	{
		World::Account &account = Account(kind, id);
		if (amount > Core::kMaxCredits - account.balance)
			return false;
		account.balance += amount;
		return true;
	}


	// The owner's holding of the item at the venue, made empty if it has none. Only the holdings
	// touched are staged, not the owner's whole stock.
	World::Holding &Holding(
	    Kind owner, const std::string &ownerId, const std::string &venueId, const std::string &itemId)
	{
		const entt::entity entity = m_pNames->Require(owner, ownerId);
		auto staged = m_holdings.find(std::tie(entity, venueId, itemId));
		if (staged != m_holdings.end())
			return staged->second;
		const std::vector<World::Holding> &holdings =
		    m_pReads->get<const World::Stock>(entity).holdings;
		const World::Holding *pHeld = World::Find(holdings, venueId, itemId);
		World::Holding held = pHeld ? *pHeld : World::Holding{venueId, itemId, 0, 0};
		return m_holdings.emplace(std::tuple{entity, venueId, itemId}, std::move(held)).first->second;
	}


	World::Order &Order(entt::entity entity)
	{
		return m_orders.try_emplace(entity, m_pReads->get<const World::Order>(entity)).first->second;
	}


	// The order leaves the book; Retire gives back what it holds first.
	void Close(entt::entity entity)
	{
		m_closed.insert(entity);
	}


	void Commit()
	{
		JETTISON_VERIFY(m_pRegistry != nullptr && m_pIdentities != nullptr);
		CommitTo(*m_pRegistry, *m_pIdentities);
	}


	// Writes what was staged to the registry it was staged from.
	void CommitTo(entt::registry &registry, World::Identities &identities)
	{
		JETTISON_VERIFY(&registry == m_pReads && &identities == m_pNames);
		for (const auto &[entity, account] : m_accounts)
			registry.replace<World::Account>(entity, account);

		// Each touched stock with its staged holdings in place, and none left empty.
		std::set<entt::entity> touched;
		for (auto &[key, holding] : m_holdings)
		{
			const entt::entity entity = std::get<0>(key);
			touched.insert(entity);
			std::vector<World::Holding> &holdings = registry.get<World::Stock>(entity).holdings;
			const World::HoldingKey place = World::KeyOf(holding);
			const auto at = std::ranges::lower_bound(holdings, place, {}, World::KeyOf);
			if (at != holdings.end() && World::KeyOf(*at) == place)
				*at = std::move(holding);
			else
				holdings.insert(at, std::move(holding));
		}
		for (const entt::entity entity : touched)
			registry.patch<World::Stock>(
			    entity,
			    [](World::Stock &stock)
			    {
				    std::erase_if(
				        stock.holdings, [](const World::Holding &holding)
				        { return holding.available == 0 && holding.reserved == 0; });
			    });
		for (const auto &[entity, order] : m_orders)
			if (!m_closed.contains(entity))
				registry.replace<World::Order>(entity, order);
		for (const entt::entity entity : m_closed)
			identities.Destroy(registry, entity);
	}

  private:
	const entt::registry *m_pReads;
	const World::Identities *m_pNames;

	// Where Commit writes; none for a ledger staged from a const registry.
	entt::registry *m_pRegistry{nullptr};
	World::Identities *m_pIdentities{nullptr};
	std::map<entt::entity, World::Account> m_accounts;
	std::map<std::tuple<entt::entity, std::string, std::string>, World::Holding, std::less<>>
	    m_holdings;
	std::map<entt::entity, World::Order> m_orders;
	std::set<entt::entity> m_closed;
};


// The order leaves the book, what it still reserves back with its owner: a sell order's totes to
// available, a buy order's escrow to its account. False when the account cannot hold the refund.
[[nodiscard]] bool Retire(Ledger &ledger, entt::entity entity, World::Order &order)
{
	if (order.side == Side::Sell)
	{
		World::Holding &holding =
		    ledger.Holding(order.ownerKind, order.ownerId, order.venueId, order.itemId);
		JETTISON_VERIFY(holding.reserved >= order.remaining);
		holding.reserved -= order.remaining;
		holding.available += order.remaining;
	}
	else if (!ledger.Credit(World::AccountOf(order.ownerKind), order.ownerId, order.escrow))
		return false;
	order.remaining = 0;
	order.escrow = 0;
	ledger.Close(entity);
	return true;
}


bool Crosses(const World::Order &taker, const World::Order &maker)
{
	return taker.side == Side::Buy ? maker.limit <= taker.limit : maker.limit >= taker.limit;
}


// A matching pass's fills in the venue's Sales: the totes of them companies bought and sold as cargo in
// the step's entry for the item, and the last one's price as the item's last sale. What is older than
// any window still to be reported drops.
void Record(
    entt::registry &registry, const Rules &rules, const std::string &venueId, const std::string &itemId,
    std::uint64_t step, std::uint64_t bought, std::uint64_t sold, std::int64_t price)
{
	const entt::entity market = rules.identities.Require(Kind::Market, venueId);
	World::Sales &sales = registry.get<World::Sales>(market);

	// No report yet to be observed, at this step or after it, has a window reaching back so far.
	std::erase_if(
	    sales.recent, [&](const World::Sold &recent)
	    { return recent.step + World::kDayWindows * rules.windowSteps < step; });
	if (bought > 0 || sold > 0)
	{
		auto at = std::ranges::lower_bound(
		    sales.recent, std::tie(step, itemId), std::less<>{},
		    [](const World::Sold &recent) { return std::tie(recent.step, recent.itemId); });
		if (at == sales.recent.end() || at->step != step || at->itemId != itemId)
			at = sales.recent.insert(at, {step, itemId});
		at->bought += bought;
		at->sold += sold;
	}
	const auto last = std::ranges::lower_bound(sales.last, itemId, {}, &World::LastSale::itemId);
	if (last != sales.last.end() && last->itemId == itemId)
		*last = {itemId, step, price};
	else
		sales.last.insert(last, {itemId, step, price});
}


// What an order's remainder does once it has matched: it rests on the book, or goes back to its owner
// at once, its fills an economy's or a ship's stores, which are not cargo in the market's sales.
enum class Remainder
{
	Rests,
	Returned,
	Stores,
};


// What a post did, and the totes it filled.
struct Posted
{
	Result result{Result::Succeeded};
	std::uint64_t filled{0};
};


// Whether a resting order can still be taken at the step: one at its expiry step rests until that
// step's sweep, and fills nothing.
bool Live(const World::Order &order, std::uint64_t step)
{
	return order.expiresStep == 0 || step < order.expiresStep;
}


// The order reserved, then matched against the book, the whole planned in one ledger and written only
// when every check holds; what is left rests under a new ID, or, for one that does not rest, its
// escrow or its totes go back in the same ledger, so a full side of the book refuses only a remainder
// that would rest.
Posted Post(
    SimWorld &world, const Rules &rules, World::Order order, Remainder remainder = Remainder::Rests)
{
	ZoneScopedN("Manifest.Trade.Post");
	const bool rests = remainder == Remainder::Rests;
	const bool stores = remainder == Remainder::Stores;
	entt::registry &registry = world.Registry();
	const std::uint64_t step = world.Clock().Step();
	const double unitsPerTote = rules.unitsPerTote.at(order.itemId);
	order.remaining = order.totes;
	order.feeBps = rules.feeBps;
	order.escrow = 0;
	order.expiresStep = rules.lifeSteps == 0 || order.consigned ? 0 : step + rules.lifeSteps;

	// A licensed item only the venue sells, and only to a company its operator licenses.
	if (order.ownerKind == Kind::Company &&
	    (order.side == Side::Sell ? Licensed(*rules.pContent, order.itemId)
	                              : !MayBuy(
	                                    registry, rules.identities, *rules.pContent, order.ownerId,
	                                    order.venueId, order.itemId)))
		return {Result::NotAuthorised};
	Ledger ledger{registry, rules.identities};

	if (order.side == Side::Sell)
	{
		World::Holding &holding =
		    ledger.Holding(order.ownerKind, order.ownerId, order.venueId, order.itemId);
		if (holding.available < order.totes)
			return {Result::InsufficientStock};
		holding.available -= order.totes;
		holding.reserved += order.totes;
	}
	else
	{
		const std::optional<std::int64_t> perTote = PerTote(order.limit, unitsPerTote, order.feeBps);
		if (!perTote || order.totes > static_cast<std::uint64_t>(
		                                  Core::kMaxCredits / std::max<std::int64_t>(*perTote, 1)))
			return {Result::InvalidPrice};
		const std::int64_t reservation = *perTote * static_cast<std::int64_t>(order.totes);
		World::Account &account = ledger.Account(World::AccountOf(order.ownerKind), order.ownerId);
		if (account.balance < reservation)
			return {Result::InsufficientFunds};
		account.balance -= reservation;
		order.escrow = reservation;
	}

	// One pass of its market's orders: the makers it crosses, and the owner's resting buys there.
	std::vector<std::pair<entt::entity, const World::Order *>> makers;
	std::size_t restingHere = 0;
	std::uint64_t buying = 0;
	for (const entt::entity entity : World::Listing(registry, order.venueId, order.itemId))
	{
		const auto &resting = registry.get<const World::Order>(entity);
		if (resting.side == order.side)
		{
			++restingHere;
			if (resting.side == Side::Buy && resting.ownerKind == order.ownerKind &&
			    resting.ownerId == order.ownerId)
				buying += resting.remaining;
		}
		else if (Live(resting, step) && Crosses(order, resting))
			makers.emplace_back(entity, &resting);
	}
	if (order.side == Side::Buy)
	{
		// Room for everything it and the owner's resting buys there may still fill.
		const World::Holding &holding =
		    ledger.Holding(order.ownerKind, order.ownerId, order.venueId, order.itemId);
		const std::uint64_t held = holding.available + holding.reserved + buying;
		if (held > Core::kMaxWarehouseTotes || order.totes > Core::kMaxWarehouseTotes - held)
			return {Result::CapacityExceeded};
	}

	// The makers it crosses, best price first, then in time priority; an expired one no longer trades.
	std::ranges::sort(
	    makers,
	    [buying = order.side == Side::Buy](const auto &left, const auto &right)
	    {
		    const World::Order &a = *left.second;
		    const World::Order &b = *right.second;
		    if (a.limit != b.limit)
			    return buying ? a.limit < b.limit : a.limit > b.limit;
		    return a.sequence < b.sequence;
	    });

	std::size_t fills = 0;
	std::int64_t lastPrice = 0;

	// What companies bought and sold as cargo, a ship's stores aside.
	std::uint64_t companiesBought = 0;
	std::uint64_t companiesSold = 0;

	// Each company's buy filled, by its ID, at its fill's price, in fill order.
	std::vector<std::pair<std::string, std::int64_t>> paid;

	// Each company's fill for the activity log, raised once the ledger is committed.
	std::vector<World::Activity> activities;
	for (const auto &[entity, resting] : makers)
	{
		if (order.remaining == 0 || fills == kMaxFills)
			break;
		World::Order &maker = ledger.Order(entity);
		World::Order &buy = order.side == Side::Buy ? order : maker;
		World::Order &sell = order.side == Side::Buy ? maker : order;
		const std::uint64_t totes = std::min(order.remaining, maker.remaining);
		const std::optional<std::int64_t> gross =
		    Cost(maker.limit, unitsPerTote * static_cast<double>(totes), false);
		const std::optional<std::int64_t> buyerFee = gross ? Fee(*gross, buy.feeBps) : std::nullopt;
		const std::optional<std::int64_t> sellerFee = gross ? Fee(*gross, sell.feeBps) : std::nullopt;

		// The units of a whole fill are a double product of the totes, which can round up past what its
		// totes reserved: refused, the ledger not yet committed.
		if (!buyerFee || !sellerFee || *gross > buy.escrow || *buyerFee > buy.escrow - *gross)
			return {Result::InvalidPrice};
		buy.escrow -= *gross + *buyerFee;
		if (!ledger.Credit(World::AccountOf(sell.ownerKind), sell.ownerId, *gross - *sellerFee) ||
		    !ledger.Credit(Kind::VenueAccount, order.venueId, *buyerFee) ||
		    !ledger.Credit(Kind::VenueAccount, order.venueId, *sellerFee))
			return {Result::InvalidQuantity};
		World::Holding &sold =
		    ledger.Holding(sell.ownerKind, sell.ownerId, order.venueId, order.itemId);
		JETTISON_VERIFY(sold.reserved >= totes);
		sold.reserved -= totes;
		World::Holding &bought =
		    ledger.Holding(buy.ownerKind, buy.ownerId, order.venueId, order.itemId);
		if (bought.available + bought.reserved > Core::kMaxWarehouseTotes - totes)
			return {Result::CapacityExceeded};
		bought.available += totes;
		buy.remaining -= totes;
		sell.remaining -= totes;
		if (maker.remaining == 0 && !Retire(ledger, entity, maker))
			return {Result::InvalidQuantity};
		++fills;
		lastPrice = maker.limit;
		companiesBought += !stores && buy.ownerKind == Kind::Company ? totes : 0;
		companiesSold += sell.ownerKind == Kind::Company ? totes : 0;
		if (buy.ownerKind == Kind::Company)
		{
			paid.emplace_back(buy.ownerId, maker.limit);
			activities.push_back(
			    {.what = stores ? "stores" : "buy",
			     .companyId = buy.ownerId,
			     .placeId = order.venueId,
			     .itemId = order.itemId,
			     .totes = totes,
			     .credits = -(*gross + *buyerFee)});
		}
		if (sell.ownerKind == Kind::Company)
			activities.push_back(
			    {.what = "sell",
			     .companyId = sell.ownerId,
			     .placeId = order.venueId,
			     .itemId = order.itemId,
			     .totes = totes,
			     .credits = *gross - *sellerFee});
	}

	const std::uint64_t filled = order.totes - order.remaining;
	if (order.remaining == 0 || !rests)
	{
		if (order.side == Side::Sell)
		{
			World::Holding &holding =
			    ledger.Holding(order.ownerKind, order.ownerId, order.venueId, order.itemId);
			holding.reserved -= order.remaining;
			holding.available += order.remaining;
		}
		else if (!ledger.Credit(World::AccountOf(order.ownerKind), order.ownerId, order.escrow))
			return {Result::InvalidQuantity};
		order.escrow = 0;
	}
	else if (restingHere >= kMaxRestingOrders)
		return {Result::BookFull};

	ledger.Commit();
	for (World::Activity &activity : activities)
		world.Events().Emit(std::move(activity));
	if (fills > 0)
		Record(
		    registry, rules, order.venueId, order.itemId, step, companiesBought, companiesSold,
		    lastPrice);
	for (const auto &[companyId, price] : paid)
	{
		const entt::entity company = rules.identities.Require(Kind::Company, companyId);
		std::vector<World::PaidPrice> &prices = registry.get_or_emplace<World::Paid>(company).prices;
		const auto at = std::ranges::lower_bound(prices, order.itemId, {}, &World::PaidPrice::itemId);
		if (at != prices.end() && at->itemId == order.itemId)
			at->price = price;
		else
			prices.insert(at, {order.itemId, price});
	}
	if (order.remaining > 0 && rests)
	{
		// No refusal can give back what the commit wrote.
		std::string id = rules.identities.MustIssue(Kind::Order);
		order.sequence = rules.identities.LastIssued(Kind::Order);
		const entt::entity created = rules.identities.MustCreate(registry, Kind::Order, std::move(id));
		registry.emplace<World::Order>(created, std::move(order));
	}
	return {Result::Succeeded, filled};
}


// Of a market's orders, the resting ones an order on the side would cross, best price first and then
// oldest, as Post takes them, those whose expiry has come left out: at most kMaxFills, what one pass
// settles.
std::vector<const World::Order *> Crossed(
    const entt::registry &registry, std::span<const entt::entity> listing, Side taker,
    std::uint64_t step)
{
	std::vector<const World::Order *> makers;
	for (const entt::entity entity : listing)
		if (const auto &resting = registry.get<const World::Order>(entity);
		    resting.side != taker && Live(resting, step))
			makers.push_back(&resting);
	std::ranges::sort(
	    makers,
	    [buying = taker == Side::Buy](const World::Order *pLeft, const World::Order *pRight)
	    {
		    if (pLeft->limit != pRight->limit)
			    return buying ? pLeft->limit < pRight->limit : pLeft->limit > pRight->limit;
		    return pLeft->sequence < pRight->sequence;
	    });
	makers.resize(std::min(makers.size(), kMaxFills));
	return makers;
}


// The same of the item's market at the venue.
std::vector<const World::Order *> Makers(
    entt::registry &registry, const std::string &venueId, const std::string &itemId, Side taker,
    std::uint64_t step)
{
	return Crossed(registry, World::Listing(registry, venueId, itemId), taker, step);
}


// The same of a world only read, whose Books a world just loaded has yet to list.
std::vector<const World::Order *> Makers(
    const entt::registry &registry, const std::string &venueId, const std::string &itemId, Side taker,
    std::uint64_t step)
{
	if (registry.ctx().find<World::Books>() != nullptr)
		return Crossed(registry, World::Listing(registry, venueId, itemId), taker, step);
	std::vector<entt::entity> listing;
	for (const auto [entity, order] : registry.view<const World::Order>().each())
		if (order.venueId == venueId && order.itemId == itemId)
			listing.push_back(entity);
	return Crossed(registry, listing, taker, step);
}


// What taking the makers in turn settles, up to the totes and no further than the worst limit, in whole
// credits as Post settles it: the totes filled, what the taker pays with its fee for a buy or is paid
// less it for a sell, and the last limit taken. A fill the ledger cannot hold ends it.
struct Walked
{
	std::uint64_t totes{0};
	std::int64_t credits{0};
	std::int64_t limit{0};
};


Walked Walk(
    std::span<const World::Order *const> makers, Side taker, std::int64_t worst, std::uint64_t totes,
    double unitsPerTote, int feeBps)
{
	Walked walked;
	for (const World::Order *pMaker : makers)
	{
		if (walked.totes == totes ||
		    (taker == Side::Buy ? pMaker->limit > worst : pMaker->limit < worst))
			break;
		const std::uint64_t taken = std::min(totes - walked.totes, pMaker->remaining);
		const std::optional<std::int64_t> gross =
		    Cost(pMaker->limit, unitsPerTote * static_cast<double>(taken), false);
		const std::optional<std::int64_t> fee = gross ? Fee(*gross, feeBps) : std::nullopt;
		if (!fee)
			break;
		const std::int64_t credits = taker == Side::Buy ? *gross + *fee : *gross - *fee;
		if (credits > Core::kMaxCredits - walked.credits)
			break;
		walked = {walked.totes + taken, walked.credits + credits, pMaker->limit};
	}
	return walked;
}


// What a buy now takes at the asks (Makers) within the budget (Buyer): as many of the totes as they
// offer, at the least limit that takes them, with what they come to; none for nothing it can take.
Walked Affordable(
    std::span<const World::Order *const> asks, const Rules &rules, const std::string &venueId,
    const std::string &itemId, std::uint64_t totes, std::int64_t budget)
{
	const auto perUnits = rules.unitsPerTote.find(itemId);
	if (!rules.venues.contains(venueId) || perUnits == rules.unitsPerTote.end() || totes == 0 ||
	    budget <= 0)
		return {};

	// The most totes a limit at one of them reserves within the budget, the asks up to it offer and
	// one pass fills.
	std::uint64_t best = 0;
	std::uint64_t offered = 0;
	std::int64_t limit = 0;
	for (const World::Order *ask : asks)
	{
		offered += ask->remaining;
		const std::optional<std::int64_t> perTote = PerTote(ask->limit, perUnits->second, rules.feeBps);
		if (!perTote)
			break;
		const std::uint64_t affordable =
		    static_cast<std::uint64_t>(budget / std::max<std::int64_t>(*perTote, 1));
		if (const std::uint64_t most = std::min({offered, affordable, totes}); most > best)
		{
			best = most;
			limit = ask->limit;
		}
	}
	return Walk(asks, Side::Buy, limit, best, perUnits->second, rules.feeBps);
}


std::uint64_t BoughtNow(
    SimWorld &world, const Rules &rules, const std::string &companyId, const std::string &venueId,
    const std::string &itemId, std::uint64_t totes, std::int64_t budget, bool all)
{
	const Walked taken = Affordable(
	    Makers(world.Registry(), venueId, itemId, Side::Buy, world.Clock().Step()), rules, venueId,
	    itemId, totes, budget);
	if (taken.totes == 0 || (all && taken.totes < totes))
		return 0;
	World::Order order;
	order.ownerKind = Kind::Company;
	order.ownerId = companyId;
	order.venueId = venueId;
	order.itemId = itemId;
	order.side = Side::Buy;
	order.limit = taken.limit;
	order.totes = taken.totes;
	const Posted posted = Post(world, rules, std::move(order), Remainder::Stores);
	return posted.result == Result::Succeeded ? posted.filled : 0;
}


// The company the actor's principal directs: empty for none.
std::string CompanyOf(const entt::registry &registry, const Actor &actor)
{
	for (const auto [entity, identity, company] :
	     registry.view<const World::Identity, const World::Company>().each())
		if (company.principalId == actor.id)
			return identity.id;
	return {};
}


// The litres the venue's warehouse stores as consignments, all and the company's.
struct Consigned
{
	std::uint64_t market{0};
	std::uint64_t company{0};
};


std::uint64_t LitresPerTote(const Rules &rules, const std::string &itemId)
{
	const Core::ItemNode *pItem = Content::FindItem(*rules.pContent, itemId);
	return pItem ? Content::LitresPerTote(*pItem) : Core::kLitresPerTote;
}


// The litres totes of the item fill, or its cases; the most there are for a count past them.
std::uint64_t Litres(const Rules &rules, const std::string &itemId, std::uint64_t totes)
{
	const std::uint64_t each = LitresPerTote(rules, itemId);
	constexpr std::uint64_t kMost = std::numeric_limits<std::uint64_t>::max();
	return totes > kMost / each ? kMost : totes * each;
}


Consigned ConsignedAt(
    const entt::registry &registry, const Rules &rules, const std::string &venueId,
    const std::string &companyId)
{
	Consigned listed;
	for (const auto [entity, order] : registry.view<const World::Order>().each())
		if (order.consigned && order.venueId == venueId)
		{
			const std::uint64_t litres = Litres(rules, order.itemId, order.remaining);
			listed.market += litres;
			if (order.ownerId == companyId)
				listed.company += litres;
		}

	// A warehouse receipt's totes are stored as a listing's are (D-191), its holder's share.
	for (const auto [entity, warrant] : registry.view<const World::Warrant>().each())
		if (warrant.venueId == venueId)
		{
			const std::uint64_t litres = Litres(rules, warrant.itemId, warrant.totes);
			listed.market += litres;
			if (warrant.holderId == companyId)
				listed.company += litres;
		}
	return listed;
}


// The most litres of consignments the venue's warehouse stores, in all and for one company:
// market.consignmentMarketTotes and market.consignmentCompanyTotes, and each again for every tier of
// warehousing its station has (D-206).
Consigned MostConsigned(const entt::registry &registry, const Rules &rules, const std::string &venueId)
{
	const Content::MarketTuning &tuning = rules.pContent->tuning.market;
	const auto *pUpgrades =
	    registry.try_get<const World::Systems>(rules.identities.Require(Kind::Market, venueId));
	const std::uint64_t litres =
	    Core::kLitresPerTote *
	    (1 + static_cast<std::uint64_t>(
	             pUpgrades ? World::Added(
	                             *rules.pContent, pUpgrades->fitted, Core::EffectStat::YardWarehouses)
	                       : 0.0));
	return {tuning.consignmentMarketTotes * litres, tuning.consignmentCompanyTotes * litres};
}


// Whether the venue's warehouse stores so many litres more within MostConsigned, in all and as the
// company's share.
bool WithinShare(
    const entt::registry &registry, const Rules &rules, const std::string &venueId,
    const std::string &companyId, std::uint64_t litres)
{
	const auto [market, company] = MostConsigned(registry, rules, venueId);
	const Consigned listed = ConsignedAt(registry, rules, venueId, companyId);
	return listed.market <= market && litres <= market - listed.market && listed.company <= company &&
	       litres <= company - listed.company;
}


Result Placed(
    SimWorld &world, const Rules &rules, const Command::Requests &requests, const Actor &actor,
    const Place &place, bool consigned = false)
{
	std::string company = CompanyOf(world.Registry(), actor);
	if (company.empty())
		return Result::NotAuthorised;
	// The venue's market rows are the pairs it trades, and the only ones its reports show.
	const auto venue = rules.venues.find(place.venueId);
	if (venue == rules.venues.end() || !venue->second.goodIndex.contains(place.itemId))
		return Result::UnknownTarget;
	if (place.totes == 0 || place.totes > Core::kMaxWarehouseTotes)
		return Result::InvalidQuantity;
	if (place.limit <= 0)
		return Result::InvalidPrice;
	World::Order order;
	order.ownerKind = Kind::Company;
	order.ownerId = std::move(company);
	order.venueId = place.venueId;
	order.itemId = place.itemId;
	order.side = place.side;
	order.limit = place.limit;
	order.totes = place.totes;
	order.request = requests.Running();
	order.consigned = consigned;
	if (consigned && !WithinShare(
	                     world.Registry(), rules, place.venueId, order.ownerId,
	                     Litres(rules, place.itemId, place.totes)))
		return Result::CapacityExceeded;
	return Post(world, rules, std::move(order)).result;
}


// BuyReport, from the principal's company, checked before it writes.
Result ReportBought(SimWorld &world, const Rules &rules, const Actor &actor, const BuyReport &buy)
{
	entt::registry &registry = world.Registry();
	const std::string company = CompanyOf(registry, actor);
	if (company.empty() || company != buy.companyId)
		return Result::NotAuthorised;
	const Content::VenueDefinition *pVenue = Content::FindVenue(*rules.pContent, buy.venueId);
	if (!pVenue)
		return Result::UnknownTarget;

	// A docked ship reads the market live already.
	for (const auto [entity, ship] : registry.view<const World::Ship>().each())
		if (ship.companyId == company && ship.dockedAt == buy.venueId)
			return Result::AlreadyThere;
	const std::int64_t price = rules.pContent->tuning.market.reportPrice;
	Ledger ledger{registry, rules.identities};
	World::Account &account = ledger.Account(Kind::CompanyAccount, company);
	if (account.balance < price)
		return Result::InsufficientFunds;
	account.balance -= price;
	if (!ledger.Credit(Kind::VenueAccount, buy.venueId, price))
		return Result::InvalidQuantity;
	ledger.Commit();

	World::Report report =
	    Capture(registry, rules.identities, *pVenue, world.Clock().Step(), rules.windowSteps);
	report.source = World::Source::Bought;
	auto &bought =
	    registry.get_or_emplace<World::BoughtReports>(rules.identities.Require(Kind::Company, company))
	        .reports;
	const auto at = std::ranges::lower_bound(bought, buy.venueId, {}, &World::Report::venueId);
	if (at != bought.end() && at->venueId == buy.venueId)
		*at = std::move(report);
	else
		bought.insert(at, std::move(report));
	if (price > 0)
		world.Events().Emit(
		    World::Activity{
		        .what = "report", .companyId = company, .placeId = buy.venueId, .credits = -price});
	return Result::Succeeded;
}


Result Cancelled(SimWorld &world, const Rules &rules, const Actor &actor, const Cancel &cancel)
{
	entt::registry &registry = world.Registry();
	const entt::entity entity = rules.identities.Find(Kind::Order, cancel.orderId);
	if (entity == entt::null)
		return Result::UnknownTarget;
	const World::Order &order = registry.get<const World::Order>(entity);
	if (order.ownerKind != Kind::Company || order.ownerId != CompanyOf(registry, actor))
		return Result::NotAuthorised;
	Ledger ledger{registry, rules.identities};
	if (!Retire(ledger, entity, ledger.Order(entity)))
		return Result::InvalidQuantity;
	ledger.Commit();
	return Result::Succeeded;
}


// ─── Warehouse receipts (L19, D-191) ───

Result WarrantIssued(SimWorld &world, const Rules &rules, const Actor &actor, const IssueWarrant &issue)
{
	entt::registry &registry = world.Registry();
	const std::string company = CompanyOf(registry, actor);
	if (company.empty())
		return Result::NotAuthorised;
	const auto venue = rules.venues.find(issue.venueId);
	if (venue == rules.venues.end() || !venue->second.goodIndex.contains(issue.itemId))
		return Result::UnknownTarget;
	if (Licensed(*rules.pContent, issue.itemId))
		return Result::NotAuthorised;
	if (issue.totes == 0 || issue.totes > Core::kMaxWarehouseTotes)
		return Result::InvalidQuantity;
	Ledger ledger{registry, rules.identities};
	World::Holding &holding = ledger.Holding(Kind::Company, company, issue.venueId, issue.itemId);
	if (holding.available < issue.totes)
		return Result::InsufficientStock;
	if (!WithinShare(registry, rules, issue.venueId, company, Litres(rules, issue.itemId, issue.totes)))
		return Result::CapacityExceeded;
	holding.available -= issue.totes;
	ledger.Commit();
	const std::string id = rules.identities.MustIssue(Kind::Warrant);
	registry.emplace<World::Warrant>(
	    rules.identities.MustCreate(registry, Kind::Warrant, id), company, issue.venueId, issue.itemId,
	    issue.totes);
	return Result::Succeeded;
}


// The receipt by ID, none for one the world does not have.
World::Warrant *FindWarrant(entt::registry &registry, const Rules &rules, const std::string &warrantId)
{
	const entt::entity entity = rules.identities.Find(Kind::Warrant, warrantId);
	return entity == entt::null ? nullptr : &registry.get<World::Warrant>(entity);
}


Result WarrantOffered(
    SimWorld &world, const Rules &rules, const Actor &actor, const OfferWarrant &offer)
{
	entt::registry &registry = world.Registry();
	World::Warrant *pWarrant = FindWarrant(registry, rules, offer.warrantId);
	if (!pWarrant)
		return Result::UnknownTarget;
	if (pWarrant->holderId != CompanyOf(registry, actor))
		return Result::NotAuthorised;
	if (!pWarrant->loanId.empty())
		return Result::Closed;
	if (offer.price < 0 || offer.price > Core::kMaxCredits)
		return Result::InvalidPrice;
	pWarrant->price = offer.price;
	return Result::Succeeded;
}


// The listing fee each side of a sale at the price pays, none where it passes the price or, with it, an
// account.
std::optional<std::int64_t> SaleFee(const Rules &rules, std::int64_t price)
{
	const std::optional<std::int64_t> fee = Fee(price, rules.feeBps);
	return fee && *fee <= price && price <= Core::kMaxCredits - *fee ? fee : std::nullopt;
}


Result WarrantBought(SimWorld &world, const Rules &rules, const Actor &actor, const BuyWarrant &buy)
{
	entt::registry &registry = world.Registry();
	World::Warrant *pWarrant = FindWarrant(registry, rules, buy.warrantId);
	if (!pWarrant)
		return Result::UnknownTarget;
	World::Warrant &warrant = *pWarrant;
	const std::string buyer = CompanyOf(registry, actor);
	if (buyer.empty() || buyer == warrant.holderId)
		return Result::NotAuthorised;
	if (warrant.price == 0 || warrant.price != buy.price || warrant.totes != buy.totes)
		return Result::InvalidPrice;
	const std::optional<std::int64_t> fee = SaleFee(rules, warrant.price);
	if (!fee)
		return Result::InvalidPrice;
	Ledger ledger{registry, rules.identities};
	World::Account &account = ledger.Account(Kind::CompanyAccount, buyer);
	if (account.balance < warrant.price + *fee)
		return Result::InsufficientFunds;
	account.balance -= warrant.price + *fee;
	if (!ledger.Credit(Kind::CompanyAccount, warrant.holderId, warrant.price - *fee) ||
	    !ledger.Credit(Kind::VenueAccount, warrant.venueId, *fee) ||
	    !ledger.Credit(Kind::VenueAccount, warrant.venueId, *fee))
		return Result::InvalidQuantity;
	const std::uint64_t share = MostConsigned(registry, rules, warrant.venueId).company;
	const std::uint64_t held = ConsignedAt(registry, rules, warrant.venueId, buyer).company;
	if (held > share || Litres(rules, warrant.itemId, warrant.totes) > share - held)
		return Result::CapacityExceeded;
	ledger.Commit();
	for (const auto &[company, credits] :
	     {std::pair{buyer, -warrant.price - *fee}, std::pair{warrant.holderId, warrant.price - *fee}})
		world.Events().Emit(
		    World::Activity{
		        .what = "receipt",
		        .companyId = company,
		        .placeId = warrant.venueId,
		        .itemId = warrant.itemId,
		        .totes = warrant.totes,
		        .credits = credits});
	warrant.holderId = buyer;
	warrant.price = 0;
	return Result::Succeeded;
}


Result WarrantCollected(
    SimWorld &world, const Rules &rules, const Actor &actor, const CollectWarrant &collect)
{
	entt::registry &registry = world.Registry();
	World::Warrant *pWarrant = FindWarrant(registry, rules, collect.warrantId);
	if (!pWarrant)
		return Result::UnknownTarget;
	World::Warrant &warrant = *pWarrant;
	if (warrant.holderId != CompanyOf(registry, actor))
		return Result::NotAuthorised;
	if (!warrant.loanId.empty())
		return Result::Closed;
	if (collect.totes == 0 || collect.totes > warrant.totes)
		return Result::InvalidQuantity;
	Ledger ledger{registry, rules.identities};
	World::Holding &holding =
	    ledger.Holding(Kind::Company, warrant.holderId, warrant.venueId, warrant.itemId);
	if (holding.available + holding.reserved > Core::kMaxWarehouseTotes - collect.totes)
		return Result::CapacityExceeded;
	holding.available += collect.totes;
	ledger.Commit();
	warrant.totes -= collect.totes;
	warrant.price = 0;
	if (warrant.totes == 0)
		rules.identities.Destroy(registry, rules.identities.Require(Kind::Warrant, collect.warrantId));
	return Result::Succeeded;
}


// ─── Forward contracts (L21, D-192) ───

// The contract by ID, none for one the world does not have.
World::Forward *FindForward(entt::registry &registry, const Rules &rules, const std::string &forwardId)
{
	const entt::entity entity = rules.identities.Find(Kind::Forward, forwardId);
	return entity == entt::null ? nullptr : &registry.get<World::Forward>(entity);
}


bool Accepted(const World::Forward &forward)
{
	return !forward.sellerId.empty() && !forward.buyerId.empty();
}


// Whether the company is a side of as many contracts as it may be, offered or accepted, which bounds
// what a save and a view of them hold.
bool AtForwardLimit(const entt::registry &registry, const Rules &rules, const std::string &companyId)
{
	std::uint32_t held = 0;
	for (const auto [entity, forward] : registry.view<const World::Forward>().each())
		held += forward.sellerId == companyId || forward.buyerId == companyId ? 1 : 0;
	return held >= rules.pContent->tuning.procurement.maxOpenTenders;
}


// Logs what the contract moved in the company's account: its margins, or its price.
void LogForward(
    SimWorld &world, std::string_view what, const std::string &companyId, const World::Forward &forward,
    std::int64_t credits)
{
	world.Events().Emit(
	    World::Activity{
	        .what = what,
	        .companyId = companyId,
	        .placeId = forward.venueId,
	        .itemId = forward.itemId,
	        .totes = forward.totes,
	        .credits = credits});
}


constexpr std::string_view kMarginActivity = "forward-margin";


// The contract and its margins' account gone, once the ledger that paid the margins out is committed.
void EndForward(entt::registry &registry, const Rules &rules, const std::string &forwardId)
{
	rules.identities.Destroy(registry, rules.identities.Require(Kind::BondAccount, forwardId));
	rules.identities.Destroy(registry, rules.identities.Require(Kind::Forward, forwardId));
}


Result ForwardOffered(
    SimWorld &world, const Rules &rules, const Actor &actor, const OfferForward &offer)
{
	entt::registry &registry = world.Registry();
	const std::string company = CompanyOf(registry, actor);
	if (company.empty())
		return Result::NotAuthorised;
	const auto venue = rules.venues.find(offer.venueId);
	if (venue == rules.venues.end() || !venue->second.goodIndex.contains(offer.itemId))
		return Result::UnknownTarget;
	const entt::entity broker = rules.identities.Find(Kind::Broker, offer.venueId);
	if (broker == entt::null || registry.get<const World::Broker>(broker).operatorId.empty())
		return Result::WrongVenue;
	if (Licensed(*rules.pContent, offer.itemId))
		return Result::NotAuthorised;
	const Content::MarketTuning &tuning = rules.pContent->tuning.market;
	if (offer.totes == 0 ||
	    Litres(rules, offer.itemId, offer.totes) >
	        MostConsigned(registry, rules, offer.venueId).company ||
	    offer.days == 0 || offer.days > tuning.forwardMostDays)
		return Result::InvalidQuantity;
	if (offer.price < 1 || !SaleFee(rules, offer.price))
		return Result::InvalidPrice;
	if (AtForwardLimit(registry, rules, company))
		return Result::LimitReached;
	const std::int64_t margin =
	    Jettison::Math::MulDiv(
	        offer.price, tuning.forwardMarginBps, Core::kWholeBps, Jettison::Math::Round::Up)
	        .value();
	Ledger ledger{registry, rules.identities};
	World::Account &account = ledger.Account(Kind::CompanyAccount, company);
	if (account.balance < margin)
		return Result::InsufficientFunds;
	account.balance -= margin;
	ledger.Commit();
	const std::string id = rules.identities.MustIssue(Kind::Forward);
	const World::Forward &forward = registry.emplace<World::Forward>(
	    rules.identities.MustCreate(registry, Kind::Forward, id), offer.sell ? company : std::string{},
	    offer.sell ? std::string{} : company, offer.venueId, offer.itemId, offer.totes, offer.price,
	    margin,
	    World::LastStepOf(world.Clock().Step(), rules.daySteps) + (offer.days * rules.daySteps));
	registry.emplace<World::Account>(
	    rules.identities.MustCreate(registry, Kind::BondAccount, id), margin);
	LogForward(world, kMarginActivity, company, forward, -margin);
	return Result::Succeeded;
}


Result ForwardAccepted(
    SimWorld &world, const Rules &rules, const Actor &actor, const AcceptForward &accept)
{
	entt::registry &registry = world.Registry();
	World::Forward *pForward = FindForward(registry, rules, accept.forwardId);
	if (!pForward)
		return Result::UnknownTarget;
	World::Forward &forward = *pForward;
	const std::string company = CompanyOf(registry, actor);
	if (company.empty() || company == forward.sellerId || company == forward.buyerId)
		return Result::NotAuthorised;
	if (Accepted(forward))
		return Result::Closed;
	if (forward.totes != accept.totes || forward.price != accept.price ||
	    forward.dueStep != accept.dueStep)
		return Result::InvalidPrice;
	if (AtForwardLimit(registry, rules, company))
		return Result::LimitReached;
	Ledger ledger{registry, rules.identities};
	World::Account &account = ledger.Account(Kind::CompanyAccount, company);
	if (account.balance < forward.margin)
		return Result::InsufficientFunds;
	account.balance -= forward.margin;
	if (!ledger.Credit(Kind::BondAccount, accept.forwardId, forward.margin))
		return Result::InvalidPrice;
	ledger.Commit();
	(forward.sellerId.empty() ? forward.sellerId : forward.buyerId) = company;
	LogForward(world, kMarginActivity, company, forward, -forward.margin);
	return Result::Succeeded;
}


Result ForwardWithdrawn(
    SimWorld &world, const Rules &rules, const Actor &actor, const WithdrawForward &withdraw)
{
	entt::registry &registry = world.Registry();
	const World::Forward *pForward = FindForward(registry, rules, withdraw.forwardId);
	if (!pForward)
		return Result::UnknownTarget;
	const std::string company = CompanyOf(registry, actor);
	if (company.empty() || (company != pForward->sellerId && company != pForward->buyerId))
		return Result::NotAuthorised;
	if (Accepted(*pForward))
		return Result::Closed;
	Ledger ledger{registry, rules.identities};
	if (!ledger.Credit(Kind::CompanyAccount, company, pForward->margin))
		return Result::InvalidQuantity;
	ledger.Commit();
	LogForward(world, kMarginActivity, company, *pForward, pForward->margin);
	EndForward(registry, rules, withdraw.forwardId);
	return Result::Succeeded;
}


Result ForwardDelivered(
    SimWorld &world, const Rules &rules, const Actor &actor, const DeliverForward &deliver)
{
	entt::registry &registry = world.Registry();
	const World::Forward *pForward = FindForward(registry, rules, deliver.forwardId);
	World::Warrant *pWarrant = FindWarrant(registry, rules, deliver.warrantId);
	if (!pForward || !pWarrant)
		return Result::UnknownTarget;
	const World::Forward &forward = *pForward;
	const std::string company = CompanyOf(registry, actor);
	if (company.empty() || company != forward.sellerId || company != pWarrant->holderId)
		return Result::NotAuthorised;
	if (!Accepted(forward) || !pWarrant->loanId.empty())
		return Result::Closed;
	if (pWarrant->venueId != forward.venueId || pWarrant->itemId != forward.itemId ||
	    pWarrant->totes != forward.totes)
		return Result::InvalidQuantity;
	const std::optional<std::int64_t> fee = SaleFee(rules, forward.price);
	if (!fee)
		return Result::InvalidPrice;
	Ledger ledger{registry, rules.identities};
	World::Account &buyer = ledger.Account(Kind::CompanyAccount, forward.buyerId);
	const std::int64_t due = forward.price + *fee;

	// The buyer's own margin goes towards the price.
	const bool paid = buyer.balance >= due - forward.margin;
	if (paid)
	{
		buyer.balance -= due - forward.margin;
		if (!ledger.Credit(Kind::CompanyAccount, company, forward.margin) ||
		    !ledger.Credit(Kind::CompanyAccount, company, forward.price - *fee) ||
		    !ledger.Credit(Kind::VenueAccount, forward.venueId, *fee) ||
		    !ledger.Credit(Kind::VenueAccount, forward.venueId, *fee))
			return Result::InvalidQuantity;
	}
	else if (
	    !ledger.Credit(Kind::CompanyAccount, company, forward.margin) ||
	    !ledger.Credit(Kind::CompanyAccount, company, forward.margin))
		return Result::InvalidQuantity;
	ledger.Commit();
	if (paid)
	{
		pWarrant->holderId = forward.buyerId;
		pWarrant->price = 0;
		LogForward(world, kMarginActivity, forward.buyerId, forward, forward.margin);
		LogForward(world, "forward", forward.buyerId, forward, -due);
		LogForward(world, kMarginActivity, company, forward, forward.margin);
		LogForward(world, "forward", company, forward, forward.price - *fee);
	}
	else
		LogForward(world, kMarginActivity, company, forward, forward.margin * 2);
	EndForward(registry, rules, deliver.forwardId);
	return Result::Succeeded;
}


// ─── Loans against warehouse receipts (L22, D-194) ───

// Logs what a loan against the receipt moved in the company's account.
void LogLoan(
    SimWorld &world, std::string_view what, const std::string &companyId, const World::Warrant &warrant,
    std::int64_t credits)
{
	world.Events().Emit(
	    World::Activity{
	        .what = what,
	        .companyId = companyId,
	        .placeId = warrant.venueId,
	        .itemId = warrant.itemId,
	        .totes = warrant.totes,
	        .credits = credits});
}


Result LoanAsked(SimWorld &world, const Rules &rules, const Actor &actor, const AskLoan &ask)
{
	entt::registry &registry = world.Registry();
	World::Warrant *pWarrant = FindWarrant(registry, rules, ask.warrantId);
	if (!pWarrant)
		return Result::UnknownTarget;
	if (pWarrant->holderId != CompanyOf(registry, actor))
		return Result::NotAuthorised;
	if (!pWarrant->loanId.empty())
		return Result::Closed;
	if (ask.days == 0 || ask.days > rules.pContent->tuning.market.loanMostDays || ask.rateBps < 0)
		return Result::InvalidQuantity;
	if (ask.rateBps > rules.pContent->tuning.charges.maxArrearsRateBps)
		return Result::RateTooHigh;
	if (ask.principal < 1)
		return Result::InvalidPrice;
	const std::optional<std::int64_t> interest = Jettison::Math::MulDiv(
	    ask.principal, std::int64_t{ask.rateBps} * ask.days, World::kRateYear,
	    Jettison::Math::Round::Down);
	if (!interest || ask.principal > Core::kMaxCredits - *interest)
		return Result::InvalidPrice;
	const std::string id = rules.identities.MustIssue(Kind::Loan);
	pWarrant->price = 0;
	pWarrant->loanId = id;
	registry.emplace<World::Loan>(
	    rules.identities.MustCreate(registry, Kind::Loan, id), pWarrant->holderId, std::string{},
	    ask.warrantId, ask.principal, *interest, ask.days);
	return Result::Succeeded;
}


// The loan by ID, none for one the world does not have.
World::Loan *FindLoan(entt::registry &registry, const Rules &rules, const std::string &loanId)
{
	const entt::entity entity = rules.identities.Find(Kind::Loan, loanId);
	return entity == entt::null ? nullptr : &registry.get<World::Loan>(entity);
}


Result LoanGranted(SimWorld &world, const Rules &rules, const Actor &actor, const GrantLoan &grant)
{
	entt::registry &registry = world.Registry();
	World::Loan *pLoan = FindLoan(registry, rules, grant.loanId);
	if (!pLoan)
		return Result::UnknownTarget;
	const std::string company = CompanyOf(registry, actor);
	if (company.empty() || company == pLoan->borrowerId)
		return Result::NotAuthorised;
	if (!pLoan->lenderId.empty())
		return Result::Closed;
	if (pLoan->principal != grant.principal || pLoan->interest != grant.interest ||
	    pLoan->days != grant.days)
		return Result::InvalidPrice;
	Ledger ledger{registry, rules.identities};
	World::Account &account = ledger.Account(Kind::CompanyAccount, company);
	if (account.balance < pLoan->principal)
		return Result::InsufficientFunds;
	account.balance -= pLoan->principal;
	if (!ledger.Credit(Kind::CompanyAccount, pLoan->borrowerId, pLoan->principal))
		return Result::InvalidQuantity;
	ledger.Commit();
	pLoan->lenderId = company;
	pLoan->dueStep =
	    World::LastStepOf(world.Clock().Step(), rules.daySteps) + (pLoan->days * rules.daySteps);
	const World::Warrant &warrant = *FindWarrant(registry, rules, pLoan->warrantId);
	LogLoan(world, "loan", company, warrant, -pLoan->principal);
	LogLoan(world, "loan", pLoan->borrowerId, warrant, pLoan->principal);
	return Result::Succeeded;
}


// The loan gone and its receipt pledged no more.
void CloseLoan(entt::registry &registry, const Rules &rules, const std::string &loanId)
{
	const entt::entity loan = rules.identities.Require(Kind::Loan, loanId);
	FindWarrant(registry, rules, registry.get<const World::Loan>(loan).warrantId)->loanId.clear();
	rules.identities.Destroy(registry, loan);
}


// The borrower repays a loan that was lent, which then ends.
Result Repay(SimWorld &world, const Rules &rules, const std::string &loanId)
{
	entt::registry &registry = world.Registry();
	const World::Loan &loan = *FindLoan(registry, rules, loanId);
	const std::int64_t debt = loan.principal + loan.interest;
	Ledger ledger{registry, rules.identities};
	World::Account &account = ledger.Account(Kind::CompanyAccount, loan.borrowerId);
	if (account.balance < debt)
		return Result::InsufficientFunds;
	account.balance -= debt;
	if (!ledger.Credit(Kind::CompanyAccount, loan.lenderId, debt))
		return Result::InvalidQuantity;
	ledger.Commit();
	const World::Warrant &warrant = *FindWarrant(registry, rules, loan.warrantId);
	LogLoan(world, "loan-repaid", loan.borrowerId, warrant, -debt);
	LogLoan(world, "loan-repaid", loan.lenderId, warrant, debt);
	World::Judge(
	    world, rules.identities, loan.borrowerId, World::Conduct::LoanRepaid, loan.principal,
	    loan.lenderId);
	CloseLoan(registry, rules, loanId);
	return Result::Succeeded;
}


// A loan lent and not repaid: the receipt is its lender's, and it ends.
void Default(SimWorld &world, const Rules &rules, const std::string &loanId)
{
	entt::registry &registry = world.Registry();
	const World::Loan &loan = *FindLoan(registry, rules, loanId);
	World::Warrant &warrant = *FindWarrant(registry, rules, loan.warrantId);
	LogLoan(world, "loan-default", loan.borrowerId, warrant, 0);
	LogLoan(world, "loan-default", loan.lenderId, warrant, 0);
	World::Judge(
	    world, rules.identities, loan.borrowerId, World::Conduct::LoanDefaulted, loan.principal,
	    loan.lenderId);
	warrant.holderId = loan.lenderId;
	CloseLoan(registry, rules, loanId);
}


Result LoanEnded(SimWorld &world, const Rules &rules, const Actor &actor, const EndLoan &end)
{
	entt::registry &registry = world.Registry();
	const World::Loan *pLoan = FindLoan(registry, rules, end.loanId);
	if (!pLoan)
		return Result::UnknownTarget;
	if (pLoan->borrowerId != CompanyOf(registry, actor))
		return Result::NotAuthorised;
	if (!pLoan->lenderId.empty())
		return Repay(world, rules, end.loanId);
	CloseLoan(registry, rules, end.loanId);
	return Result::Succeeded;
}


// ─── Auctions of seized goods (L24, D-193) ───

// Logs what an auction moved in the company's account, or, as it begins, the goods taken.
void LogAuction(
    SimWorld &world, std::string_view what, const std::string &companyId, const World::Auction &auction,
    std::int64_t credits)
{
	world.Events().Emit(
	    World::Activity{
	        .what = what,
	        .companyId = companyId,
	        .shipId = auction.shipId,
	        .placeId = auction.venueId,
	        .itemId = auction.itemId,
	        .totes = auction.totes,
	        .credits = credits});
}


constexpr std::string_view kBidActivity = "auction-bid";


// The least first bid for totes of the item: market.auctionReserveBps of their base price rounded up,
// at least a credit.
std::int64_t Reserve(const Rules &rules, const std::string &itemId, std::uint64_t totes)
{
	const auto price = rules.basePrices.find(itemId);
	const auto units = rules.unitsPerTote.find(itemId);
	if (price == rules.basePrices.end() || units == rules.unitsPerTote.end())
		return 1;
	const std::int64_t value = Cost(price->second, units->second * static_cast<double>(totes), true)
	                               .value_or(Core::kMaxCredits);
	return std::max<std::int64_t>(
	    1, Jettison::Math::MulDiv(
	           value, rules.pContent->tuning.market.auctionReserveBps, Core::kWholeBps,
	           Jettison::Math::Round::Up)
	           .value());
}


// Opens the auction of goods taken already, its debtor, ship, venue, item, totes and debt given.
void OpenAuction(SimWorld &world, const Rules &rules, World::Auction auction)
{
	entt::registry &registry = world.Registry();
	auction.least = Reserve(rules, auction.itemId, auction.totes);
	auction.endStep = World::LastStepOf(world.Clock().Step(), rules.daySteps) +
	                  (rules.pContent->tuning.market.auctionDays * rules.daySteps);
	const std::string id = rules.identities.MustIssue(Kind::Auction);
	registry.emplace<World::Account>(rules.identities.MustCreate(registry, Kind::BondAccount, id));
	LogAuction(world, "seized", auction.debtorId, auction, 0);
	registry.emplace<World::Auction>(
	    rules.identities.MustCreate(registry, Kind::Auction, id), std::move(auction));
}


Result AuctionBid(SimWorld &world, const Rules &rules, const Actor &actor, const BidAuction &bid)
{
	entt::registry &registry = world.Registry();
	const entt::entity entity = rules.identities.Find(Kind::Auction, bid.auctionId);
	if (entity == entt::null)
		return Result::UnknownTarget;
	const std::string company = CompanyOf(registry, actor);
	if (company.empty())
		return Result::NotAuthorised;
	World::Auction &auction = registry.get<World::Auction>(entity);
	if (bid.bid < auction.least)
		return Result::InvalidPrice;
	const std::int64_t raise = Jettison::Math::MulDiv(
	                               bid.bid, rules.pContent->tuning.market.auctionRaiseBps,
	                               Core::kWholeBps, Jettison::Math::Round::Up)
	                               .value();
	if (raise > Core::kMaxCredits - bid.bid)
		return Result::InvalidPrice;
	Ledger ledger{registry, rules.identities};
	if (!auction.bidderId.empty() &&
	    !ledger.Credit(Kind::CompanyAccount, auction.bidderId, auction.bid))
		return Result::InvalidQuantity;
	World::Account &account = ledger.Account(Kind::CompanyAccount, company);
	if (account.balance < bid.bid)
		return Result::InsufficientFunds;
	account.balance -= bid.bid;
	ledger.Account(Kind::BondAccount, bid.auctionId).balance = bid.bid;
	ledger.Commit();
	if (!auction.bidderId.empty())
		LogAuction(world, kBidActivity, auction.bidderId, auction, auction.bid);
	auction.bidderId = company;
	auction.bid = bid.bid;
	auction.least = bid.bid + raise;
	LogAuction(world, kBidActivity, company, auction, -auction.bid);
	return Result::Succeeded;
}


// Retires the orders in placement order, in one ledger. Their refunds were escrowed, so one that
// cannot be paid is an invariant breach.
void RetireAll(
    entt::registry &registry, World::Identities &identities,
    std::vector<std::pair<std::uint64_t, entt::entity>> orders)
{
	if (orders.empty())
		return;
	std::ranges::sort(orders);
	Ledger ledger{registry, identities};
	for (const auto &[sequence, entity] : orders)
		if (!Retire(ledger, entity, ledger.Order(entity)))
			throw std::overflow_error{
			    std::format("order {}'s refund exceeds its owner's account", sequence)};
	ledger.Commit();
}


void Expire(SimWorld &world, const Rules &rules)
{
	ZoneScopedN("Manifest.Trade.Expire");
	entt::registry &registry = world.Registry();
	const std::uint64_t step = world.Clock().Step();
	const auto &expiries = World::BooksOf(registry).expiries;
	std::vector<std::pair<std::uint64_t, entt::entity>> expired;
	for (auto at = expiries.lower_bound({1, entt::entity{}}); at != expiries.end() && at->first <= step;
	     ++at)
		expired.emplace_back(registry.get<const World::Order>(at->second).sequence, at->second);
	RetireAll(registry, rules.identities, std::move(expired));
}


// The step the soonest order lapses in, none for none: from the Books' expiries where the world keeps
// them, and every order where it does not yet, as one just loaded.
std::uint64_t ExpiryNext(const entt::registry &registry)
{
	std::uint64_t next = std::numeric_limits<std::uint64_t>::max();
	if (const auto *pBooks = registry.ctx().find<World::Books>())
	{
		const auto soonest = pBooks->expiries.lower_bound({1, entt::entity{}});
		return soonest == pBooks->expiries.end() ? next : soonest->first;
	}
	for (const auto [entity, order] : registry.view<const World::Order>().each())
		if (order.expiresStep != 0)
			next = std::min(next, order.expiresStep);
	return next;
}


// A tote of the good at a point of the broker's stock, in half totes so a rung is priced at its
// middle, about its native price r and target T on the curve (Core::kCurveCeiling); half the spread
// above it for an ask, rounded up, or below it for a bid, rounded down. Exact, so every build prices
// alike.
std::int64_t CurvePrice(const Good &good, std::uint64_t halfTotes, int spreadBps, Side side)
{
	const __int128 target = good.target;
	const __int128 stock = std::min<__int128>(halfTotes, target * 2 * (Core::kCurveCeiling + 1));
	const bool ask = side == Side::Sell;
	const __int128 numerator =
	    static_cast<__int128>(good.native.Raw()) * 2 * Core::kCurveCeiling * target *
	    (ask ? Core::kHalfSpreadScale + spreadBps : Core::kHalfSpreadScale - spreadBps);
	const __int128 denominator =
	    (2 * target + (Core::kCurveCeiling - 1) * stock) * Core::kHalfSpreadScale;
	const __int128 price = ask ? (numerator + denominator - 1) / denominator : numerator / denominator;
	return static_cast<std::int64_t>(std::min<__int128>(price, Core::kMaxCredits));
}


// The totes of the item the broker holds at its venue, free or in its asks.
std::uint64_t BrokerStock(
    const entt::registry &registry, entt::entity broker, const std::string &itemId)
{
	for (const World::Holding &holding : registry.get<const World::Stock>(broker).holdings)
		if (holding.itemId == itemId)
			return holding.available + holding.reserved;
	return 0;
}


// A rung of the good's ladder: a kRungsPerTarget-th of its target, at least a tote, so the kLevels a
// side reach half the target and the quote there stays close to the native price (D-102).
constexpr std::uint64_t kRungsPerTarget = 8;


std::uint64_t Rung(const Good &good)
{
	return (good.target + kRungsPerTarget - 1) / kRungsPerTarget;
}


// The good at the venue its market prices; none for one it does not.
const Good *GoodAt(const Rules &rules, const std::string &venueId, const std::string &itemId)
{
	const auto venue = rules.venues.find(venueId);
	if (venue == rules.venues.end())
		return nullptr;
	const auto good = std::ranges::find(venue->second.goods, itemId, &Good::itemId);
	return good == venue->second.goods.end() || good->native <= Decimal{} ? nullptr : &*good;
}


// A rung of a broker's ladder as it would rest: its side, totes and limit, and a bid's escrow.
struct Posting
{
	Side side{Side::Sell};
	std::uint64_t totes{0};
	std::int64_t limit{0};
	std::int64_t escrow{0};
};


// The good's asks at the stock it holds, after what the ladder has: up to kLevels, a rung each,
// priced at the curve at the rung's middle, so they climb as they sell it down.
void Asks(const Good &good, std::uint64_t held, int spreadBps, std::vector<Posting> &ladder)
{
	for (std::uint64_t at = held, level = 0; at > 0 && level < kLevels; ++level)
	{
		const std::uint64_t totes = std::min(Rung(good), at);
		ladder.push_back(
		    {Side::Sell, totes, CurvePrice(good, 2 * at - totes, spreadBps, Side::Sell), 0});
		at -= totes;
	}
}


// The good's bids at the stock it holds, after what the ladder has: up to kLevels so, falling as they
// buy it up, within the budget and its warehouse's room.
void Bids(
    const Rules &rules, const Good &good, std::uint64_t held, std::int64_t budget,
    std::vector<Posting> &ladder)
{
	const double unitsPerTote = good.unitsPerTote;
	for (std::uint64_t level = 0; level < kLevels && held < Core::kMaxWarehouseTotes; ++level)
	{
		const std::uint64_t totes = std::min(Rung(good), Core::kMaxWarehouseTotes - held);
		const std::int64_t limit = CurvePrice(good, 2 * held + totes, rules.spreadBps, Side::Buy);
		const std::optional<std::int64_t> perTote =
		    limit > 0 ? PerTote(limit, unitsPerTote, rules.feeBps) : std::nullopt;
		if (!perTote || *perTote <= 0)
			break;
		const std::uint64_t affordable = std::min(totes, static_cast<std::uint64_t>(budget / *perTote));
		if (affordable == 0)
			break;
		const std::int64_t escrow = *perTote * static_cast<std::int64_t>(affordable);
		ladder.push_back({Side::Buy, affordable, limit, escrow});
		budget -= escrow;
		held += totes;
	}
}


// A broker's resting orders of a good, by their sequence and entity.
using Resting = std::vector<std::pair<std::uint64_t, entt::entity>>;


// What a broker's requote does at its venue, worked out from the step's state: the goods whose
// resting orders are retired, those orders in the goods' order, and each good then posted afresh with
// its budget.
struct Requoted
{
	std::vector<Resting> retired;
	std::vector<std::pair<const Good *, std::int64_t>> due;
};


// The venue's broker's ladders (Asks, then Bids within its share of the funds, the goods in its
// market's order): a sale and its buy back meet at the same middles of the curve, so the round trip
// loses the spread. A good whose resting orders are already the ladder its stock and share give, none
// filled or lapsing before the next turn's requote, keeps them, as posting it again would leave them;
// the rest are retired and posted afresh, each at the share the goods before it leave. Reads only, and
// only the venue's own broker, account and market, which no other venue's requote writes.
Requoted Requoting(
    const entt::registry &registry, const Rules &rules, const std::string &venueId, std::uint64_t next)
{
	const entt::entity broker = rules.identities.Find(Kind::Broker, venueId);
	const entt::entity account = rules.identities.Find(Kind::BrokerAccount, venueId);
	JETTISON_VERIFY(broker != entt::null && account != entt::null);
	const Venue &venue = rules.venues.at(venueId);
	const std::vector<Good> &goods = venue.goods;

	// Its resting orders by good, from the venue's markets, and the escrow they hold.
	std::vector<Resting> resting(goods.size());
	std::int64_t funds = registry.get<const World::Account>(account).balance;
	for (std::size_t index = 0; index < goods.size(); ++index)
		for (const entt::entity entity : World::Listing(registry, venueId, goods[index].itemId))
			if (const auto &order = registry.get<const World::Order>(entity);
			    order.ownerKind == Kind::Broker)
			{
				resting[index].emplace_back(order.sequence, entity);
				funds = Jettison::Math::SaturatingAdd(funds, order.escrow);
			}

	// What it holds of each good, available and reserved, in one pass of its stock.
	std::vector<std::uint64_t> stocked(goods.size(), 0);
	for (const World::Holding &holding : registry.get<const World::Stock>(broker).holdings)
		if (const auto good = venue.goodIndex.find(holding.itemId); good != venue.goodIndex.end())
			stocked[good->second] = holding.available + holding.reserved;
	auto left = static_cast<std::int64_t>(
	    std::ranges::count_if(goods, [](const Good &good) { return good.native > Decimal{}; }));
	Requoted requoted;
	std::vector<Posting> ladder;
	for (std::size_t index = 0; index < goods.size(); ++index)
	{
		const Good &good = goods[index];
		if (good.native <= Decimal{})
			continue;
		const std::uint64_t held = stocked[index];
		const std::int64_t budget = funds / left--;
		ladder.clear();
		Asks(good, held, rules.spreadBps, ladder);
		Bids(rules, good, held, budget, ladder);
		for (const Posting &posting : ladder)
			funds -= posting.escrow;
		Resting &orders = resting[index];
		std::ranges::sort(orders);
		const bool kept = std::ranges::equal(
		    ladder, orders,
		    [&](const Posting &posting, const std::pair<std::uint64_t, entt::entity> &held)
		    {
			    const auto &order = registry.get<const World::Order>(held.second);
			    return order.side == posting.side && order.limit == posting.limit &&
			           order.totes == posting.totes && order.remaining == posting.totes &&
			           (order.expiresStep == 0 || order.expiresStep > next);
		    });
		if (kept)
			continue;
		requoted.retired.push_back(std::move(orders));
		requoted.due.emplace_back(&good, budget);
	}
	return requoted;
}


// Each broker's requote (Requoting), its venue's worked out beside the others' and applied in the
// scenario's order of the venues: its goods' orders retired, then each due good posted afresh, its asks
// at its stock once those are back and its bids at what an ask's fill leaves.
void Requote(SimWorld &world, const Rules &rules)
{
	ZoneScopedN("Manifest.Trade.Requote");
	entt::registry &registry = world.Registry();
	const std::uint64_t next = world.Clock().Step() + rules.turnSteps;
	(void)World::BooksOf(registry);
	const entt::registry &state = registry;
	world.ComputeThenApply(
	    rules.venueOrder.size(), 1,
	    [&](std::size_t at) { return Requoting(state, rules, rules.venueOrder[at], next); },
	    [&](std::size_t at, Requoted requoted)
	    {
		    const std::string &venueId = rules.venueOrder[at];
		    const entt::entity broker = rules.identities.Find(Kind::Broker, venueId);
		    for (Resting &orders : requoted.retired)
			    RetireAll(registry, rules.identities, std::move(orders));
		    std::vector<Posting> ladder;
		    for (const auto &[pGood, budget] : requoted.due)
		    {
			    World::Order order;
			    order.ownerKind = Kind::Broker;
			    order.ownerId = venueId;
			    order.venueId = venueId;
			    order.itemId = pGood->itemId;

			    // Its orders retired, all it holds is free; an ask may fill, so the bids are at what is
			    // left.
			    ladder.clear();
			    Asks(*pGood, BrokerStock(registry, broker, pGood->itemId), rules.spreadBps, ladder);
			    for (const Posting &posting : ladder)
			    {
				    order.side = posting.side;
				    order.totes = posting.totes;
				    order.limit = posting.limit;
				    (void)Post(world, rules, order);
			    }
			    ladder.clear();
			    Bids(rules, *pGood, BrokerStock(registry, broker, pGood->itemId), budget, ladder);
			    for (const Posting &posting : ladder)
			    {
				    order.side = posting.side;
				    order.totes = posting.totes;
				    order.limit = posting.limit;
				    if (Post(world, rules, order).result != Result::Succeeded)
					    break;
			    }
		    }
	    });
}


// ─── The regional economy ───
// docs/economy.md, "How it works"; docs/architecture.md, "The step, in order".


// The totes of the item the owner has free at the venue.
std::uint64_t Available(
    const entt::registry &registry, entt::entity owner, const std::string &venueId,
    const std::string &itemId)
{
	const World::Holding *pHolding =
	    World::Find(registry.get<const World::Stock>(owner).holdings, venueId, itemId);
	return pHolding == nullptr ? 0 : pHolding->available;
}


// A gross payment of the region's employer's wages: the households' share to their account and the
// credits withheld at the region's rate to the treasury, the carry moved on. The employer's account
// paid it as the batch was reserved.
void Pay(
    Ledger &ledger, const std::string &regionId, int rateBps, World::Production &production,
    std::int64_t gross)
{
	if (gross <= 0)
		return;
	const Withholding withheld = Withhold(gross, production.taxCarry, rateBps);
	production.taxCarry = withheld.carry;
	production.recentWages += gross;
	if (!ledger.Credit(Kind::HouseholdAccount, regionId, withheld.households) ||
	    !ledger.Credit(Kind::PublicAccount, regionId, withheld.treasury))
		throw std::overflow_error{std::format("'{}''s wages exceed its accounts", regionId)};
}


// What a unit of the row's item adds to its inputs at base prices, raw microcredits: all of its base
// price when made from the land.
std::int64_t ValueAdded(const Rules &rules, const Row &row)
{
	return std::max<std::int64_t>(rules.basePrices.at(row.itemId) - row.inputPrice, 0);
}


// A new batch of the row, not yet funded: none when it cannot be one. About batchSeconds of the
// row's rate, in whole totes, at least one, or in whole runs of its recipe, at least one and at most
// the runs given.
std::optional<World::Batch> Planned(const Rules &rules, const Row &row, std::uint64_t runs)
{
	const double unitsPerTote = rules.unitsPerTote.at(row.itemId);
	const double perDayTotes = row.perDay / unitsPerTote;
	const double run =
	    row.pRecipe == nullptr ? 1.0 : static_cast<double>(row.pRecipe->outputs.front().totes);
	const double totes =
	    run *
	    std::min(
	        static_cast<double>(std::max<std::uint64_t>(runs, 1)),
	        std::max(
	            1.0, std::round(perDayTotes * rules.production.batchSeconds / kSecondsPerDay / run)));
	if (!std::isfinite(totes) || totes > static_cast<double>(Core::kMaxWarehouseTotes))
		return std::nullopt;
	World::Batch batch;
	batch.venueId = row.venueId;
	batch.itemId = row.itemId;
	batch.totes = static_cast<std::uint64_t>(totes);
	batch.duration = totes * kSecondsPerDay / perDayTotes;
	const double share =
	    row.pRecipe == nullptr ? rules.production.wageShare : rules.production.recipeWageShare;
	const std::optional<std::int64_t> wages =
	    Cost(ValueAdded(rules, row), share * totes * unitsPerTote, false);
	if (!wages)
		return std::nullopt;
	batch.wages = *wages;
	return batch;
}


// Planned, the row's own for as many runs as a batch plans.
std::optional<World::Batch> Plan(const Rules &rules, const Row &row, std::uint64_t runs = kPlannedRuns)
{
	return runs == kPlannedRuns ? row.planned : Planned(rules, row, runs);
}


// What the region's employer pays for a batch it begins now, in basis points of the normal wage.
int PaidBps(const entt::registry &registry, const Rules &rules, const std::string &regionId)
{
	return World::PaidBps(
	    registry.get<const World::Region>(rules.identities.Require(Kind::Region, regionId)),
	    registry.get<const World::Production>(rules.identities.Require(Kind::Employer, regionId)));
}


// The batch with its normal wages raised to those paid.
std::optional<World::Batch> AtWage(std::optional<World::Batch> batch, int paidBps)
{
	if (batch)
		batch->wages =
		    Jettison::Math::MulDiv(batch->wages, paidBps, Core::kWholeBps, Jettison::Math::Round::Up)
		        .value_or(Core::kMaxCredits);
	return batch;
}


// Whether the employer's workers are on strike at the step (D-178).
bool Struck(const World::Production &production, std::uint64_t step)
{
	return step < production.strikeEndsStep;
}


// What a batch of the row uses, each in whole totes; nothing when made from the land.
std::vector<Content::ItemTotes> InputsOf(const Row &row, const World::Batch &batch)
{
	if (row.pRecipe == nullptr)
		return {};
	std::vector<Content::ItemTotes> inputs = row.pRecipe->inputs;
	for (Content::ItemTotes &input : inputs)
		input.totes *= batch.totes / row.pRecipe->outputs.front().totes;
	return inputs;
}


// Whether the good is banned at the venue (L120), whose lawful trade then stops: no employer makes or
// sells it there. What is under way is finished, and lies in its warehouse.
bool BannedAt(
    const entt::registry &registry, const Rules &rules, const std::string &venueId,
    const std::string &itemId)
{
	const Content::VenueDefinition *pVenue = Content::FindVenue(*rules.pContent, venueId);
	return pVenue != nullptr && World::Banned(registry, rules.identities, *pVenue, itemId);
}


// Whether the region may work the row: its recipe unlocked there and the skill it needs known (L31d),
// and the facility that takes and its own (L31c) standing.
bool Workable(
    const entt::registry &registry, const Rules &rules, const std::string &regionId, const Row &row)
{
	if (BannedAt(registry, rules, row.venueId, row.itemId))
		return false;
	if (row.pRecipe == nullptr ||
	    (row.pUnlock == nullptr && !row.pRecipe->facility && row.pRecipe->skillId.empty()))
		return true;
	const entt::entity region = rules.identities.Require(Kind::Region, regionId);
	const auto &facilities = registry.get<const World::Facilities>(region);
	const auto &knowledge = registry.get<const World::Knowledge>(region);
	const auto standing = [&](const std::optional<Content::FacilityKind> &kind)
	{ return !kind || World::Operational(facilities, *kind); };
	return standing(row.pRecipe->facility) &&
	       (row.pRecipe->skillId.empty() || World::RankOf(knowledge, row.pRecipe->skillId) > 0) &&
	       (row.pUnlock == nullptr ||
	        (std::ranges::binary_search(knowledge.recipes, row.pRecipe->recipeId) &&
	         standing(row.pUnlock->facility)));
}


// The batch the row starts with what has landed of each input in its employer's store (L128): the
// planned one, or the whole runs of its recipe those cover, none with none. shortcut: in a shortage of
// a good a recipe takes and a plant burns, it may take the plant's reserve too; keep them apart once a
// region with such a plant works such a recipe (none in the content does).
std::optional<World::Batch> Startable(
    const Rules &rules, const Row &row, const std::vector<World::Hauled> &store)
{
	std::uint64_t runs = kPlannedRuns;
	if (row.pRecipe != nullptr)
		for (const Content::ItemTotes &input : row.pRecipe->inputs)
		{
			const World::Hauled *pHeld = World::FindHauled(store, row.venueId, input.itemId);
			runs = std::min(
			    runs, (pHeld == nullptr ? 0 : pHeld->ground) / std::max<std::uint64_t>(input.totes, 1));
		}
	return runs == 0 ? std::nullopt : Plan(rules, row, runs);
}


// What a region's production raises, held while it is worked out and raised in order as it is applied.
using EconomyEvent = std::variant<Consumed, Produced>;


void Raise(SimWorld &world, std::vector<EconomyEvent> &events)
{
	for (EconomyEvent &event : events)
		std::visit([&](auto &raised) { world.Events().Emit(std::move(raised)); }, event);
}


// Whether the row makes the people who settle a colony (L90), whom its region loses as they are made.
bool Emigrates(const Rules &rules, const Row &row)
{
	return row.itemId == rules.pContent->tuning.colony.settlerItem;
}


// The people a batch of the row makes, when it is of settlers.
double PeopleIn(const Rules &rules, const Row &row, const World::Batch &batch)
{
	return static_cast<double>(batch.totes) * rules.unitsPerTote.at(row.itemId);
}


// Whether the batch of settlers would leave its region, of the given population, fewer people than
// colony.emigrationFloor.
bool Depopulates(const Rules &rules, const Row &row, const World::Batch &batch, double population)
{
	return Emigrates(rules, row) &&
	       population - PeopleIn(rules, row, batch) < rules.pContent->tuning.colony.emigrationFloor;
}


// The region's reserve of what the row makes, or null where its ground holds none authored (L49): a
// good grown, or from ground no one has measured, has no end. Of a recipe's, never.
template <typename Lots> auto *ReserveOf(Lots &reserves, const Row &row)
{
	const auto found = row.pRecipe == nullptr
	                       ? std::ranges::find(reserves, row.itemId, &World::Lot::itemId)
	                       : reserves.end();
	return found == reserves.end() ? nullptr : &*found;
}


// The reserves of the region's ground as they stand; none for a region with none authored.
std::vector<World::Lot> ReservesOf(
    const entt::registry &registry, const Rules &rules, const std::string &regionId)
{
	const auto *pDeposits =
	    registry.try_get<const World::Deposits>(rules.identities.Require(Kind::Region, regionId));
	return pDeposits == nullptr ? std::vector<World::Lot>{} : pDeposits->reserves;
}


// The totes of what the row makes that are not yet in its venue's warehouse (L49).
std::uint64_t Unhauled(const World::Production &production, const Row &row)
{
	const World::Hauled *pMade = World::FindHauled(production.made, row.venueId, row.itemId);
	return pMade == nullptr ? 0 : pMade->ground + pMade->moving;
}


// The batch the row can begin, at the wage paid: the planned one, or as many whole runs of its recipe
// as the employer's store has the inputs of, or as many totes as its region's reserve of it has left.
// None when its balance does not cover the wages, no run's inputs have landed, or when it would leave
// the region, of the given population, too few people; nor while what it makes has stopped selling
// (D-144), more than production.unsoldBatches of it held, the totes free at the row's venue given and
// those not yet hauled there. Production asks it of the step's ledger, and the forecast of when a step
// is due asks it of the registry.
std::optional<World::Batch> Beginning(
    const entt::registry &registry, const Rules &rules, const Economy &economy, const Row &row,
    double population, std::int64_t balance, const World::Production &production,
    const std::vector<World::Lot> &reserves, std::uint64_t unsold)
{
	const std::optional<World::Batch> planned = Plan(rules, row);
	const World::Lot *pReserve = ReserveOf(reserves, row);
	if (!planned || (pReserve != nullptr && pReserve->totes == 0) ||
	    !Workable(registry, rules, economy.regionId, row) ||
	    Depopulates(rules, row, *planned, population) ||
	    unsold + Unhauled(production, row) > rules.production.unsoldBatches * planned->totes)
		return std::nullopt;
	std::optional<World::Batch> batch = AtWage(
	    pReserve != nullptr && pReserve->totes < planned->totes
	        ? Plan(rules, row, pReserve->totes)
	        : Startable(rules, row, production.store),
	    PaidBps(registry, rules, economy.regionId));
	return batch && balance >= batch->wages ? std::move(batch) : std::nullopt;
}


// The row's next batch (Beginning), its wages reserved from the employer's account, its inputs used
// from its store on the ground and what it digs from the reserves, which go to events; none when it
// can begin none.
std::optional<World::Batch> Start(
    const entt::registry &registry, Ledger &ledger, const Rules &rules, const Economy &economy,
    const Row &row, double population, World::Production &production, std::vector<World::Lot> &reserves,
    std::vector<EconomyEvent> &events)
{
	const std::string &regionId = economy.regionId;
	World::Account &account = ledger.Account(Kind::EmployerAccount, regionId);
	std::optional<World::Batch> batch = Beginning(
	    registry, rules, economy, row, population, account.balance, production, reserves,
	    ledger.Holding(Kind::Employer, regionId, row.venueId, row.itemId).available);
	if (!batch)
		return std::nullopt;
	if (World::Lot *pReserve = ReserveOf(reserves, row))
		pReserve->totes -= batch->totes;
	const std::vector<Content::ItemTotes> inputs = InputsOf(row, *batch);
	for (const Content::ItemTotes &input : inputs)
	{
		World::HauledAt(production.store, row.venueId, input.itemId).ground -= input.totes;
		events.emplace_back(Consumed{input.itemId, input.totes, row.venueId});
	}
	World::Settled(production.store);
	account.balance -= batch->wages;
	return batch;
}


// The share of its normal rate a region's production works at: its condition's, driven by its quota,
// slowed by what that has worn its people down, as its power has it (L31a) and quickened by its AI
// capability (L31d).
double WorkedAt(const entt::registry &registry, const Rules &rules, entt::entity regionEntity)
{
	const auto &region = registry.get<const World::Region>(regionEntity);
	const auto *pGrid = registry.try_get<const World::Grid>(regionEntity);
	const auto *pCompute = registry.try_get<const World::Compute>(regionEntity);
	return WorkRate(region.health, region.happiness, rules.condition) *
	       (pGrid == nullptr ? 1.0 : PoweredRate(pGrid->industry, rules.pContent->tuning.power)) *
	       (pCompute == nullptr
	            ? 1.0
	            : 1.0 + rules.pContent->tuning.compute.automation * pCompute->capability) *
	       (1.0 - rules.pContent->tuning.overwork.workLost * region.fatigue) *
	       static_cast<double>(region.quotaBps) / static_cast<double>(Core::kWholeBps);
}


// How fast the region's development lets it make the row, 1 at the ranks it started with, kept up, and
// its land as it was: a skill's rank, not lost, raises its goods' rate, and upkeep not paid lowers it
// (D-139); and a ruined world's remediation raises what it grows (L33).
double RankRate(
    const Rules &rules, const World::Knowledge &knowledge, const World::Facilities &facilities,
    const Row &row)
{
	double rate = row.restored && World::Operational(facilities, Content::FacilityKind::Remediation)
	                  ? 1.0 + rules.pContent->tuning.remediation.output
	                  : 1.0;
	for (const Raised &raised : row.raised)
		if (const World::SkillRank *pKnown = World::Find(knowledge, raised.pSkill->skillId))
			rate *= KeptShare(*pKnown, rules.pContent->tuning.ranks) *
			        (1.0 + raised.pSkill->outputPerRank * pKnown->rank) /
			        (1.0 + raised.pSkill->outputPerRank * raised.from);
	return rate;
}


// A region's economy for a step, worked out from the step's state apart from the other regions', which
// write none of what it reads: its employer's production, region, knowledge, accounts and stock.
struct Worked
{
	// A quiet step's work: each row's batch under way, by its place among the employer's batches, and
	// the work added to it.
	std::vector<std::pair<std::size_t, double>> added;

	// Otherwise the employer's production as it is left, with its ledger and its events in order.
	std::optional<World::Production> production;
	std::optional<Ledger> ledger;
	std::vector<EconomyEvent> events;

	// The region's people as the production leaves them, fewer by those the settlers it finished left
	// (L90).
	std::optional<double> population;

	// The region's reserves as it leaves them (L49).
	std::vector<World::Lot> reserves;
};


// The region's batches worked for a step at its rate; a finished batch's totes are on the ground, to be
// hauled up (Haul), and the rest of its wages are paid, and the next starts with the work left. A
// finished batch with no room for its totes waits, finished, for room. Nothing is worked in a strike.
Worked Working(
    const entt::registry &registry, const Rules &rules, const Economy &economy, double fixedStep,
    std::uint64_t step)
{
	Worked worked;
	if (economy.made.empty() || Struck(
	                                registry.get<const World::Production>(
	                                    rules.identities.Require(Kind::Employer, economy.regionId)),
	                                step))
		return worked;
	const entt::entity regionEntity = rules.identities.Require(Kind::Region, economy.regionId);
	const World::Region &region = registry.get<const World::Region>(regionEntity);
	const auto &knowledge = registry.get<const World::Knowledge>(regionEntity);
	const auto &facilities = registry.get<const World::Facilities>(regionEntity);
	const double rate = WorkedAt(registry, rules, regionEntity);
	const int taxBps = region.wageTaxBps;
	const entt::entity employer = rules.identities.Require(Kind::Employer, economy.regionId);

	// Most steps each row's batch is under way and short of its end, and the step only adds its work,
	// in place, where the pass below copies the production and writes it back.
	const auto &underWay = registry.get<const World::Production>(employer).batches;
	for (const Row &row : economy.made)
	{
		const auto batch = std::ranges::find_if(
		    underWay, [&](const World::Batch &held)
		    { return held.venueId == row.venueId && held.itemId == row.itemId; });
		const double work = fixedStep * rate * RankRate(rules, knowledge, facilities, row);
		if (batch == underWay.end() || !(work < batch->duration - batch->progress))
			break;
		worked.added.emplace_back(static_cast<std::size_t>(batch - underWay.begin()), work);
	}
	if (worked.added.size() == economy.made.size())
		return worked;
	worked.added.clear();
	World::Production production = registry.get<const World::Production>(employer);
	Ledger ledger{registry, rules.identities};
	double population = region.population;
	worked.reserves = ReservesOf(registry, rules, economy.regionId);
	for (const Row &row : economy.made)
	{
		const auto key = std::tie(row.venueId, row.itemId);
		const auto find = [&]
		{
			return std::ranges::find_if(
			    production.batches, [&](const World::Batch &batch)
			    { return std::tie(batch.venueId, batch.itemId) == key; });
		};
		double work = fixedStep * rate * RankRate(rules, knowledge, facilities, row);
		while (true)
		{
			auto batch = find();
			if (batch == production.batches.end())
			{
				std::optional<World::Batch> started = Start(
				    registry, ledger, rules, economy, row, population, production, worked.reserves,
				    worked.events);
				if (!started)
					break;
				const auto at = std::ranges::lower_bound(
				    production.batches, key, std::less<>{},
				    [](const World::Batch &held) { return std::tie(held.venueId, held.itemId); });
				batch = production.batches.insert(at, *std::move(started));
			}
			const double left = batch->duration - batch->progress;
			if (work < left)
			{
				batch->progress += work;
				break;
			}
			batch->progress = batch->duration;
			work -= left;
			if (Unhauled(production, row) > Core::kMaxWarehouseTotes - batch->totes)
				break;
			World::HauledAt(production.made, row.venueId, row.itemId).ground += batch->totes;
			if (Emigrates(rules, row))
				population = std::max(0.0, population - PeopleIn(rules, row, *batch));
			worked.events.emplace_back(Produced{row.itemId, batch->totes, row.venueId});
			Pay(ledger, economy.regionId, taxBps, production, batch->wages - batch->paid);
			production.batches.erase(batch);
			if (work <= 0.0)
				break;
		}
	}
	worked.production = std::move(production);
	worked.ledger = std::move(ledger);
	worked.population = population;
	return worked;
}


// The wages each of the region's batches has earned and not yet been paid, rounded down.
Worked Paying(const entt::registry &registry, const Rules &rules, const Economy &economy)
{
	Worked worked;
	const entt::entity employer = rules.identities.Require(Kind::Employer, economy.regionId);
	World::Production production = registry.get<const World::Production>(employer);
	if (production.batches.empty())
		return worked;
	const int taxBps =
	    registry.get<const World::Region>(rules.identities.Require(Kind::Region, economy.regionId))
	        .wageTaxBps;
	Ledger ledger{registry, rules.identities};
	for (World::Batch &batch : production.batches)
	{
		const std::int64_t earned = Earned(batch.wages, batch.progress, batch.duration);
		if (earned > batch.paid)
		{
			Pay(ledger, economy.regionId, taxBps, production, earned - batch.paid);
			batch.paid = earned;
		}
	}
	worked.production = std::move(production);
	worked.ledger = std::move(ledger);
	return worked;
}


// A region's worked economy written back, on the stepping thread: a quiet step's work added in place,
// or its production and ledger committed, then its events raised.
void Commit(SimWorld &world, const Rules &rules, const Economy &economy, Worked &worked)
{
	entt::registry &registry = world.Registry();
	if (worked.added.empty() && !worked.production)
		return;
	const entt::entity employer = rules.identities.Require(Kind::Employer, economy.regionId);
	if (worked.production)
	{
		worked.ledger->CommitTo(registry, rules.identities);
		registry.replace<World::Production>(employer, *std::move(worked.production));
		const entt::entity region = rules.identities.Require(Kind::Region, economy.regionId);
		if (worked.population)
			registry.get<World::Region>(region).population = *worked.population;
		if (!worked.reserves.empty())
			registry.get<World::Deposits>(region).reserves = std::move(worked.reserves);
	}
	else
	{
		std::vector<World::Batch> &batches = registry.get<World::Production>(employer).batches;
		for (const auto &[at, work] : worked.added)
			batches[at].progress += work;
	}
	Raise(world, worked.events);
}


// The regions' economies worked out from the step's state, then committed in the scenario's order of
// the regions. shortcut: all in one chunk, so on the stepping thread: shared over threads, four regions
// a chunk, the 2-hour stargates trial took 28.9 s rather than 27.0 s, a quiet step's work being less
// than waking the workers costs; share them (a grain of a few regions) once a step's regions are
// hundreds, or their work is more than a few rows' sums.
template <typename Work> void EachRegion(SimWorld &world, const Rules &rules, const Work &work)
{
	const entt::registry &state = world.Registry();
	world.ComputeThenApply(
	    rules.economies.size(), std::max<std::size_t>(rules.economies.size(), 1),
	    [&](std::size_t at) { return work(state, rules.economies[at]); },
	    [&](std::size_t at, Worked worked) { Commit(world, rules, rules.economies[at], worked); });
}


void Produce(SimWorld &world, const Rules &rules)
{
	ZoneScopedN("Manifest.Trade.Produce");
	const double fixedStep = world.FixedStep();
	const std::uint64_t step = world.Clock().Step();
	EachRegion(
	    world, rules, [&](const entt::registry &registry, const Economy &economy)
	    { return Working(registry, rules, economy, fixedStep, step); });
}


// The turn's wages paid, then each region's creditors their share of the wage tax they brought its
// treasury (RepayCredit), before anything can spend it: apart, for each region's payroll is worked out
// on its own, and two may owe one lender. shortcut: the wages a batch finishing between turns pays,
// under a turn's worth a batch, are not shared; count the tax in the region's Production once that
// matters.
void Payroll(SimWorld &world, const Rules &rules)
{
	const entt::registry &state = world.Registry();
	const auto treasury = [&](const std::string &regionId)
	{
		return state.get<const World::Account>(rules.identities.Require(Kind::PublicAccount, regionId))
		    .balance;
	};
	std::vector<std::pair<std::string, std::int64_t>> borrowing;
	for (const Economy &economy : rules.economies)
		if (state.all_of<World::Borrowing>(rules.identities.Require(Kind::Region, economy.regionId)))
			borrowing.emplace_back(economy.regionId, treasury(economy.regionId));
	EachRegion(
	    world, rules, [&](const entt::registry &registry, const Economy &economy)
	    { return Paying(registry, rules, economy); });
	for (const auto &[regionId, before] : borrowing)
		RepayCredit(
		    world, rules.identities, rules.pContent->tuning.credit, regionId,
		    treasury(regionId) - before);
}


// Totes by venue and item.
using TotesAt = std::map<std::pair<std::string, std::string>, std::uint64_t>;


// How many of the row's planned batches its employer keeps the inputs of (DrawsKept), as fast as it is
// worked now.
std::uint64_t BatchesKept(
    const entt::registry &registry, const Rules &rules, const Economy &economy, const Row &row,
    const World::Batch &planned)
{
	const entt::entity region = rules.identities.Require(Kind::Region, economy.regionId);
	const double rate =
	    WorkedAt(registry, rules, region) * RankRate(
	                                            rules, registry.get<const World::Knowledge>(region),
	                                            registry.get<const World::Facilities>(region), row);
	return DrawsKept(planned.duration / rate, rules.pContent->tuning.haulage.pantryHours);
}


// A good a region's employer uses up but in a recipe (L128): how much at a time, in its unit, and the
// seconds from one time to the next.
struct Use
{
	std::string itemId;
	double quantity{0.0};
	double periodSeconds{0.0};
};


// Defined with what they supply below: its ranks' upkeep; and its plants' fuel and what its server
// farms wear out, at full work.
std::vector<Use> UpkeepUses(const entt::registry &registry, const Rules &rules, const Economy &economy);
std::vector<Use> PlantUses(const entt::registry &registry, const Rules &rules, const Economy &economy);


// The whole totes of each item kept at the region's venue for the uses (DrawsKept), of those it trades.
TotesAt KeptFor(
    const Rules &rules, const Economy &economy, std::initializer_list<std::vector<Use>> uses)
{
	std::map<std::string, double> units;
	for (const std::vector<Use> &some : uses)
		for (const Use &use : some)
			if (GoodAt(rules, economy.venueId, use.itemId) != nullptr)
				units[use.itemId] +=
				    use.quantity * static_cast<double>(DrawsKept(
				                       use.periodSeconds, rules.pContent->tuning.haulage.pantryHours));
	TotesAt kept;
	for (const auto &[itemId, quantity] : units)
		kept[{economy.venueId, itemId}] = std::min(
		    Jettison::Math::SaturatingCast<std::uint64_t>(
		        std::ceil(quantity / rules.unitsPerTote.at(itemId))),
		    Core::kMaxWarehouseTotes);
	return kept;
}


// What the region's employer keeps in store for its own use (L128): its ranks' upkeep, its plants' fuel
// and its server farms' wear, and the inputs of the next batches of each row it may work.
TotesAt Wanted(const entt::registry &registry, const Rules &rules, const Economy &economy)
{
	TotesAt wanted = KeptFor(
	    rules, economy, {UpkeepUses(registry, rules, economy), PlantUses(registry, rules, economy)});
	for (const Row &row : economy.made)
		if (row.pRecipe != nullptr && Workable(registry, rules, economy.regionId, row))
			if (const std::optional<World::Batch> planned = Plan(rules, row))
				for (const Content::ItemTotes &input : InputsOf(row, *planned))
					wanted[{row.venueId, input.itemId}] +=
					    input.totes * BatchesKept(registry, rules, economy, row, *planned);
	return wanted;
}


// What the employer has of the item for its own use there: in its store or on its way to it, and what
// it has made and not yet sent up, of which the next round keeps what the store lacks (Haul).
std::uint64_t Kept(
    const World::Production &production, const std::string &venueId, const std::string &itemId)
{
	const World::Hauled *pStored = World::FindHauled(production.store, venueId, itemId);
	const World::Hauled *pMade = World::FindHauled(production.made, venueId, itemId);
	return (pStored == nullptr ? 0 : pStored->ground + pStored->moving) +
	       (pMade == nullptr ? 0 : pMade->ground);
}


// A region's goods of an item waiting at a venue for its shuttles, and whose they are.
struct Load
{
	const Economy *pEconomy{nullptr};
	Kind owner{Kind::Employer};
	std::string ownerId;
	std::string itemId;
	std::uint64_t totes{0};
};


// The totes an hour the venue's shuttles carry: haulage.headroom times what its market is laid out to
// have made there, and used by the recipes that make it and by its regions' people, at least
// leastTotesPerHour.
std::uint64_t Capacity(const entt::registry &registry, const Rules &rules, const std::string &venueId)
{
	const Content::HaulageTuning &tuning = rules.pContent->tuning.haulage;
	double perDay = 0.0;
	for (const Economy &economy : rules.economies)
	{
		for (const Row &row : economy.made)
			if (row.venueId == venueId)
			{
				const double made = row.perDay / rules.unitsPerTote.at(row.itemId);
				perDay += made;
				if (row.pRecipe != nullptr)
					for (const Content::ItemTotes &input : row.pRecipe->inputs)
						perDay += made * static_cast<double>(input.totes) /
						          static_cast<double>(row.pRecipe->outputs.front().totes);
			}
		if (economy.venueId != venueId)
			continue;
		const double thousands =
		    registry.get<const World::Region>(rules.identities.Require(Kind::Region, economy.regionId))
		        .population /
		    1'000.0;
		for (const Need &need : rules.needs)
			if (!need.items.empty())
				perDay +=
				    need.perThousandPerDay * thousands / rules.unitsPerTote.at(need.items.front());
		for (const Row &row : economy.wanted)
			perDay += row.perDay / rules.unitsPerTote.at(row.itemId);
	}
	return std::max(
	    tuning.leastTotesPerHour, Jettison::Math::SaturatingCast<std::uint64_t>(std::ceil(
	                                  perDay * tuning.headroom * kSecondsPerHour / kSecondsPerDay)));
}


enum class Way
{
	Up,
	Down
};


// The loads, all of one kind of owner, set out as far as the room given goes, shared among them
// (Rationed), each region's owner paying once for all of its own, its treasury for its projects': as
// far as its account goes, for a station may strand neither a region's people nor its industry. The
// totes that set out.
std::uint64_t SetOut(
    SimWorld &world, const Rules &rules, const std::string &venueId, const std::vector<Load> &loads,
    Way way, std::uint64_t room)
{
	entt::registry &registry = world.Registry();
	std::vector<std::uint64_t> wanted;
	for (const Load &load : loads)
		wanted.push_back(load.totes);
	const std::vector<std::uint64_t> sent = Rationed(wanted, room);
	std::map<const Economy *, double> worth;
	for (std::size_t at = 0; at < loads.size(); ++at)
	{
		const Load &load = loads[at];
		if (sent[at] == 0)
			continue;
		const entt::entity owner = rules.identities.Require(load.owner, load.ownerId);
		if (way == Way::Up)
		{
			World::Hauled &made =
			    World::HauledAt(registry.get<World::Production>(owner).made, venueId, load.itemId);
			made.ground -= sent[at];
			made.moving += sent[at];
		}
		else
		{
			Ledger ledger{registry, rules.identities};
			ledger.Holding(load.owner, load.ownerId, venueId, load.itemId).available -= sent[at];
			ledger.Commit();
			std::vector<World::Hauled> &store =
			    load.owner == Kind::Employer  ? registry.get<World::Production>(owner).store
			    : load.owner == Kind::Project ? registry.get<World::Project>(owner).store
			                                  : registry.get<World::Pantry>(owner).store;
			World::HauledAt(store, venueId, load.itemId).moving += sent[at];
		}
		worth[load.pEconomy] += Decimal::FromRaw(rules.basePrices.at(load.itemId)).ToDouble() *
		                        rules.unitsPerTote.at(load.itemId) * static_cast<double>(sent[at]);
	}
	const int haulBps =
	    registry.get<const World::Fees>(rules.identities.Require(Kind::Market, venueId)).haulBps;
	for (const Economy &economy : rules.economies)
		if (const auto carried = worth.find(&economy); carried != worth.end())
		{
			const Kind owner = loads.front().owner;
			World::Account &payer = registry.get<World::Account>(rules.identities.Require(
			    owner == Kind::Project ? Kind::PublicAccount : World::AccountOf(owner),
			    economy.regionId));
			World::PayHaul(
			    world, rules.identities, *rules.pContent, venueId, economy.regionId, payer,
			    std::min(World::ChargeOf(carried->second, haulBps), payer.balance), haulBps);
		}
	return std::accumulate(sent.begin(), sent.end(), std::uint64_t{0});
}


// The hour's round of every venue's shuttles (L49): what set out the hour before lands, in its
// employer's holding as far as the warehouse has room, or on the ground with those who use it; the
// employers keep what their stores lack of what they have made (L128), which never leaves the ground;
// then what the households have bought sets out down to them, then what the employers have for their
// own use, then what its projects have been delivered, and what the employers have made up, in what
// room that and the companies' own goods leave, which go up next (Company::kExtractionSystem).
void Haul(SimWorld &world, const Rules &rules)
{
	ZoneScopedN("Manifest.Trade.Haul");
	entt::registry &registry = world.Registry();
	std::map<std::string, std::vector<Load>, std::less<>> down;
	std::map<std::string, std::vector<Load>, std::less<>> used;
	std::map<std::string, std::vector<Load>, std::less<>> up;
	for (const Economy &economy : rules.economies)
	{
		const entt::entity household = rules.identities.Require(Kind::Household, economy.regionId);
		for (World::Hauled &each : registry.get<World::Pantry>(household).store)
			each.ground += std::exchange(each.moving, 0);

		// What they use, each once: a colony's people hold the goods of its terraforming at the venue
		// too.
		std::set<std::string> eaten;
		for (const Need &need : rules.needs)
			eaten.insert(need.items.begin(), need.items.end());
		for (const Row &row : economy.wanted)
			eaten.insert(row.itemId);
		for (const std::string &itemId : eaten)
			if (const std::uint64_t held = Available(registry, household, economy.venueId, itemId);
			    held > 0)
				down[economy.venueId].push_back(
				    {&economy, Kind::Household, economy.regionId, itemId, held});

		Ledger ledger{registry, rules.identities};
		World::Production &production =
		    registry.get<World::Production>(rules.identities.Require(Kind::Employer, economy.regionId));
		for (World::Hauled &each : production.made)
		{
			World::Holding &holding =
			    ledger.Holding(Kind::Employer, economy.regionId, each.venueId, each.itemId);
			const std::uint64_t landed =
			    std::min(each.moving, Core::kMaxWarehouseTotes - holding.available - holding.reserved);
			holding.available += landed;
			each.moving -= landed;
		}
		for (World::Hauled &each : production.store)
			each.ground += std::exchange(each.moving, 0);
		for (const auto &[key, totes] : Wanted(registry, rules, economy))
		{
			const auto &[venueId, itemId] = key;
			const World::Hauled *pStored = World::FindHauled(production.store, venueId, itemId);
			const std::uint64_t stored = pStored == nullptr ? 0 : pStored->ground;
			std::uint64_t lacking = totes - std::min(totes, stored);
			if (lacking == 0)
				continue;
			if (World::FindHauled(production.made, venueId, itemId) != nullptr)
			{
				World::Hauled &made = World::HauledAt(production.made, venueId, itemId);
				const std::uint64_t kept = std::min(lacking, made.ground);
				made.ground -= kept;
				World::HauledAt(production.store, venueId, itemId).ground += kept;
				lacking -= kept;
			}
			const std::uint64_t held =
			    ledger.Holding(Kind::Employer, economy.regionId, venueId, itemId).available;
			if (const std::uint64_t sent = std::min(lacking, held); sent > 0)
				used[venueId].push_back({&economy, Kind::Employer, economy.regionId, itemId, sent});
		}
		ledger.Commit();
		World::Settled(production.store);
		World::Settled(production.made);
		for (const World::Hauled &each : production.made)
			if (each.ground > 0)
				up[each.venueId].push_back(
				    {&economy, Kind::Employer, economy.regionId, each.itemId, each.ground});
	}

	// What a cancelled project was delivered waits where it is, in case it is queued again.
	std::map<std::string, std::vector<Load>, std::less<>> delivered;
	for (const entt::entity entity :
	     Jettison::Sim::InEntityOrder<World::Project, World::Stock>(registry))
	{
		auto &project = registry.get<World::Project>(entity);
		for (World::Hauled &each : project.store)
			each.ground += std::exchange(each.moving, 0);
		if (project.phase == World::ProjectPhase::Cancelled ||
		    project.phase == World::ProjectPhase::Done)
			continue;
		const auto economy = std::ranges::find(rules.economies, project.regionId, &Economy::regionId);
		JETTISON_VERIFY(economy != rules.economies.end());
		for (const World::Holding &holding : registry.get<const World::Stock>(entity).holdings)
			if (holding.available > 0)
				delivered[holding.venueId].push_back(
				    {&*economy, Kind::Project, World::ProjectId(project.regionId, project.projectId),
				     holding.itemId, holding.available});
	}
	for (const std::string &venueId : rules.venueOrder)
	{
		const auto loads = [&](const auto &waiting) -> std::vector<Load>
		{
			const auto found = waiting.find(venueId);
			return found == waiting.end() ? std::vector<Load>{} : found->second;
		};
		const std::vector<Load> bought = loads(down);
		const std::vector<Load> kept = loads(used);
		const std::vector<Load> building = loads(delivered);
		const std::vector<Load> produced = loads(up);
		World::Haulage round{.capacity = Capacity(registry, rules, venueId)};
		for (const std::vector<Load> *pLoads : {&bought, &kept, &building})
			round.down +=
			    SetOut(world, rules, venueId, *pLoads, Way::Down, round.capacity - round.down);

		// A batch is a day's goods at once, hours of the shuttles' room, so what companies' projects
		// have waiting, an hour's at a time, keeps its room ahead of it.
		std::uint64_t mined = 0;
		for (const auto [entity, extraction] : registry.view<const World::Extraction>().each())
			if (extraction.venueId == venueId)
				for (const World::Lot &lot : extraction.surface)
					mined += lot.totes;
		const std::uint64_t room = round.capacity - round.down;
		round.up = SetOut(world, rules, venueId, produced, Way::Up, room - std::min(room, mined));
		for (const std::vector<Load> *pLoads : {&bought, &kept, &building, &produced})
			for (const Load &load : *pLoads)
				round.waiting += load.totes;
		round.waiting -= round.down + round.up;
		registry.replace<World::Haulage>(rules.identities.Require(Kind::Market, venueId), round);
	}
}


// The least an employer paying the wage given sells the item for, raw microcredits per its unit: what a
// unit costs in wages, a share of its base price (D-102); none where that is no price.
std::optional<std::int64_t> SaleFloor(const Rules &rules, const std::string &itemId, int paidBps)
{
	const double floor = std::ceil(
	    static_cast<double>(rules.basePrices.at(itemId)) * rules.production.wageShare *
	    (static_cast<double>(paidBps) / static_cast<double>(Core::kWholeBps)));
	if (floor <= 0.0 || floor >= 0x1p63)
		return std::nullopt;
	return static_cast<std::int64_t>(floor);
}


// The employer's credits.
std::int64_t Funds(const entt::registry &registry, const Rules &rules, const Economy &economy)
{
	return registry
	    .get<const World::Account>(rules.identities.Require(Kind::EmployerAccount, economy.regionId))
	    .balance;
}


// What the employer's credits have moved by since they were as given, by its sales or its buying of
// inputs, added to its recent gains.
void Gained(entt::registry &registry, const Rules &rules, const Economy &economy, std::int64_t before)
{
	registry.get<World::Production>(rules.identities.Require(Kind::Employer, economy.regionId))
	    .recentGains += Funds(registry, rules, economy) - before;
}


// Each employer sells everything it has made, but what its store lacks (Wanted), into the bids at its
// venue, down to a floor, a share of its base price (D-102): what does not sell at once stays in its
// warehouse, offered again next turn.
void Sell(SimWorld &world, const Rules &rules)
{
	ZoneScopedN("Manifest.Trade.Sell");
	entt::registry &registry = world.Registry();
	for (const Economy &economy : rules.economies)
	{
		if (economy.made.empty())
			continue;
		const std::vector<World::Holding> holdings =
		    registry.get<const World::Stock>(rules.identities.Require(Kind::Employer, economy.regionId))
		        .holdings;
		const auto &production = registry.get<const World::Production>(
		    rules.identities.Require(Kind::Employer, economy.regionId));
		const TotesAt wanted = Wanted(registry, rules, economy);
		const int paidBps = PaidBps(registry, rules, economy.regionId);
		const std::int64_t before = Funds(registry, rules, economy);
		for (const World::Holding &holding : holdings)
		{
			const std::optional<std::int64_t> floor = SaleFloor(rules, holding.itemId, paidBps);
			const auto use = wanted.find({holding.venueId, holding.itemId});
			const std::uint64_t most = use == wanted.end() ? 0 : use->second;
			const std::uint64_t held =
			    most - std::min(most, Kept(production, holding.venueId, holding.itemId));
			if (holding.available <= held || !floor ||
			    BannedAt(registry, rules, holding.venueId, holding.itemId))
				continue;
			World::Order order;
			order.ownerKind = Kind::Employer;
			order.ownerId = economy.regionId;
			order.venueId = holding.venueId;
			order.itemId = holding.itemId;
			order.side = Side::Sell;
			order.limit = *floor;
			order.totes = holding.available - held;

			// A refusal sells nothing and leaves the totes where they were, for the next turn.
			(void)Post(world, rules, std::move(order), Remainder::Returned);
		}
		Gained(registry, rules, economy, before);
	}
}


// The markup over the ask a good's broker posts at its target stock.
std::int64_t MarkedUp(const Good &good, int spreadBps, double markup)
{
	const std::int64_t reference =
	    CurvePrice(good, 2 * good.target - Rung(good), spreadBps, Side::Sell);
	const double limit = std::floor(static_cast<double>(reference) * markup);
	return Jettison::Math::SaturatingCast<std::int64_t>(limit);
}


// Its batches' wages again, which an employer keeps back as it buys, so that nothing it buys stops
// them.
std::int64_t WagesKept(const World::Production &production)
{
	std::int64_t wages = 0;
	for (const World::Batch &batch : production.batches)
		wages += batch.wages;
	return wages;
}


// The region's owner of the kind buys up to the totes of the item at the venue, at up to the limit and
// within the credits it may spend and its warehouse's room, walking the asks; what does not fill at
// once goes back, so its bid never rests. The totes it bought.
std::uint64_t BuyTotes(
    SimWorld &world, const Rules &rules, Kind kind, const std::string &regionId,
    const std::string &venueId, const std::string &itemId, std::uint64_t wanted, std::int64_t limit,
    std::int64_t credits)
{
	const entt::entity owner = rules.identities.Require(kind, regionId);
	const std::optional<std::int64_t> perTote =
	    PerTote(limit, rules.unitsPerTote.at(itemId), rules.feeBps);
	if (!perTote || credits < 0)
		return 0;
	const std::uint64_t held = Available(world.Registry(), owner, venueId, itemId);
	const std::uint64_t affordable =
	    *perTote > 0 ? static_cast<std::uint64_t>(credits / *perTote) : Core::kMaxWarehouseTotes;
	const std::uint64_t totes = std::min({wanted, affordable, Core::kMaxWarehouseTotes - held});
	if (totes == 0)
		return 0;
	World::Order order;
	order.ownerKind = kind;
	order.ownerId = regionId;
	order.venueId = venueId;
	order.itemId = itemId;
	order.side = Side::Buy;
	order.limit = limit;
	order.totes = totes;
	return Post(world, rules, std::move(order), Remainder::Returned).filled;
}


// Whether the employer is done buying for the batch of the row: it holds all its inputs, on the ground
// or on their way there, past what the rows before claim, or has bought what it lacks, all at once. It
// buys only when the asks resting at the venue now supply all of it, and that with their fees, the
// wages of the runs it makes possible and the haul both ways (L128) costs no more than those runs'
// output fetches now from the bids there at or over its sale floor, net of fees, past what the runs it
// holds every input of already would take, keeping back the wages of the batches under way and the
// batch's own. So an input never waits on a deeper book, and what it
// spends on a batch is covered by a sale it could make.
bool Bought(
    SimWorld &world, const Rules &rules, const Economy &economy, const Row &row,
    const World::Batch &batch, std::int64_t floor, const TotesAt &claimed, std::int64_t wages)
{
	entt::registry &registry = world.Registry();
	const std::uint64_t step = world.Clock().Step();
	const entt::entity employer = rules.identities.Require(Kind::Employer, economy.regionId);
	const entt::entity account = rules.identities.Require(Kind::EmployerAccount, economy.regionId);
	const auto &production = registry.get<const World::Production>(employer);
	std::vector<std::pair<std::string, std::uint64_t>> lacking;

	// The batch's runs, and those of them it holds every input of already.
	const std::uint64_t perRun = row.pRecipe->outputs.front().totes;
	const std::uint64_t runs = batch.totes / perRun;
	std::uint64_t ready = runs;
	for (const Content::ItemTotes &input : InputsOf(row, batch))
	{
		const auto before = claimed.find({row.venueId, input.itemId});
		const std::uint64_t used = before == claimed.end() ? 0 : before->second;
		const std::uint64_t held = Available(registry, employer, row.venueId, input.itemId) +
		                           Kept(production, row.venueId, input.itemId);
		if (held < used + input.totes)
			lacking.emplace_back(input.itemId, used + input.totes - std::max(held, used));
		if (input.totes > 0)
			ready = std::min(ready, (held - std::min(held, used)) / (input.totes / runs));
	}
	if (lacking.empty())
		return true;

	// Each lacking input's walk of the asks, the limit of the dearest it takes, and what a buy at that
	// limit reserves.
	std::vector<std::int64_t> limits;
	std::int64_t cost = 0;
	__int128 reserved = 0;
	const std::uint64_t outputs = (runs - ready) * perRun;
	double hauled = World::BaseWorth(*rules.pContent, row.itemId, outputs);
	for (const auto &[itemId, totes] : lacking)
	{
		const double units = rules.unitsPerTote.at(itemId);
		const Walked bought = Walk(
		    Makers(registry, row.venueId, itemId, Side::Buy, step), Side::Buy,
		    std::numeric_limits<std::int64_t>::max(), totes, units, rules.feeBps);
		const std::optional<std::int64_t> perTote = PerTote(bought.limit, units, rules.feeBps);
		if (bought.totes < totes || !perTote || bought.credits > Core::kMaxCredits - cost)
			return false;
		limits.push_back(bought.limit);
		cost += bought.credits;
		hauled += World::BaseWorth(*rules.pContent, itemId, totes);
		reserved += static_cast<__int128>(*perTote) * totes;
	}
	const std::vector<const World::Order *> bids =
	    Makers(registry, row.venueId, row.itemId, Side::Sell, step);
	const auto fetched = [&](std::uint64_t totes)
	{
		return Walk(bids, Side::Sell, floor, totes, rules.unitsPerTote.at(row.itemId), rules.feeBps)
		    .credits;
	};
	const std::int64_t added = fetched(batch.totes) - fetched(ready * perRun);
	const std::int64_t wagesAdded = Jettison::Math::MulDiv(
	                                    batch.wages, static_cast<std::int64_t>(runs - ready),
	                                    static_cast<std::int64_t>(runs), Jettison::Math::Round::Up)
	                                    .value_or(batch.wages);
	const std::int64_t spendable =
	    registry.get<const World::Account>(account).balance - wages - batch.wages;
	const std::int64_t haul = World::ChargeOf(
	    hauled,
	    registry.get<const World::Fees>(rules.identities.Require(Kind::Market, row.venueId)).haulBps);
	if (cost > added - wagesAdded - haul || reserved > spendable)
		return false;

	// A buy short of its walk is one its warehouse is too full for, which a later sale makes room in.
	for (std::size_t at = 0; at < lacking.size(); ++at)
		(void)BuyTotes(
		    world, rules, Kind::Employer, economy.regionId, row.venueId, lacking[at].first,
		    lacking[at].second, limits[at],
		    registry.get<const World::Account>(account).balance - wages);
	return true;
}


// Each employer buys what its ranks' upkeep, its plants and its server farms lack at its region's
// venue, at up to ranks.upkeepMarkup over the ask, with what it holds over the wages it owes; and then
// what its recipes' next batches lack at their venues (Bought), as many batches as it keeps the inputs
// of and a later one only once those before lack nothing: the planned batch's inputs, or fewer of its
// runs while the asks there lack those or the bids do not pay for them, down to one. A broker's ladder
// shows half its target stock at a time, so a batch bigger than that is started smaller rather than
// never.
void Supply(SimWorld &world, const Rules &rules)
{
	ZoneScopedN("Manifest.Trade.Supply");
	entt::registry &registry = world.Registry();
	for (const Economy &economy : rules.economies)
	{
		const entt::entity employer = rules.identities.Require(Kind::Employer, economy.regionId);
		const std::int64_t wages = WagesKept(registry.get<const World::Production>(employer));

		// What the uses and the rows before have of what is held, so two do not count one tote.
		TotesAt claimed = KeptFor(
		    rules, economy,
		    {UpkeepUses(registry, rules, economy), PlantUses(registry, rules, economy)});
		for (const auto &[key, totes] : claimed)
		{
			const auto &[venueId, itemId] = key;
			const std::uint64_t held =
			    Available(registry, employer, venueId, itemId) +
			    Kept(registry.get<const World::Production>(employer), venueId, itemId);
			if (held < totes)
				(void)BuyTotes(
				    world, rules, Kind::Employer, economy.regionId, venueId, itemId, totes - held,
				    MarkedUp(
				        *GoodAt(rules, venueId, itemId), rules.spreadBps,
				        rules.pContent->tuning.ranks.upkeepMarkup),
				    Funds(registry, rules, economy) - wages);
		}
		if (std::ranges::none_of(economy.made, [](const Row &row) { return row.pRecipe != nullptr; }))
			continue;
		const int paidBps = PaidBps(registry, rules, economy.regionId);
		const std::int64_t before = Funds(registry, rules, economy);
		for (const Row &row : economy.made)
		{
			const std::optional<World::Batch> planned = Plan(rules, row);
			const std::optional<std::int64_t> floor = SaleFloor(rules, row.itemId, paidBps);
			if (row.pRecipe == nullptr || !planned || !floor ||
			    !Workable(registry, rules, economy.regionId, row))
				continue;
			const std::uint64_t most = planned->totes / row.pRecipe->outputs.front().totes;
			bool whole = true;
			for (std::uint64_t batches = BatchesKept(registry, rules, economy, row, *planned);
			     batches > 0; --batches)
			{
				std::uint64_t runs = whole ? most : 0;
				for (; runs > 0; --runs)
					if (const std::optional<World::Batch> batch =
					        AtWage(Plan(rules, row, runs), paidBps);
					    batch && Bought(world, rules, economy, row, *batch, *floor, claimed, wages))
						break;
				whole = runs == most;
				for (const Content::ItemTotes &input : InputsOf(row, *planned))
					claimed[{row.venueId, input.itemId}] += input.totes;
			}
		}
		Gained(registry, rules, economy, before);
	}
}


// The households buy the items whole totes at a time, enough for the shortfall in the items' unit,
// within their funds and their warehouse's room: the cheapest ask resting among them first, then the
// next, as the matcher takes them, best price first and then oldest, those whose expiry has come left
// out; each item's at up to the markup over the ask its broker posts at its target stock (D-102),
// spending no more than the most given. With none given they are a need's: what their funds fall short
// of its totes is borrowed from the region's creditors, as far as those lend (L30). Nothing of their
// bids rests.
void Buy(
    SimWorld &world, const Rules &rules, const Economy &economy, std::span<const std::string> items,
    double shortfall, double markup, std::optional<std::int64_t> most)
{
	entt::registry &registry = world.Registry();
	const entt::entity account = rules.identities.Require(Kind::HouseholdAccount, economy.regionId);

	// An ask they may take, copied, for a buy changes the book: its limit, place in time, totes and
	// item.
	struct Rung
	{
		std::int64_t limit{0};
		std::uint64_t sequence{0};
		std::uint64_t totes{0};
		const std::string *pItem{nullptr};
	};
	std::vector<Rung> rungs;
	for (const std::string &itemId : items)
	{
		const Good *pGood = GoodAt(rules, economy.venueId, itemId);
		if (!pGood)
			continue;
		const std::int64_t capped = MarkedUp(*pGood, rules.spreadBps, markup);
		for (const World::Order *pAsk :
		     Makers(registry, economy.venueId, itemId, Side::Buy, world.Clock().Step()))
			if (pAsk->limit <= capped)
				rungs.push_back({pAsk->limit, pAsk->sequence, pAsk->remaining, &itemId});
	}
	std::ranges::sort(rungs, {}, [](const Rung &rung) { return std::pair{rung.limit, rung.sequence}; });
	const std::int64_t start = registry.get<const World::Account>(account).balance;
	for (const Rung &rung : rungs)
	{
		if (shortfall <= 0.0)
			break;
		const double unitsPerTote = rules.unitsPerTote.at(*rung.pItem);
		const double wanted =
		    std::min(std::ceil(shortfall / unitsPerTote), static_cast<double>(rung.totes));
		std::int64_t credits = registry.get<const World::Account>(account).balance;
		if (most)
			credits = std::min(credits, *most - (start - credits));
		else if (const std::optional<std::int64_t> perTote =
		             PerTote(rung.limit, unitsPerTote, rules.feeBps);
		         perTote && *perTote > 0)
		{
			const std::int64_t reach = Jettison::Math::SaturatingAdd(
			    credits, CreditRoom(registry, rules.identities, economy.regionId));
			const auto totes =
			    static_cast<std::int64_t>(std::min(wanted, static_cast<double>(reach / *perTote)));
			if (const std::int64_t lacking = totes * *perTote - credits;
			    lacking > 0 &&
			    Borrow(world, rules.identities, economy.regionId, Kind::HouseholdAccount, lacking))
				credits += lacking;
		}
		const std::uint64_t bought = BuyTotes(
		    world, rules, Kind::Household, economy.regionId, economy.venueId, *rung.pItem,
		    static_cast<std::uint64_t>(wanted), rung.limit, credits);
		shortfall -= static_cast<double>(bought) * unitsPerTote;
	}
}


// What the households consume of the quantity, in the items' unit, from what is opened and then whole
// totes brought down to them, opened in turn, in the items' order: all of it when they hold enough,
// exactly.
double Consume(
    SimWorld &world, World::Pantry &pantry, const Rules &rules, const Economy &economy,
    std::span<const std::string> items, double quantity)
{
	double left = quantity;
	for (const std::string &itemId : items)
	{
		const auto held = std::ranges::find(pantry.store, itemId, &World::Hauled::itemId);
		std::uint64_t none = 0;
		std::uint64_t &ground = held == pantry.store.end() ? none : held->ground;
		const std::uint64_t before = ground;
		left = Eaten(
		    pantry, itemId, rules.unitsPerTote.at(itemId), left,
		    [&ground]
		    {
			    if (ground == 0)
				    return false;
			    --ground;
			    return true;
		    });
		if (ground < before)
			world.Events().Emit(Consumed{itemId, before - ground, economy.venueId});
	}
	World::Settled(pantry.store);
	return left <= 0.0 ? quantity : quantity - left;
}


// The span a need's pressure is its unmet share smoothed over (D-102): an hour, the user's, so a
// shortage raises what households pay within a few intervals.
constexpr double kPressureSeconds = 3'600.0;


// The markup a region's households pay at most for an optional good: its bucket's premium, or as much
// as the tuning lets a good banned at their venue climb to (L120), which only smugglers bring.
double MostMarkup(const entt::registry &registry, const Rules &rules, const Row &row)
{
	const double premium = 1.0 + row.premium;
	return BannedAt(registry, rules, row.venueId, row.itemId)
	           ? std::max(premium, rules.pContent->tuning.customs.wantedMarkup)
	           : premium;
}


// The optional goods' prices at a region's venue, by its wanted rows, at the most its households would
// pay.
std::vector<double> WantedPrices(
    const entt::registry &registry, const Rules &rules, const Economy &economy)
{
	std::vector<double> prices;
	for (const Row &row : economy.wanted)
	{
		const Good *pGood = GoodAt(rules, economy.venueId, row.itemId);
		JETTISON_VERIFY(pGood != nullptr);
		prices.push_back(
		    Decimal::FromRaw(MarkedUp(*pGood, rules.spreadBps, MostMarkup(registry, rules, row)))
		        .ToDouble());
	}
	return prices;
}


// What a day of the optional goods a region wants costs, at the prices given.
double WantedCost(const Economy &economy, std::span<const double> prices)
{
	double cost = 0.0;
	for (std::size_t at = 0; at < prices.size(); ++at)
		cost += prices[at] * economy.wanted[at].perDay;
	return cost;
}


// What a day of the essentials of the people given costs at a region's venue, each need at the ask of
// its cheapest good there.
double EssentialsCost(const Rules &rules, const Economy &economy, double population)
{
	double cost = 0.0;
	for (const Need &need : rules.needs)
	{
		std::optional<double> cheapest;
		for (const std::string &itemId : need.items)
			if (const Good *pGood = GoodAt(rules, economy.venueId, itemId))
			{
				const double ask = Decimal::FromRaw(MarkedUp(*pGood, rules.spreadBps, 1.0)).ToDouble();
				if (!cheapest || ask < *cheapest)
					cheapest = ask;
			}
		cost += cheapest.value_or(0.0) * need.perThousandPerDay * population / 1'000.0;
	}
	return cost;
}


// Whether a region's people would buy more with a basic income (L80, L91): a class of them cannot
// afford all the optional goods it wants, or together they hold less than a day of their essentials,
// which those who can pay for those who cannot. A region with no venue wants none.
bool Wanting(
    const entt::registry &registry, const Rules &rules, const Economy &economy,
    const World::Pantry &pantry, double population)
{
	if (economy.venueId.empty())
		return false;
	const double cost = WantedCost(economy, WantedPrices(registry, rules, economy));
	const std::vector<Content::PopulationClass> &classes = rules.pContent->tuning.classes;
	const double spendPerDay = rules.pContent->tuning.happiness.spendPerDay;
	double funds = 0.0;
	for (std::size_t at = 0; at < classes.size(); ++at)
	{
		if (Afforded(spendPerDay * pantry.classes[at].funds, cost * classes[at].people) < 1.0)
			return true;
		funds += pantry.classes[at].funds;
	}
	return funds < EssentialsCost(rules, economy, population);
}


// The optional goods a region's classes buy in the days given (L80): each class its people's share of
// what the region would have, or as much of it as it will spend on at the most they would pay, whatever
// the essentials' state; and what each then owns. The goods are bought together, and each class pays
// for what it asked for, so they spend together no more than leaves each within its allowance: its
// tenth of its funds a day, earned through the interval, and what it saved of it before, up to the
// tuning's days of it. A tote dearer waits on the shelf for their savings. A region that wants none is
// content with what it has.
void Furnish(
    const entt::registry &registry, const Rules &rules, const Economy &economy, World::Pantry &pantry,
    double days, const std::function<double()> &balance,
    const std::function<double(std::span<const std::string>, double, double, std::int64_t)> &consume)
{
	const Content::HappinessTuning &tuning = rules.pContent->tuning.happiness;
	const std::vector<Content::PopulationClass> &classes = rules.pContent->tuning.classes;
	const std::vector<double> prices = WantedPrices(registry, rules, economy);
	const double cost = WantedCost(economy, prices);
	std::vector<double> afforded;
	std::vector<double> asked;
	for (std::size_t at = 0; at < classes.size(); ++at)
	{
		afforded.push_back(
		    Afforded(tuning.spendPerDay * pantry.classes[at].funds, cost * classes[at].people));
		asked.push_back(classes[at].people * afforded.back());
	}
	const double share = std::accumulate(asked.begin(), asked.end(), 0.0);
	std::vector<double> allowance;
	std::vector<double> funds;
	double most = std::numeric_limits<double>::max();
	for (std::size_t at = 0; at < classes.size(); ++at)
	{
		const World::ClassHome &home = pantry.classes[at];
		funds.push_back(home.funds);
		allowance.push_back(std::min(home.funds, home.saved + tuning.spendPerDay * home.funds * days));
		if (asked[at] > 0.0)
			most = std::min(most, allowance[at] * share / asked[at]);
	}
	const double before = balance();
	double had = 0.0;
	for (std::size_t at = 0; at < prices.size() && share > 0.0; ++at)
	{
		const Row &row = economy.wanted[at];
		const double required = row.perDay * days * share;
		const auto left = static_cast<std::int64_t>(std::max(0.0, most - (before - balance())));
		had += prices[at] * row.perDay *
		       (consume(std::span{&row.itemId, 1}, required, MostMarkup(registry, rules, row), left) /
		        required);
	}
	PayTogether(pantry.classes, asked, before - balance());
	const double supplied = cost > 0.0 ? had / cost : 1.0;
	for (std::size_t at = 0; at < classes.size(); ++at)
	{
		World::ClassHome &home = pantry.classes[at];
		home.saved = std::clamp(
		    allowance[at] - (funds[at] - home.funds), 0.0,
		    std::min(home.funds, tuning.saveDays * tuning.spendPerDay * home.funds));
		home = Furnished(home, afforded[at] * supplied, days, tuning);
	}
}


// The share of the variety need's staples the venue's broker has an ask for that its people could take
// at the step, 0 where the tuning names no such need: asked before any of them shops.
double Offered(
    const entt::registry &registry, const Rules &rules, const std::string &venueId, std::uint64_t step)
{
	const auto need =
	    std::ranges::find(rules.needs, rules.pContent->tuning.happiness.varietyNeedId, &Need::needId);
	if (need == rules.needs.end() || need->items.empty())
		return 0.0;
	const auto offered = [&](const std::string &itemId)
	{
		return std::ranges::any_of(
		    World::Listing(registry, venueId, itemId),
		    [&](entt::entity entity)
		    {
			    const auto &order = registry.get<const World::Order>(entity);
			    return order.side == Side::Sell && order.ownerKind == Kind::Broker && Live(order, step);
		    });
	};
	return static_cast<double>(std::ranges::count_if(need->items, offered)) /
	       static_cast<double>(need->items.size());
}


// Each region's households' interval: what they have earned, by class; every need's fresh requirement,
// scaled by the population and the interval, less what a colony's terraformed world meets itself (L90),
// bought and consumed in the needs' order; the optional goods; then the region's health, from what
// went unmet, and its happiness, from what its classes own and what is on sale, which the work rate
// reads from the next step.
void Households(SimWorld &world, const Rules &rules)
{
	ZoneScopedN("Manifest.Trade.Households");
	entt::registry &registry = world.Registry();
	for (const Economy &economy : rules.economies)
	{
		const entt::entity regionEntity = rules.identities.Require(Kind::Region, economy.regionId);
		const double population = registry.get<const World::Region>(regionEntity).population;
		const entt::entity household = rules.identities.Require(Kind::Household, economy.regionId);
		std::vector<NeedMet> met;
		World::Pantry pantry = registry.get<const World::Pantry>(household);
		const Content::TuningDefinition &tuning = rules.pContent->tuning;
		const std::vector<Content::PopulationClass> &classes = tuning.classes;
		JETTISON_VERIFY(pantry.classes.size() == classes.size());
		const entt::entity account = rules.identities.Require(Kind::HouseholdAccount, economy.regionId);
		const auto balance = [&]
		{ return static_cast<double>(registry.get<const World::Account>(account).balance); };
		std::vector<double> people;
		double funds = 0.0;
		for (std::size_t at = 0; at < classes.size(); ++at)
		{
			people.push_back(classes[at].people);
			funds += pantry.classes[at].funds;
		}

		// What came since the last interval, its wages, is earned, and what went, paid by everyone.
		if (balance() >= funds)
			Earn(pantry.classes, classes, balance() - funds);
		else
			PayTogether(pantry.classes, people, funds - balance());

		// The basic income, as far as the treasury has it, to everyone alike: an AI governor's only
		// from what it holds over its reserve (D-175).
		if (const World::Region &region = registry.get<const World::Region>(regionEntity);
		    region.basicIncomeOn && region.basicIncome > 0)
		{
			Ledger ledger{registry, rules.identities};
			World::Account &treasury = ledger.Account(Kind::PublicAccount, economy.regionId);
			std::int64_t spare = treasury.balance;
			if (const entt::entity governor =
			        rules.identities.Find(Kind::Organisation, region.governorId);
			    governor != entt::null &&
			    registry.get<const World::Organisation>(governor).principalId.empty())
				spare -=
				    static_cast<std::int64_t>(std::ceil(population * rules.wageTax.reservePerPerson));
			const std::int64_t paid = std::clamp<std::int64_t>(
			    BasicIncomeDue(
			        region.basicIncome, population, world.Clock().Step() / rules.turnSteps,
			        rules.intervalSeconds / kSecondsPerDay),
			    0, std::max<std::int64_t>(spare, 0));
			if (ledger.Credit(Kind::HouseholdAccount, economy.regionId, paid))
			{
				treasury.balance -= paid;
				ledger.Commit();
				for (std::size_t at = 0; at < classes.size(); ++at)
					pantry.classes[at].funds += static_cast<double>(paid) * classes[at].people;
			}
		}
		double variety = 0.0;
		if (population > 0.0 && !economy.venueId.empty())
		{
			variety = Offered(registry, rules, economy.venueId, world.Clock().Step());
			const double days = rules.intervalSeconds / kSecondsPerDay;

			// What they have of the goods, on the ground, on its way down and waiting to be: enough for
			// haulage.pantryHours, as what they buy now takes up to two rounds to reach them (L49).
			const auto have = [&](std::span<const std::string> items)
			{
				double held = 0.0;
				for (const std::string &itemId : items)
				{
					const auto opened =
					    std::ranges::find(pantry.opened, itemId, &World::Opened::itemId);
					const auto stored = std::ranges::find(pantry.store, itemId, &World::Hauled::itemId);
					const std::uint64_t totes =
					    Available(registry, household, economy.venueId, itemId) +
					    (stored == pantry.store.end() ? 0 : stored->ground + stored->moving);
					held += (opened == pantry.opened.end() ? 0.0 : opened->quantity) +
					        static_cast<double>(totes) * rules.unitsPerTote.at(itemId);
				}
				return held;
			};
			const double kept =
			    std::max(1.0, tuning.haulage.pantryHours * kSecondsPerHour / rules.intervalSeconds);
			const auto consume = [&](std::span<const std::string> items, double required, double markup,
			                         std::optional<std::int64_t> most)
			{
				if (const double held = have(items); held < required * kept)
					Buy(world, rules, economy, items, required * kept - held, markup, most);
				return Consume(world, pantry, rules, economy, items, required);
			};
			const double smoothing = std::min(1.0, rules.intervalSeconds / kPressureSeconds);
			const double before = balance();

			// What their world meets of each need itself, as their colony has terraformed it (L90).
			std::uint64_t terraformed = 0;
			for (const auto [entity, colony] : registry.view<const World::Colony>().each())
				if (colony.regionId == economy.regionId && colony.phase == World::ColonyPhase::Founded)
					terraformed = colony.terraformedDays;
			for (const Need &need : rules.needs)
			{
				const double required =
				    need.perThousandPerDay * population / 1'000.0 * days *
				    (1.0 - Content::Relieved(tuning.colony.terraforming, need.needId, terraformed));
				if (required <= 0.0)
					continue;
				auto unmet = std::ranges::find(pantry.unmet, need.needId, &World::Unmet::needId);
				const double pressure = unmet == pantry.unmet.end() ? 0.0 : unmet->pressure;

				// From the ask at the target when fed to the curve's ceiling when starving, or with
				// nothing left in store: what they buy is hours from them, so they bid before they go
				// short.
				const double wanted =
				    std::max(pressure, 1.0 - std::min(1.0, have(need.items) / (required * kept)));
				const double consumed = consume(
				    need.items, required, 1.0 + static_cast<double>(Core::kCurveCeiling - 1) * wanted,
				    std::nullopt);
				met.push_back({need.weight, required, consumed, need.healthLost});
				if (consumed < required && unmet == pantry.unmet.end())
					unmet = pantry.unmet.insert(
					    std::ranges::lower_bound(pantry.unmet, need.needId, {}, &World::Unmet::needId),
					    {need.needId, 0.0, 0.0});
				if (unmet == pantry.unmet.end())
					continue;
				unmet->quantity += required - consumed;
				unmet->pressure = std::clamp(
				    pressure + smoothing * ((required - consumed) / required - pressure), 0.0, 1.0);
			}
			PayTogether(pantry.classes, people, before - balance());
			Furnish(registry, rules, economy, pantry, days, balance, consume);
		}
		pantry.severity = Severity(met);
		if (pantry.severity > 0.0)
			++pantry.shortIntervals;
		registry.replace<World::Pantry>(household, pantry);

		// No one there, no one the sicker or the sadder.
		if (met.empty())
			continue;
		World::Region region = registry.get<const World::Region>(regionEntity);
		const auto &knowledge = registry.get<const World::Knowledge>(regionEntity);
		double happiness = Contentment(pantry.classes, classes, variety, tuning.happiness);
		for (const Content::RankedSkill &skill : tuning.ranks.skills)
			if (const World::SkillRank *pKnown = World::Find(knowledge, skill.skillId))
				happiness += skill.happinessPerRank * pKnown->rank *
				             KeptShare(*pKnown, rules.pContent->tuning.ranks);
		if (const auto *pGrid = registry.try_get<const World::Grid>(regionEntity))
			happiness -= tuning.power.happiness * (1.0 - pGrid->households);
		const double overworked = Overworked(region.quotaBps, tuning.overwork);
		region.fatigue = Wearied(
		    region.fatigue, overworked, rules.intervalSeconds / kSecondsPerDay, tuning.overwork);
		const Condition condition = Updated(
		    {region.health, region.happiness},
		    HealthLost(met) + tuning.overwork.health * region.fatigue,
		    happiness - tuning.overwork.happiness * overworked, rules.intervalSeconds / kSecondsPerHour,
		    rules.condition);
		region.health = condition.health;
		region.happiness = condition.happiness;
		registry.replace<World::Region>(regionEntity, std::move(region));
	}
}


// Whether the sender directs the governor of the region named: Succeeded, or why not.
Result Directs(
    const entt::registry &registry, const Rules &rules, const Actor &actor, const std::string &regionId)
{
	const entt::entity entity = rules.identities.Find(Kind::Region, regionId);
	if (entity == entt::null)
		return Result::UnknownTarget;
	const std::optional<std::string_view> director =
	    World::DirectorOf(registry, rules.identities, registry.get<const World::Region>(entity));
	return !director || director->empty() || *director != actor.id ? Result::NotAuthorised
	                                                               : Result::Succeeded;
}


// SetQuota, from the principal directing the region's governor, checked before it writes.
Result QuotaSet(SimWorld &world, const Rules &rules, const Actor &actor, const SetQuota &set)
{
	if (const Result directs = Directs(world.Registry(), rules, actor, set.regionId);
	    directs != Result::Succeeded)
		return directs;
	if (set.quotaBps < Core::kWholeBps)
		return Result::InvalidQuantity;
	if (set.quotaBps > rules.pContent->tuning.overwork.maxBps)
		return Result::RateTooHigh;
	world.Registry().get<World::Region>(rules.identities.Require(Kind::Region, set.regionId)).quotaBps =
	    set.quotaBps;
	return Result::Succeeded;
}


// SetMinimumWage, from the principal directing the region's governor, checked before it writes.
Result MinimumWageSet(
    SimWorld &world, const Rules &rules, const Actor &actor, const SetMinimumWage &set)
{
	if (const Result directs = Directs(world.Registry(), rules, actor, set.regionId);
	    directs != Result::Succeeded)
		return directs;
	if (set.wageBps < Core::kWholeBps)
		return Result::InvalidQuantity;
	if (set.wageBps > rules.pContent->tuning.economy.minimumWage.mostBps)
		return Result::RateTooHigh;
	world.Registry()
	    .get<World::Region>(rules.identities.Require(Kind::Region, set.regionId))
	    .minimumWageBps = set.wageBps;
	return Result::Succeeded;
}


// SetWageTax, from the principal directing the region's governor, checked before it writes.
Result WageTaxSet(SimWorld &world, const Rules &rules, const Actor &actor, const SetWageTax &set)
{
	entt::registry &registry = world.Registry();
	if (const Result directs = Directs(registry, rules, actor, set.regionId);
	    directs != Result::Succeeded)
		return directs;
	World::Region &region =
	    registry.get<World::Region>(rules.identities.Require(Kind::Region, set.regionId));
	if (set.rateBps < rules.wageTax.minBps)
		return Result::InvalidQuantity;
	if (set.rateBps > rules.wageTax.maxBps)
		return Result::RateTooHigh;
	region.wageTaxBps = set.rateBps;
	return Result::Succeeded;
}


// SetBasicIncome, from the principal directing the region's governor, checked before it writes.
Result BasicIncomeSet(
    SimWorld &world, const Rules &rules, const Actor &actor, const SetBasicIncome &set)
{
	if (const Result directs = Directs(world.Registry(), rules, actor, set.regionId);
	    directs != Result::Succeeded)
		return directs;
	if (set.perThousand < 0)
		return Result::InvalidQuantity;
	if (set.perThousand > rules.pContent->tuning.economy.basicIncome.most)
		return Result::RateTooHigh;
	World::Region &region =
	    world.Registry().get<World::Region>(rules.identities.Require(Kind::Region, set.regionId));
	region.basicIncomeOn = set.enabled;
	region.basicIncome = set.perThousand;
	return Result::Succeeded;
}


// Each AI governor's wage-tax rate steered towards its budget as the day's last step ends (D-120),
// the regions in the scenario's order: up a step while its treasury holds less than its commitments,
// down one while it holds more than the surplus share of them, within the bounds. And its basic income
// (D-145), towards its people working at their full rate, from what its treasury holds over its
// commitments, so that the two never pull against each other (L91). And its minimum wage (D-178),
// before the day's figures it goes by are halved (Strike).
void Steer(SimWorld &world, const Rules &rules)
{
	entt::registry &registry = world.Registry();
	const Content::WageTaxTuning &rule = rules.wageTax;
	for (const Economy &economy : rules.economies)
	{
		World::Region &region =
		    registry.get<World::Region>(rules.identities.Require(Kind::Region, economy.regionId));
		const entt::entity governor = rules.identities.Find(Kind::Organisation, region.governorId);
		if (governor == entt::null)
			continue;
		const std::string &principalId = registry.get<const World::Organisation>(governor).principalId;

		// Its minimum wage, which one of the world's own traders steers as the AI does.
		const entt::entity principal = rules.identities.Find(Kind::Principal, principalId);
		if (principalId.empty() ||
		    (principal != entt::null && registry.get<const World::Principal>(principal).npc))
		{
			const auto &production = registry.get<const World::Production>(
			    rules.identities.Require(Kind::Employer, economy.regionId));
			region.minimumWageBps = SteeredMinimumWage(
			    region.minimumWageBps, region.happiness, production.recentGains, production.recentWages,
			    rules.pContent->tuning.economy.minimumWage);
		}
		if (!principalId.empty())
			continue;
		const auto treasury =
		    static_cast<double>(registry
		                            .get<const World::Account>(
		                                rules.identities.Require(Kind::PublicAccount, economy.regionId))
		                            .balance);
		const double commitments = region.population * rule.reservePerPerson;
		if (treasury < commitments)
			region.wageTaxBps += rule.stepBps;
		else if (
		    treasury * static_cast<double>(Core::kWholeBps) >
		    commitments * static_cast<double>(rule.surplusBps))
			region.wageTaxBps -= rule.stepBps;
		region.wageTaxBps = std::clamp(region.wageTaxBps, rule.minBps, rule.maxBps);
		region.basicIncome = SteeredIncome(
		    region.basicIncomeOn ? region.basicIncome : 0,
		    WorkRate(region.health, region.happiness, rules.condition),
		    Wanting(
		        registry, rules, economy,
		        registry.get<const World::Pantry>(
		            rules.identities.Require(Kind::Household, economy.regionId)),
		        region.population),
		    treasury - commitments, region.population, rules.pContent->tuning.economy.basicIncome);
		region.basicIncomeOn = region.basicIncome > 0;
	}
}


// Each region's workers judging their employer as the day's last step ends (D-178): unhappy, and paid
// little of what it gained of late, they strike from the next step. The raise they win is for the
// batches begun after it, so it is written as the strike is called, none being begun until it ends.
void Strike(SimWorld &world, const Rules &rules)
{
	entt::registry &registry = world.Registry();
	const Content::StrikeTuning &rule = rules.pContent->tuning.economy.strikes;
	const std::uint64_t next = world.Clock().Step() + 1;
	for (const Economy &economy : rules.economies)
	{
		const auto &region =
		    registry.get<const World::Region>(rules.identities.Require(Kind::Region, economy.regionId));
		auto &production =
		    registry.get<World::Production>(rules.identities.Require(Kind::Employer, economy.regionId));
		if (next == production.strikeEndsStep)
			world.Events().Emit(
			    World::Activity{.what = "strike-ended", .companyId = {}, .placeId = economy.regionId});
		const std::int64_t gains = production.recentGains;
		const std::int64_t wages = production.recentWages;
		production.recentGains /= 2;
		production.recentWages /= 2;
		const int paidBps = World::PaidBps(region, production);
		if (wages <= 0 || region.happiness >= rule.happinessBelow || paidBps >= rule.mostBps ||
		    next < production.strikeEndsStep + rule.restDays * rules.daySteps ||
		    static_cast<double>(gains) * static_cast<double>(Core::kWholeBps) <
		        static_cast<double>(wages) * rule.gainsBps)
			continue;
		production.wageBps = std::min(paidBps + rule.raiseBps, rule.mostBps);
		production.strikeEndsStep = next + rule.days * rules.daySteps;
		world.Events().Emit(
		    World::Activity{
		        .what = "strike",
		        .companyId = {},
		        .placeId = economy.regionId,
		        .seconds = static_cast<double>(rule.days * kSecondsPerDay)});
	}
}


// The quantity of the item, in its unit, the region's employer uses up of it: from what it has opened,
// and then from totes it opens of those landed in its store from the region's venue (L128).
double UseUp(
    SimWorld &world, const Rules &rules, const Economy &economy, const std::string &itemId,
    double quantity)
{
	entt::registry &registry = world.Registry();
	const auto perTote = rules.unitsPerTote.find(itemId);
	if (perTote == rules.unitsPerTote.end())
		return 0.0;
	World::Production &production =
	    registry.get<World::Production>(rules.identities.Require(Kind::Employer, economy.regionId));
	std::vector<World::Opened> &opened = production.opened;
	auto at = std::ranges::lower_bound(opened, itemId, {}, &World::Opened::itemId);
	if (at == opened.end() || at->itemId != itemId)
		at = opened.insert(at, {itemId, 0.0});
	if (const World::Hauled *pStored = World::FindHauled(production.store, economy.venueId, itemId);
	    at->quantity < quantity && pStored != nullptr && pStored->ground > 0)
	{
		const std::uint64_t taken = std::min(
		    Jettison::Math::SaturatingCast<std::uint64_t>(
		        std::ceil((quantity - at->quantity) / perTote->second)),
		    pStored->ground);
		World::HauledAt(production.store, economy.venueId, itemId).ground -= taken;
		World::Settled(production.store);
		world.Events().Emit(Consumed{itemId, taken, economy.venueId});
		at->quantity += static_cast<double>(taken) * perTote->second;
	}
	const double used = std::min(at->quantity, quantity);
	at->quantity -= used;
	if (at->quantity <= 0.0)
		opened.erase(at);
	return used;
}


// What the upkeep of the skill's rank takes a day, by its project's inputs in their order: a share of
// each, less what is recycled; none for a skill with no upkeep.
std::vector<Use> UpkeepOf(
    const Rules &rules, const World::Knowledge &knowledge, const World::SkillRank &skill)
{
	const auto taught = rules.taughtBy.find(std::pair{skill.skillId, skill.rank});
	if (taught == rules.taughtBy.end())
		return {};
	const Content::RanksTuning &ranks = rules.pContent->tuning.ranks;
	const auto recycling = static_cast<std::size_t>(World::RankOf(knowledge, ranks.recyclingSkill));
	const double recycled = recycling == 0 || ranks.recycled.empty()
	                            ? 0.0
	                            : ranks.recycled[std::min(recycling, ranks.recycled.size()) - 1];
	std::vector<Use> uses;
	for (const Content::ItemTotes &input : taught->second->inputs)
	{
		const auto units = rules.unitsPerTote.find(input.itemId);
		const bool back =
		    std::ranges::find(ranks.recycledItems, input.itemId, &Content::ItemSelection::itemId) !=
		    ranks.recycledItems.end();
		const double quantity = units == rules.unitsPerTote.end()
		                            ? 1.0
		                            : static_cast<double>(input.totes) * units->second /
		                                  ranks.upkeepDays * (back ? 1.0 - recycled : 1.0);
		uses.push_back({input.itemId, quantity, static_cast<double>(kSecondsPerDay)});
	}
	return uses;
}


std::vector<Use> UpkeepUses(const entt::registry &registry, const Rules &rules, const Economy &economy)
{
	const auto &knowledge =
	    registry.get<const World::Knowledge>(rules.identities.Require(Kind::Region, economy.regionId));
	std::vector<Use> uses;
	for (const World::SkillRank &skill : knowledge.skills)
		std::ranges::move(UpkeepOf(rules, knowledge, skill), std::back_inserter(uses));
	return uses;
}


// Each region's ranks' upkeep for the day (D-139, UpkeepOf), which its employer uses up from its store.
// How much of it was had moves how well the rank is kept up; the rank itself is never lost.
void Upkeep(SimWorld &world, const Rules &rules)
{
	ZoneScopedN("Manifest.Trade.Upkeep");
	entt::registry &registry = world.Registry();
	for (const Economy &economy : rules.economies)
	{
		auto &knowledge =
		    registry.get<World::Knowledge>(rules.identities.Require(Kind::Region, economy.regionId));
		if (economy.venueId.empty())
			continue;
		for (World::SkillRank &skill : knowledge.skills)
		{
			const std::vector<Use> uses = UpkeepOf(rules, knowledge, skill);
			if (uses.empty())
				continue;
			double had = 0.0;
			for (const Use &use : uses)
				had += use.quantity > 0.0
				           ? UseUp(world, rules, economy, use.itemId, use.quantity) / use.quantity
				           : 1.0;
			const double share = had / static_cast<double>(uses.size());
			skill.kept = std::clamp(
			    skill.kept + (share - skill.kept) / rules.pContent->tuning.ranks.keptDays, 0.0, 1.0);
		}
	}
}


constexpr double kWattsPerMegawatt = 1e6;


// The megawatts a region's industry draws (L31a): power.industryWattsPerCredit for each credit of a
// day's normal wages its batches under way pay, as its ranks have it work, times what its recipe draws
// (L31c); none while it strikes.
double IndustryDraw(const SimWorld &world, const Rules &rules, const Economy &economy)
{
	const entt::registry &registry = world.Registry();
	const auto &production = registry.get<const World::Production>(
	    rules.identities.Require(Kind::Employer, economy.regionId));
	if (Struck(production, world.Clock().Step()))
		return 0.0;
	const entt::entity region = rules.identities.Require(Kind::Region, economy.regionId);
	const auto &knowledge = registry.get<const World::Knowledge>(region);
	const auto &facilities = registry.get<const World::Facilities>(region);
	double wagesPerDay = 0.0;
	for (const Row &row : economy.made)
		if (row.planned && std::ranges::any_of(
		                       production.batches, [&](const World::Batch &batch)
		                       { return batch.venueId == row.venueId && batch.itemId == row.itemId; }))
			wagesPerDay += static_cast<double>(row.planned->wages) * kSecondsPerDay /
			               row.planned->duration * RankRate(rules, knowledge, facilities, row) *
			               (row.pRecipe == nullptr ? 1.0 : row.pRecipe->drawTimes);
	return rules.pContent->tuning.power.industryWattsPerCredit * wagesPerDay / kWattsPerMegawatt;
}


// A region's data centres (L31d): the exaflops its farms can make, those its lab wants, those they are
// asked for, and the megawatts that takes with the lab's.
struct Centres
{
	// What one farm makes at the most, as its region's ranks have it (L31f).
	double farmCompute{0.0};
	double capacity{0.0};
	double wanted{0.0};
	double asked{0.0};
	double megawatts{0.0};
};


Centres CentresOf(
    const entt::registry &registry, const Content::TuningDefinition &content, entt::entity region)
{
	const Content::ComputeTuning &tuning = content.compute;
	const auto standing = [&](Content::FacilityKind kind)
	{
		return static_cast<double>(std::ranges::count_if(
		    registry.get<const World::Facilities>(region).facilities,
		    [&](const World::Facility &each) { return each.kind == kind && each.operational; }));
	};
	Centres centres;
	centres.farmCompute = tuning.farmCompute * FacilityRate(
	                                               registry.get<const World::Knowledge>(region),
	                                               Content::FacilityKind::ServerFarm, content.ranks);
	centres.capacity = standing(Content::FacilityKind::ServerFarm) * centres.farmCompute;
	if (standing(Content::FacilityKind::AiLab) <= 0.0)
		return centres;
	centres.wanted = WantedCompute(registry.get<const World::Region>(region).population, tuning);
	centres.asked = std::min(centres.capacity, centres.wanted);
	centres.megawatts =
	    centres.asked / centres.farmCompute * tuning.farmMegawatts + tuning.labMegawatts;
	return centres;
}


// The megawatts the region's standing plants of the kind make at the most, as its ranks have them.
double MostMegawatts(
    const entt::registry &registry, const Rules &rules, entt::entity region,
    const Content::PowerPlant &plant)
{
	const auto standing = std::ranges::count_if(
	    registry.get<const World::Facilities>(region).facilities, [&](const World::Facility &facility)
	    { return facility.kind == plant.kind && facility.operational; });
	return plant.megawatts * static_cast<double>(standing) *
	       FacilityRate(
	           registry.get<const World::Knowledge>(region), *plant.kind, rules.pContent->tuning.ranks);
}


// The fuel, in its unit, the plant burns in a turn to make the megawatts; 0 for one that burns none, or
// one the scenario does not have.
double FuelFor(const Rules &rules, const Content::PowerPlant &plant, double megawatts)
{
	const auto units = rules.unitsPerTote.find(plant.fuelItem);
	return units == rules.unitsPerTote.end()
	           ? 0.0
	           : megawatts * plant.fuelTotesPerMegawattDay * rules.intervalSeconds / kSecondsPerDay *
	                 units->second;
}


// What the region's server farms wear out of the good in a turn, in its unit, making the exaflops.
double WornBy(
    const Rules &rules, const Centres &centres, const Content::ItemTotes &worn, double compute)
{
	const auto units = rules.unitsPerTote.find(worn.itemId);
	return units == rules.unitsPerTote.end()
	           ? 0.0
	           : compute / centres.farmCompute * static_cast<double>(worn.totes) * units->second *
	                 (rules.intervalSeconds / kSecondsPerDay) / rules.pContent->tuning.compute.wearDays;
}


std::vector<Use> PlantUses(const entt::registry &registry, const Rules &rules, const Economy &economy)
{
	const entt::entity region = rules.identities.Require(Kind::Region, economy.regionId);
	std::vector<Use> uses;
	if (registry.get<const World::Facilities>(region).facilities.empty())
		return uses;
	for (const Content::PowerPlant &plant : rules.pContent->tuning.power.plants)
		if (const double fuel = FuelFor(rules, plant, MostMegawatts(registry, rules, region, plant));
		    fuel > 0.0)
			uses.push_back({plant.fuelItem, fuel, rules.intervalSeconds});
	if (const Centres centres = CentresOf(registry, rules.pContent->tuning, region);
	    centres.asked > 0.0)
		for (const Content::ItemTotes &worn : rules.pContent->tuning.compute.worn)
			uses.push_back(
			    {worn.itemId, WornBy(rules, centres, worn, centres.asked), rules.intervalSeconds});
	return uses;
}


// Each region's power for the turn (D-103, L31a), of those with a power plant: what its households,
// its industry and its data centres draw, met by its operational plants in the tuning's order, each
// making as much of what is left as it can and has fuel in its employer's store for. A plant short of
// fuel leaves the rest to the next.
void Power(SimWorld &world, const Rules &rules)
{
	ZoneScopedN("Manifest.Trade.Power");
	entt::registry &registry = world.Registry();
	const Content::PowerTuning &tuning = rules.pContent->tuning.power;
	for (const Economy &economy : rules.economies)
	{
		const entt::entity region = rules.identities.Require(Kind::Region, economy.regionId);
		const std::vector<World::Facility> &facilities =
		    registry.get<const World::Facilities>(region).facilities;
		if (!std::ranges::any_of(
		        facilities,
		        [&](const World::Facility &facility)
		        {
			        return std::ranges::find(
			                   tuning.plants, facility.kind, &Content::PowerPlant::kind) !=
			               tuning.plants.end();
		        }))
			continue;
		const double households = tuning.householdWatts *
		                          registry.get<const World::Region>(region).population /
		                          kWattsPerMegawatt;
		const double industry = IndustryDraw(world, rules, economy);
		World::Grid grid;
		const double centres = CentresOf(registry, rules.pContent->tuning, region).megawatts;
		grid.drawn = households + industry + centres;
		for (const Content::PowerPlant &plant : tuning.plants)
		{
			double most = MostMegawatts(registry, rules, region, plant);
			if (plant.stores)
				most = std::min(most, grid.capacity);
			grid.capacity += most;
			const double asked = std::min(most, grid.drawn - grid.made);
			if (asked <= 0.0)
				continue;
			const double fuel = FuelFor(rules, plant, asked);
			if (plant.fuelItem.empty())
				grid.made += asked;
			else if (fuel > 0.0)
				grid.made += asked * UseUp(world, rules, economy, plant.fuelItem, fuel) / fuel;
		}
		const Served served = Shared(grid.made, households, industry, centres);
		grid.households = served.households;
		grid.industry = served.industry;
		grid.dataCentres = served.dataCentres;
		registry.emplace_or_replace<World::Grid>(region, grid);
	}
}


// Each region's compute for the turn (D-103, L31d), of those with a server farm or an AI lab: its farms
// make what its lab wants as far as they can, their power goes and its employer has what they wear out
// in store; and its AI capability moves toward the share of what is wanted that they made.
void DataCentres(SimWorld &world, const Rules &rules)
{
	ZoneScopedN("Manifest.Trade.DataCentres");
	entt::registry &registry = world.Registry();
	const Content::ComputeTuning &tuning = rules.pContent->tuning.compute;
	const double days = rules.intervalSeconds / kSecondsPerDay;
	for (const Economy &economy : rules.economies)
	{
		const entt::entity region = rules.identities.Require(Kind::Region, economy.regionId);
		const auto *pBefore = registry.try_get<const World::Compute>(region);
		if (pBefore == nullptr && std::ranges::none_of(
		                              registry.get<const World::Facilities>(region).facilities,
		                              [](const World::Facility &facility)
		                              {
			                              return facility.kind == Content::FacilityKind::ServerFarm ||
			                                     facility.kind == Content::FacilityKind::AiLab;
		                              }))
			continue;
		const Centres centres = CentresOf(registry, rules.pContent->tuning, region);
		const auto *pGrid = registry.try_get<const World::Grid>(region);
		World::Compute compute{
		    .capacity = centres.capacity,
		    .made = pGrid == nullptr ? 0.0 : centres.asked * pGrid->dataCentres,
		    .wanted = centres.wanted,
		    .capability = pBefore == nullptr ? 0.0 : pBefore->capability};
		double had = 1.0;
		if (compute.made > 0.0)
			for (const Content::ItemTotes &worn : tuning.worn)
			{
				const double quantity = WornBy(rules, centres, worn, compute.made);
				had = std::min(
				    had, quantity > 0.0 ? UseUp(world, rules, economy, worn.itemId, quantity) / quantity
				                        : 0.0);
			}
		compute.made *= had;
		const double share = compute.wanted > 0.0 ? compute.made / compute.wanted : 0.0;
		compute.capability = std::clamp(
		    compute.capability +
		        (share - compute.capability) * std::min(1.0, days / tuning.capabilityDays),
		    0.0, 1.0);
		registry.emplace_or_replace<World::Compute>(region, compute);
	}
}


// A day's storage of totes of the item, or its cases by their volume, to the next whole credit up; none
// past 64 bits.
std::optional<std::int64_t> StorageFee(
    const Rules &rules, const std::string &itemId, std::uint64_t totes)
{
	return Jettison::Math::MulDiv(
	    rules.pContent->tuning.market.consignmentFeePerToteDay,
	    static_cast<std::int64_t>(Litres(rules, itemId, totes)),
	    static_cast<std::int64_t>(Core::kLitresPerTote), Jettison::Math::Round::Up);
}


// The day's storage fee on each consigned listing, in placement order: its remaining totes at
// market.consignmentFeePerToteDay, from its owner's account to the venue's. A listing whose owner
// cannot pay ends, its totes put to auction for the fee (D-193).
void Storage(SimWorld &world, const Rules &rules)
{
	ZoneScopedN("Manifest.Trade.Storage");
	entt::registry &registry = world.Registry();
	std::vector<std::pair<std::uint64_t, entt::entity>> listed;
	for (const auto [entity, order] : registry.view<const World::Order>().each())
		if (order.consigned)
			listed.emplace_back(order.sequence, entity);
	if (listed.empty())
		return;
	std::ranges::sort(listed);
	Ledger ledger{registry, rules.identities};
	std::vector<World::Activity> paid;
	std::vector<World::Auction> seized;
	for (const auto &[sequence, entity] : listed)
	{
		World::Order &order = ledger.Order(entity);
		const auto due = StorageFee(rules, order.itemId, order.remaining);
		World::Account &owner = ledger.Account(World::AccountOf(order.ownerKind), order.ownerId);
		if (due && owner.balance >= *due && ledger.Credit(Kind::VenueAccount, order.venueId, *due))
		{
			owner.balance -= *due;
			paid.push_back(
			    {.what = "storage",
			     .companyId = order.ownerId,
			     .placeId = order.venueId,
			     .itemId = order.itemId,
			     .totes = order.remaining,
			     .credits = -*due});
		}
		else
		{
			World::Auction &auction = seized.emplace_back(
			    order.ownerId, std::string{}, order.venueId, order.itemId, order.remaining,
			    due.value_or(0));
			if (!Retire(ledger, entity, order))
				throw std::overflow_error{std::format("order {} cannot be withdrawn", sequence)};
			ledger.Holding(Kind::Company, auction.debtorId, auction.venueId, auction.itemId)
			    .available -= auction.totes;
		}
	}
	ledger.Commit();
	for (World::Activity &activity : paid)
		world.Events().Emit(std::move(activity));
	for (World::Auction &auction : seized)
		OpenAuction(world, rules, std::move(auction));
}


// The day's storage fee on each warehouse receipt, in issue order (D-191): its totes at
// market.consignmentFeePerToteDay, from its holder's account to the venue's, as a listing's. A receipt
// whose holder cannot pay is its lender's if it is pledged for a loan lent, in default (D-194); any
// other ends, its totes put to auction for the fee (D-193).
void StoreWarrants(SimWorld &world, const Rules &rules)
{
	entt::registry &registry = world.Registry();
	const std::vector<entt::entity> warrants = World::InIssuedOrder<World::Warrant>(
	    registry, Kind::Warrant, [&](entt::entity entity, const World::Warrant &)
	    { return registry.get<const World::Identity>(entity).id; });
	if (warrants.empty())
		return;
	Ledger ledger{registry, rules.identities};
	std::vector<World::Activity> paid;
	std::vector<World::Auction> seized;
	for (const entt::entity entity : warrants)
	{
		const World::Warrant &warrant = registry.get<const World::Warrant>(entity);
		const std::string loanId = warrant.loanId;
		const auto due = StorageFee(rules, warrant.itemId, warrant.totes);
		World::Account &holder = ledger.Account(Kind::CompanyAccount, warrant.holderId);
		if (due && holder.balance >= *due && ledger.Credit(Kind::VenueAccount, warrant.venueId, *due))
		{
			holder.balance -= *due;
			paid.push_back(
			    {.what = "storage",
			     .companyId = warrant.holderId,
			     .placeId = warrant.venueId,
			     .itemId = warrant.itemId,
			     .totes = warrant.totes,
			     .credits = -*due});
			continue;
		}
		if (!loanId.empty())
		{
			if (!FindLoan(registry, rules, loanId)->lenderId.empty())
			{
				Default(world, rules, loanId);
				continue;
			}
			CloseLoan(registry, rules, loanId);
		}
		seized.emplace_back(
		    warrant.holderId, std::string{}, warrant.venueId, warrant.itemId, warrant.totes,
		    due.value_or(0));
		rules.identities.Destroy(registry, entity);
	}
	ledger.Commit();
	for (World::Activity &activity : paid)
		world.Events().Emit(std::move(activity));
	for (World::Auction &auction : seized)
		OpenAuction(world, rules, std::move(auction));
}


// Ends each forward contract at its due step, in issue order (D-192): one no company accepted lapses,
// its writer's margin returned, and one its seller has not delivered is in default, both margins the
// buyer's.
void SettleForwards(SimWorld &world, const Rules &rules)
{
	entt::registry &registry = world.Registry();
	const std::uint64_t step = world.Clock().Step();
	std::vector<std::string> ended;
	Ledger ledger{registry, rules.identities};
	for (const entt::entity entity : World::InIssuedOrder<World::Forward>(
	         registry, Kind::Forward, [&](entt::entity each, const World::Forward &)
	         { return registry.get<const World::Identity>(each).id; }))
	{
		const World::Forward &forward = registry.get<const World::Forward>(entity);
		if (forward.dueStep > step)
			continue;
		const std::string &payee = forward.buyerId.empty() ? forward.sellerId : forward.buyerId;
		const std::string &id = ended.emplace_back(registry.get<const World::Identity>(entity).id);
		const std::int64_t held = ledger.Account(Kind::BondAccount, id).balance;
		if (!ledger.Credit(Kind::CompanyAccount, payee, held))
			throw std::overflow_error{std::format("forward contract {} cannot be settled", id)};
		LogForward(world, kMarginActivity, payee, forward, held);
	}
	ledger.Commit();
	for (const std::string &id : ended)
		EndForward(registry, rules, id);
}


// Closes each auction at its end step, in issue order (D-193). The leading bid pays the venue the debt
// the goods were taken for, the storage fee or what the ship still owes there, and the debtor the rest;
// the goods pass by warehouse receipt to the bidder, or back to the debtor when nobody bid.
void SettleAuctions(SimWorld &world, const Rules &rules)
{
	entt::registry &registry = world.Registry();
	const std::uint64_t step = world.Clock().Step();
	for (const entt::entity entity : World::InIssuedOrder<World::Auction>(
	         registry, Kind::Auction, [&](entt::entity each, const World::Auction &)
	         { return registry.get<const World::Identity>(each).id; }))
	{
		if (registry.get<const World::Auction>(entity).endStep > step)
			continue;
		const World::Auction auction = registry.get<const World::Auction>(entity);
		const std::string id = registry.get<const World::Identity>(entity).id;
		const entt::entity ship = auction.shipId.empty()
		                              ? entt::entity{entt::null}
		                              : rules.identities.Find(Kind::Ship, auction.shipId);
		World::Arrears *pArrears = nullptr;
		if (ship != entt::null)
			if (const auto &record = registry.get<const World::Ship>(ship);
			    record.dockedAt == auction.venueId && record.companyId == auction.debtorId)
				pArrears = registry.try_get<World::Arrears>(ship);
		const std::int64_t paid = std::min(auction.bid, pArrears ? pArrears->owed : auction.owed);
		Ledger ledger{registry, rules.identities};
		if (!ledger.Credit(Kind::VenueAccount, auction.venueId, paid) ||
		    !ledger.Credit(Kind::CompanyAccount, auction.debtorId, auction.bid - paid))
			throw std::overflow_error{std::format("auction {} cannot be settled", id)};
		ledger.Commit();
		if (pArrears)
		{
			pArrears->owed -= paid;
			if (pArrears->owed == 0)
				registry.remove<World::Arrears>(ship);
		}
		if (auction.bid > 0)
			LogAuction(world, "auction", auction.debtorId, auction, auction.bid);
		if (paid > 0)
			LogAuction(
			    world, auction.shipId.empty() ? "storage" : "arrears", auction.debtorId, auction,
			    -paid);
		rules.identities.Destroy(registry, rules.identities.Require(Kind::BondAccount, id));
		rules.identities.Destroy(registry, entity);
		registry.emplace<World::Warrant>(
		    rules.identities.MustCreate(
		        registry, Kind::Warrant, rules.identities.MustIssue(Kind::Warrant)),
		    auction.bidderId.empty() ? auction.debtorId : auction.bidderId, auction.venueId,
		    auction.itemId, auction.totes);
	}
}


// Ends each loan lent at its due step, in issue order (D-194): repaid from the borrower's account if it
// holds the whole, in default if not.
void SettleLoans(SimWorld &world, const Rules &rules)
{
	entt::registry &registry = world.Registry();
	const auto idOf = [&](entt::entity each, const World::Loan &)
	{ return registry.get<const World::Identity>(each).id; };
	for (const entt::entity entity : World::InIssuedOrder<World::Loan>(registry, Kind::Loan, idOf))
	{
		const World::Loan &loan = registry.get<const World::Loan>(entity);
		if (loan.lenderId.empty() || loan.dueStep > world.Clock().Step())
			continue;
		const std::string id = idOf(entity, loan);
		if (Repay(world, rules, id) != Result::Succeeded)
			Default(world, rules, id);
	}
}


// Each region's debts to its creditors as the day ends (SettleCredit), a day of its people's essentials
// kept back in its treasury.
void SettleCredits(SimWorld &world, const Rules &rules)
{
	const entt::registry &registry = world.Registry();
	for (const Economy &economy : rules.economies)
	{
		const entt::entity region = rules.identities.Require(Kind::Region, economy.regionId);
		if (!registry.all_of<World::Borrowing>(region))
			continue;
		const double kept = std::ceil(
		    EssentialsCost(rules, economy, registry.get<const World::Region>(region).population));
		SettleCredit(
		    world, rules.identities, rules.pContent->tuning, economy.regionId, rules.daySteps,
		    Jettison::Math::SaturatingCast<std::int64_t>(kept));
	}
}


// The step's economy: production, then on the turn's last step the payroll, the employers' sales, the
// regions' power, the households' interval and the condition, and the employers' buying for their
// recipes, in that order, and on the day's last the ranks' upkeep, the AI governors' wage tax, the
// strikes called and the consignments' and the warehouse receipts' storage fees and the forward
// contracts due and the auctions closing after them, then the loans due, which those may have paid
// for, and last the regions' debts.
void Step(SimWorld &world, const Rules &rules)
{
	Produce(world, rules);
	const std::uint64_t now = world.Clock().Step();
	const bool turnEnds = World::EndsPeriod(now, rules.turnSteps);
	if (turnEnds)
		Payroll(world, rules);
	if (World::EndsPeriod(now, rules.hourSteps))
		Haul(world, rules);
	if (turnEnds)
	{
		Sell(world, rules);
		Power(world, rules);
		DataCentres(world, rules);
		Households(world, rules);
		Supply(world, rules);
	}
	if (World::EndsPeriod(now, rules.daySteps))
	{
		Upkeep(world, rules);
		Steer(world, rules);
		Strike(world, rules);
		Storage(world, rules);
		StoreWarrants(world, rules);
		SettleForwards(world, rules);
		SettleAuctions(world, rules);
		SettleLoans(world, rules);
		SettleCredits(world, rules);
	}
}


// What each step of the economy works on, by its employer: each row's batch under way, and the work
// a step adds to one at its region's condition, which each row's RankRate multiplies. Only a step that
// runs changes either.
template <typename Visit> void EachUnderWay(const SimWorld &world, const Rules &rules, Visit visit)
{
	const entt::registry &registry = world.Registry();
	for (const Economy &economy : rules.economies)
	{
		const entt::entity employer = rules.identities.Require(Kind::Employer, economy.regionId);
		if (economy.made.empty() ||
		    Struck(registry.get<const World::Production>(employer), world.Clock().Step()))
			continue;
		const entt::entity regionEntity = rules.identities.Require(Kind::Region, economy.regionId);
		const double work = world.FixedStep() * WorkedAt(registry, rules, regionEntity);
		visit(
		    economy, employer, work, registry.get<const World::Knowledge>(regionEntity),
		    registry.get<const World::Facilities>(regionEntity));
	}
}


// A bound on the rounding of one addition of a step's work to a batch's progress, relative to the
// batch's duration and work: a half unit in the last place, doubled for safety.
constexpr double kAdditionError = 0x1p-52;


// The first step the economy has to run in (Jettison::Sim::Quiet): the turn's last, or sooner a batch
// finishing, a batch that can start, or a finished one with room for its totes. Until then a step
// only adds each batch's work to it, the same addition every step.
std::uint64_t EconomyNext(const SimWorld &world, const Rules &rules)
{
	ZoneScopedN("Manifest.Trade.EconomyNext");
	const entt::registry &registry = world.Registry();
	const std::uint64_t now = world.Clock().Step();
	std::uint64_t next = std::min(
	    {World::LastStepOf(now, rules.turnSteps), World::LastStepOf(now, rules.hourSteps),
	     World::LastStepOf(now, rules.daySteps)});
	bool due = false;
	EachUnderWay(
	    world, rules,
	    [&](const Economy &economy, entt::entity employer, double regionWork,
	        const World::Knowledge &knowledge, const World::Facilities &facilities)
	    {
		    const World::Production &production = registry.get<const World::Production>(employer);
		    std::optional<std::vector<World::Lot>> reserves;
		    for (const Row &row : economy.made)
		    {
			    if (due)
				    return;
			    const auto batch = std::ranges::find_if(
			        production.batches, [&](const World::Batch &held)
			        { return held.venueId == row.venueId && held.itemId == row.itemId; });
			    if (batch == production.batches.end())
			    {
				    if (!reserves)
					    reserves = ReservesOf(registry, rules, economy.regionId);
				    due = Beginning(
				              registry, rules, economy, row,
				              registry
				                  .get<const World::Region>(
				                      rules.identities.Require(Kind::Region, economy.regionId))
				                  .population,
				              registry
				                  .get<const World::Account>(
				                      rules.identities.Require(Kind::EmployerAccount, economy.regionId))
				                  .balance,
				              production, *reserves,
				              Available(registry, employer, row.venueId, row.itemId))
				              .has_value();
				    continue;
			    }
			    if (batch->progress >= batch->duration)
			    {
				    // Finished and waiting for room, which only a haul makes.
				    due = Unhauled(production, row) <= Core::kMaxWarehouseTotes - batch->totes;
				    continue;
			    }

			    const double work = regionWork * RankRate(rules, knowledge, facilities, row);

			    // Short of its end by more than the steps to next can add, rounding included, it is not
			    // due.
			    const auto span = static_cast<double>(next - now) + 1.0;
			    if (batch->duration - batch->progress - work * span >
			        span * kAdditionError * (batch->duration + work))
				    continue;
			    double progress = batch->progress;
			    for (std::uint64_t step = now; step < next; ++step)
			    {
				    if (!(work < batch->duration - progress))
				    {
					    next = step;
					    break;
				    }
				    progress += work;
			    }
		    }
	    });
	return due ? now : next;
}


// The work the steps passed over added to each batch under way, one addition a step, as Produce
// adds it.
void EconomySkip(SimWorld &world, const Rules &rules, std::uint64_t passed)
{
	ZoneScopedN("Manifest.Trade.EconomySkip");
	entt::registry &registry = world.Registry();
	EachUnderWay(
	    world, rules,
	    [&](const Economy &economy, entt::entity employer, double work,
	        const World::Knowledge &knowledge, const World::Facilities &facilities)
	    {
		    std::vector<World::Batch> &batches = registry.get<World::Production>(employer).batches;
		    for (const Row &row : economy.made)
			    if (const auto batch = std::ranges::find_if(
			            batches, [&](const World::Batch &held)
			            { return held.venueId == row.venueId && held.itemId == row.itemId; });
			        batch != batches.end() && batch->progress < batch->duration)
				    batch->progress = Added(
				        batch->progress, work * RankRate(rules, knowledge, facilities, row), passed);
	    });
}


// ─── Observation ───
// docs/trading.md, "Market observations".


const Content::VenueDefinition &DefinitionOf(const Rules &rules, std::string_view venueId)
{
	const Content::VenueDefinition *pVenue = Content::FindVenue(*rules.pContent, venueId);
	JETTISON_VERIFY(pVenue != nullptr);
	return *pVenue;
}


// The step within each report delay a venue's report is taken at, the scenario's own spread evenly over
// it and each the world generated at one of theirs in turn, so none of theirs moves as the world grows.
std::uint64_t ReportSlot(const Rules &rules, std::size_t venue)
{
	return venue % rules.authored * rules.reportSteps / rules.authored;
}


// Each venue whose turn one of the steps observed is, those after the first to the last, a turn at a
// time: the report taken a delay ago published, the one it replaces put before its older ones, the last
// of which drops, and one taken then to follow it. A venue with none published keeps none. Nothing but
// the clock may have moved over the steps.
// Publishes the venue's pending report, observed at the step, keeping the published one among the
// older, and takes the next pending.
void Publish(
    SimWorld &world, const Rules &rules, World::Reports &reports, std::size_t venue,
    std::uint64_t observed)
{
	const std::string &venueId = rules.venueOrder[venue];
	const auto published = std::ranges::find(reports.reports, venueId, &World::Report::venueId);
	const auto pending = std::ranges::find(reports.pending, venueId, &World::Report::venueId);
	if (published == reports.reports.end() || pending == reports.pending.end())
		return;
	const auto older = std::ranges::equal_range(reports.older, venueId, {}, &World::Report::venueId);
	if (!older.empty())
	{
		std::shift_right(older.begin(), older.end(), 1);
		older.front() = std::move(*published);
	}
	*published = std::move(*pending);
	*pending = Capture(
	    world.Registry(), rules.identities, DefinitionOf(rules, venueId), observed, rules.windowSteps);
	pending->source = World::Source::Published;
}


void Observe(SimWorld &world, const Rules &rules, std::uint64_t after, std::uint64_t last)
{
	ZoneScopedN("Manifest.Trade.Observe");
	const std::uint64_t first = after + 1;
	std::vector<std::uint64_t> due(rules.venueOrder.size());
	for (std::size_t venue = 0; venue < due.size(); ++venue)
		due[venue] =
		    first + (ReportSlot(rules, venue) + rules.reportSteps - first % rules.reportSteps) %
		                rules.reportSteps;

	// As steps one at a time do: the reports bought that a step's publications outdate are dropped as
	// it ends, before the next's are published, since the order the companies' components are dropped
	// in is saved (D-002); and the first step drops those outdated already.
	if (due.empty() || std::ranges::min(due) > first)
		World::DropBought(world.Registry());
	while (!due.empty() && std::ranges::min(due) <= last)
	{
		const std::uint64_t observed = std::ranges::min(due);
		for (auto [entity, reports] : world.Registry().view<World::Reports>().each())
			for (std::size_t venue = 0; venue < due.size(); ++venue)
				if (due[venue] == observed)
					Publish(world, rules, reports, venue, observed);
		for (std::uint64_t &step : due)
			if (step == observed)
				step += rules.reportSteps;
		World::DropBought(world.Registry());
	}
}
} // namespace


World::Report Capture(
    const entt::registry &registry, const World::Identities &identities,
    const Content::VenueDefinition &venue, std::uint64_t observed, std::uint64_t windowSteps)
{
	std::vector<std::string> itemIds;
	itemIds.reserve(venue.market.size());
	for (const Content::MarketEntry &entry : venue.market)
		itemIds.push_back(entry.itemId);
	return World::Capture(
	    registry, identities, venue.venueId, Jettison::Sim::FrameId(venue.systemId), itemIds, observed,
	    windowSteps);
}


void RegisterTypes()
{
	static const bool registered = []
	{
		Command::RegisterTypes();
		using namespace Jettison::Reflect;
		constexpr Attribute kSaved = Attribute::Saved;
		RegisterType<Place>("Manifest.Trade.Place")
		    .Field<&Place::venueId>("venueId", kSaved)
		    .Field<&Place::itemId>("itemId", kSaved)
		    .Field<&Place::side>("side", kSaved)
		    .Field<&Place::totes>("totes", kSaved)
		    .Field<&Place::limit>("limit", kSaved);
		RegisterType<Consign>("Manifest.Trade.Consign")
		    .Field<&Consign::venueId>("venueId", kSaved)
		    .Field<&Consign::itemId>("itemId", kSaved)
		    .Field<&Consign::totes>("totes", kSaved)
		    .Field<&Consign::limit>("limit", kSaved);
		RegisterType<BuyReport>("Manifest.Trade.BuyReport")
		    .Field<&BuyReport::companyId>("companyId", kSaved)
		    .Field<&BuyReport::venueId>("venueId", kSaved);
		RegisterType<Cancel>("Manifest.Trade.Cancel").Field<&Cancel::orderId>("orderId", kSaved);
		RegisterType<IssueWarrant>("Manifest.Trade.IssueWarrant")
		    .Field<&IssueWarrant::venueId>("venueId", kSaved)
		    .Field<&IssueWarrant::itemId>("itemId", kSaved)
		    .Field<&IssueWarrant::totes>("totes", kSaved);
		RegisterType<OfferWarrant>("Manifest.Trade.OfferWarrant")
		    .Field<&OfferWarrant::warrantId>("warrantId", kSaved)
		    .Field<&OfferWarrant::price>("price", kSaved);
		RegisterType<BuyWarrant>("Manifest.Trade.BuyWarrant")
		    .Field<&BuyWarrant::warrantId>("warrantId", kSaved)
		    .Field<&BuyWarrant::totes>("totes", kSaved)
		    .Field<&BuyWarrant::price>("price", kSaved);
		RegisterType<CollectWarrant>("Manifest.Trade.CollectWarrant")
		    .Field<&CollectWarrant::warrantId>("warrantId", kSaved)
		    .Field<&CollectWarrant::totes>("totes", kSaved);
		RegisterType<OfferForward>("Manifest.Trade.OfferForward")
		    .Field<&OfferForward::venueId>("venueId", kSaved)
		    .Field<&OfferForward::itemId>("itemId", kSaved)
		    .Field<&OfferForward::totes>("totes", kSaved)
		    .Field<&OfferForward::price>("price", kSaved)
		    .Field<&OfferForward::days>("days", kSaved)
		    .Field<&OfferForward::sell>("sell", kSaved);
		RegisterType<AcceptForward>("Manifest.Trade.AcceptForward")
		    .Field<&AcceptForward::forwardId>("forwardId", kSaved)
		    .Field<&AcceptForward::totes>("totes", kSaved)
		    .Field<&AcceptForward::price>("price", kSaved)
		    .Field<&AcceptForward::dueStep>("dueStep", kSaved);
		RegisterType<WithdrawForward>("Manifest.Trade.WithdrawForward")
		    .Field<&WithdrawForward::forwardId>("forwardId", kSaved);
		RegisterType<DeliverForward>("Manifest.Trade.DeliverForward")
		    .Field<&DeliverForward::forwardId>("forwardId", kSaved)
		    .Field<&DeliverForward::warrantId>("warrantId", kSaved);
		RegisterType<BidAuction>("Manifest.Trade.BidAuction")
		    .Field<&BidAuction::auctionId>("auctionId", kSaved)
		    .Field<&BidAuction::bid>("bid", kSaved);
		RegisterType<AskLoan>("Manifest.Trade.AskLoan")
		    .Field<&AskLoan::warrantId>("warrantId", kSaved)
		    .Field<&AskLoan::principal>("principal", kSaved)
		    .Field<&AskLoan::rateBps>("rateBps", kSaved)
		    .Field<&AskLoan::days>("days", kSaved);
		RegisterType<GrantLoan>("Manifest.Trade.GrantLoan")
		    .Field<&GrantLoan::loanId>("loanId", kSaved)
		    .Field<&GrantLoan::principal>("principal", kSaved)
		    .Field<&GrantLoan::interest>("interest", kSaved)
		    .Field<&GrantLoan::days>("days", kSaved);
		RegisterType<EndLoan>("Manifest.Trade.EndLoan").Field<&EndLoan::loanId>("loanId", kSaved);
		RegisterType<OfferCredit>("Manifest.Trade.OfferCredit")
		    .Field<&OfferCredit::regionId>("regionId", kSaved)
		    .Field<&OfferCredit::limit>("limit", kSaved)
		    .Field<&OfferCredit::rateBps>("rateBps", kSaved);
		RegisterType<SetWageTax>("Manifest.Trade.SetWageTax")
		    .Field<&SetWageTax::regionId>("regionId", kSaved)
		    .Field<&SetWageTax::rateBps>("rateBps", kSaved);
		RegisterType<SetMinimumWage>("Manifest.Trade.SetMinimumWage")
		    .Field<&SetMinimumWage::regionId>("regionId", kSaved)
		    .Field<&SetMinimumWage::wageBps>("wageBps", kSaved);
		RegisterType<SetQuota>("Manifest.Trade.SetQuota")
		    .Field<&SetQuota::regionId>("regionId", kSaved)
		    .Field<&SetQuota::quotaBps>("quotaBps", kSaved);
		RegisterType<SetBasicIncome>("Manifest.Trade.SetBasicIncome")
		    .Field<&SetBasicIncome::regionId>("regionId", kSaved)
		    .Field<&SetBasicIncome::enabled>("enabled", kSaved)
		    .Field<&SetBasicIncome::perThousand>("perThousand", kSaved);
		return true;
	}();
	(void)registered;
}


Buyer MakeBuyer(SimWorld &world, World::Identities &identities, const Content::ContentSet &content)
{
	const World::FromContent<Rules> rules = RulesOf(world, identities, content);
	return [rules](
	           SimWorld &on, const std::string &companyId, const std::string &venueId,
	           const std::string &itemId, std::uint64_t totes, std::int64_t budget, bool all)
	{ return BoughtNow(on, *rules, companyId, venueId, itemId, totes, budget, all); };
}


Appraiser MakeAppraiser(
    SimWorld &world, World::Identities &identities, const Content::ContentSet &content)
{
	const World::FromContent<Rules> rules = RulesOf(world, identities, content);
	return [rules](
	           const SimWorld &on, std::string_view venueId, std::string_view itemId,
	           std::uint64_t totes) -> std::int64_t
	{
		const auto base = rules->basePrices.find(itemId);
		if (base == rules->basePrices.end())
			return 0;
		const std::vector<const World::Order *> asks =
		    venueId.empty() ? std::vector<const World::Order *>{}
		                    : Makers(
		                          on.Registry(), std::string{venueId}, std::string{itemId}, Side::Buy,
		                          on.Clock().Step());
		return Cost(
		           asks.empty() ? base->second : asks.front()->limit,
		           rules->unitsPerTote.at(std::string{itemId}) * static_cast<double>(totes), false)
		    .value_or(Core::kMaxCredits);
	};
}


BuyEstimator MakeBuyEstimator(
    SimWorld &world, World::Identities &identities, const Content::ContentSet &content)
{
	const World::FromContent<Rules> rules = RulesOf(world, identities, content);
	return [rules](
	           const SimWorld &on, const std::string &companyId, const std::string &venueId,
	           const std::string &itemId, std::uint64_t totes, std::int64_t budget)
	{
		if (!MayBuy(on.Registry(), rules->identities, *rules->pContent, companyId, venueId, itemId))
			return BuyEstimate{};
		const Walked taken = Affordable(
		    Makers(on.Registry(), venueId, itemId, Side::Buy, on.Clock().Step()), *rules, venueId,
		    itemId, totes, budget);
		return BuyEstimate{taken.totes, taken.credits};
	};
}


void Register(
    SimWorld &world, Command::Requests &requests, World::Identities &identities,
    const Content::ContentSet &content)
{
	const World::FromContent<Rules> rules = RulesOf(world, identities, content);
	(void)World::BooksOf(world.Registry());
	world.AddLoadCheck(
	    [rules, fixedStep = world.FixedStep()](
	        const entt::registry &loaded, double simSeconds) -> std::optional<std::string>
	    {
		    if (std::optional<std::string> problem = Overfilled(*rules, loaded))
			    return problem;
		    return Unobserved(loaded, static_cast<std::uint64_t>(std::llround(simSeconds / fixedStep)));
	    });
	requests.Register<Place>(
	    std::string{kPlace}, kVersion, Command::ActorKind::Principal,
	    [rules, &requests](SimWorld &on, const Actor &actor, const Place &place)
	    { return Placed(on, *rules, requests, actor, place); });
	requests.Register<Consign>(
	    std::string{kConsign}, kVersion, Command::ActorKind::Principal,
	    [rules, &requests](SimWorld &on, const Actor &actor, const Consign &consign)
	    {
		    return Placed(
		        on, *rules, requests, actor,
		        Place{consign.venueId, consign.itemId, Side::Sell, consign.totes, consign.limit}, true);
	    });
	requests.Register<BuyReport>(
	    std::string{kBuyReport}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &on, const Actor &actor, const BuyReport &buy)
	    { return ReportBought(on, *rules, actor, buy); });
	requests.Register<Cancel>(
	    std::string{kCancel}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &on, const Actor &actor, const Cancel &cancel)
	    { return Cancelled(on, *rules, actor, cancel); });
	requests.Register<IssueWarrant>(
	    std::string{kIssueWarrant}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &on, const Actor &actor, const IssueWarrant &issue)
	    { return WarrantIssued(on, *rules, actor, issue); });
	requests.Register<OfferWarrant>(
	    std::string{kOfferWarrant}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &on, const Actor &actor, const OfferWarrant &offer)
	    { return WarrantOffered(on, *rules, actor, offer); });
	requests.Register<BuyWarrant>(
	    std::string{kBuyWarrant}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &on, const Actor &actor, const BuyWarrant &buy)
	    { return WarrantBought(on, *rules, actor, buy); });
	requests.Register<CollectWarrant>(
	    std::string{kCollectWarrant}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &on, const Actor &actor, const CollectWarrant &collect)
	    { return WarrantCollected(on, *rules, actor, collect); });
	requests.Register<OfferForward>(
	    std::string{kOfferForward}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &on, const Actor &actor, const OfferForward &offer)
	    { return ForwardOffered(on, *rules, actor, offer); });
	requests.Register<AcceptForward>(
	    std::string{kAcceptForward}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &on, const Actor &actor, const AcceptForward &accept)
	    { return ForwardAccepted(on, *rules, actor, accept); });
	requests.Register<WithdrawForward>(
	    std::string{kWithdrawForward}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &on, const Actor &actor, const WithdrawForward &withdraw)
	    { return ForwardWithdrawn(on, *rules, actor, withdraw); });
	requests.Register<DeliverForward>(
	    std::string{kDeliverForward}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &on, const Actor &actor, const DeliverForward &deliver)
	    { return ForwardDelivered(on, *rules, actor, deliver); });
	requests.Register<BidAuction>(
	    std::string{kBidAuction}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &on, const Actor &actor, const BidAuction &bid)
	    { return AuctionBid(on, *rules, actor, bid); });
	requests.Register<AskLoan>(
	    std::string{kAskLoan}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &on, const Actor &actor, const AskLoan &ask)
	    { return LoanAsked(on, *rules, actor, ask); });
	requests.Register<GrantLoan>(
	    std::string{kGrantLoan}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &on, const Actor &actor, const GrantLoan &grant)
	    { return LoanGranted(on, *rules, actor, grant); });
	requests.Register<EndLoan>(
	    std::string{kEndLoan}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &on, const Actor &actor, const EndLoan &end)
	    { return LoanEnded(on, *rules, actor, end); });
	requests.Register<OfferCredit>(
	    std::string{kOfferCredit}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &on, const Actor &actor, const OfferCredit &offer)
	    {
		    return CreditOffered(
		        on.Registry(), rules->identities, rules->pContent->tuning,
		        CompanyOf(on.Registry(), actor), offer);
	    });
	requests.Register<SetWageTax>(
	    std::string{kSetWageTax}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &on, const Actor &actor, const SetWageTax &set)
	    { return WageTaxSet(on, *rules, actor, set); });
	requests.Register<SetMinimumWage>(
	    std::string{kSetMinimumWage}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &on, const Actor &actor, const SetMinimumWage &set)
	    { return MinimumWageSet(on, *rules, actor, set); });
	requests.Register<SetQuota>(
	    std::string{kSetQuota}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &on, const Actor &actor, const SetQuota &set)
	    { return QuotaSet(on, *rules, actor, set); });
	requests.Register<SetBasicIncome>(
	    std::string{kSetBasicIncome}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &on, const Actor &actor, const SetBasicIncome &set)
	    { return BasicIncomeSet(on, *rules, actor, set); });

	using Jettison::Ecs::Access;

	// Ahead of the movement Travel::Register attaches (docs/architecture.md, "The step, in order").
	const std::vector<std::string> beforeMovement{
	    std::string{Jettison::Spatial::FrameIndices::kSystemName}};
	world.RegisterSystem(
	    {.name = std::string{kExpiry},
	     .phase = Jettison::Ecs::TickPhase::Simulation,
	     // Expiry, the economy and the brokers declare nothing (Ecs::Access): each destroys the orders
	     // it retires, which touches every storage.
	     .access = {},
	     .after = {},
	     .run = [rules, &world](entt::registry &, double) { Expire(world, *rules); },
	     .before = beforeMovement},
	    // An order lapses in the step its expiry begins.
	    {.next = [](const SimWorld &target) { return ExpiryNext(target.Registry()); }});
	world.RegisterSystem(
	    {.name = std::string{kEconomy},
	     .phase = Jettison::Ecs::TickPhase::Simulation,
	     .access = {},
	     .after = {std::string{kExpiry}},
	     .run = [rules, &world](entt::registry &, double) { Step(world, *rules); },
	     .before = beforeMovement},
	    {.next = [rules](const SimWorld &target) { return EconomyNext(target, *rules); },
	     .skip = [rules](SimWorld &target, std::uint64_t passed, double)
	     { EconomySkip(target, *rules, passed); }});
	world.RegisterSystem(
	    {.name = std::string{kBrokers},
	     .phase = Jettison::Ecs::TickPhase::Simulation,
	     .access = {},
	     .after = {std::string{kExpiry}, std::string{kEconomy}},
	     .run =
	         [rules, &world](entt::registry &, double)
	     {
		     if (World::EndsPeriod(world.Clock().Step(), rules->turnSteps))
			     Requote(world, *rules);
	     },
	     .before = beforeMovement},
	    {.next = [rules](const SimWorld &target)
	     { return World::LastStepOf(target.Clock().Step(), rules->turnSteps); }});
	world.RegisterSystem(
	    {.name = std::string{kObserve},
	     .phase = Jettison::Ecs::TickPhase::Simulation,
	     .access = Access::Of<World::Order, World::Sales, World::Identity, World::Books>()
	                   .Writing<World::Reports, World::BoughtReports>(),
	     .after = {std::string{Travel::kSystem}, std::string{Travel::kHelmSystem}},
	     .run = [rules, &world](entt::registry &, double)
	     { Observe(world, *rules, world.Clock().Step(), world.Clock().Step() + 1); },
	     // Company::kPortSystem, which declares nothing: trade does not depend on company.
	     .afterIfRegistered = {"manifest.ports"}},
	    // A market changes only in a step that runs, but for its window's edge and an order's lapse,
	    // which are the observed step's: taken as the steps are passed over, a report is what its own
	    // step's would be, and none wakes the world.
	    {.next = [](const SimWorld &) { return std::numeric_limits<std::uint64_t>::max(); },
	     .skip = [rules](SimWorld &target, std::uint64_t passed, double)
	     { Observe(target, *rules, target.Clock().Step() - passed, target.Clock().Step()); }});
}


bool Licensed(const Content::ContentSet &content, std::string_view itemId)
{
	const Core::ItemNode *pItem = Content::FindItem(content, itemId);
	return pItem != nullptr && pItem->licensed;
}


std::int64_t AuctionPledged(const entt::registry &registry, std::string_view shipId)
{
	std::int64_t pledged = 0;
	for (const auto [entity, auction] : registry.view<const World::Auction>().each())
		if (auction.shipId == shipId)
			pledged =
			    Jettison::Math::SaturatingAdd(pledged, auction.bid > 0 ? auction.bid : auction.least);
	return pledged;
}


std::uint64_t AuctionSeized(
    SimWorld &world, World::Identities &identities, const Content::ContentSet &content,
    const std::string &shipId, const std::string &itemId, std::uint64_t totes, std::int64_t claim)
{
	entt::registry &registry = world.Registry();
	if (claim <= 0 || Licensed(content, itemId))
		return 0;
	const World::Ship ship = registry.get<const World::Ship>(identities.Require(Kind::Ship, shipId));
	const auto rules = RulesOf(world, identities, content);
	Ledger ledger{registry, identities};
	World::Holding &holding = ledger.Holding(Kind::Company, ship.companyId, ship.dockedAt, itemId);
	const auto needed = static_cast<std::uint64_t>((claim - 1) / Reserve(*rules, itemId, 1)) + 1;
	const std::uint64_t taken = std::min({totes, holding.available, needed});
	if (taken == 0)
		return 0;
	holding.available -= taken;
	ledger.Commit();
	OpenAuction(world, *rules, {ship.companyId, shipId, ship.dockedAt, itemId, taken});
	return taken;
}


bool MayBuy(
    const entt::registry &registry, const World::Identities &identities,
    const Content::ContentSet &content, std::string_view companyId, std::string_view venueId,
    std::string_view itemId)
{
	if (!Licensed(content, itemId))
		return true;
	const Content::VenueDefinition *pVenue = Content::FindVenue(content, venueId);
	const entt::entity company = identities.Find(Kind::Company, std::string{companyId});
	const auto *pLicences =
	    company == entt::null ? nullptr : registry.try_get<const World::Licences>(company);
	return pVenue != nullptr && pLicences &&
	       std::ranges::find(pLicences->polities, pVenue->operatorId) != pLicences->polities.end();
}


void CancelAt(
    SimWorld &world, World::Identities &identities, Kind kind, const std::string &id,
    const std::string &venueId, const std::string &itemId)
{
	std::vector<std::pair<std::uint64_t, entt::entity>> resting;
	for (const entt::entity entity : World::Listing(world.Registry(), venueId, itemId))
		if (const auto &order = world.Registry().get<const World::Order>(entity);
		    order.ownerKind == kind && order.ownerId == id)
			resting.emplace_back(order.sequence, entity);
	RetireAll(world.Registry(), identities, std::move(resting));
}


void Quote(SimWorld &world, World::Identities &identities, const Content::ContentSet &content)
{
	Requote(world, *RulesOf(world, identities, content));
	Publish(world, identities, content);
}


void Stagger(SimWorld &world, World::Identities &identities, const Content::ContentSet &content)
{
	const auto rules = RulesOf(world, identities, content);
	entt::registry &registry = world.Registry();
	double phase = 0.0;
	for (const Economy &economy : rules->economies)
	{
		World::Production &production = registry.get<World::Production>(
		    rules->identities.Require(Kind::Employer, economy.regionId));
		Ledger ledger{registry, identities};
		std::vector<EconomyEvent> events;
		std::vector<World::Lot> reserves = ReservesOf(registry, *rules, economy.regionId);
		const double population =
		    registry.get<const World::Region>(rules->identities.Require(Kind::Region, economy.regionId))
		        .population;
		for (const Row &row : economy.made)
		{
			std::optional<World::Batch> batch =
			    Start(registry, ledger, *rules, economy, row, population, production, reserves, events);
			phase = std::fmod(phase + std::numbers::phi, 1.0);
			if (!batch)
				continue;
			batch->progress = phase * batch->duration;
			production.batches.push_back(*std::move(batch));
		}
		ledger.Commit();

		// Its plants and farms run from the start, as its people eat, on goods landed already (L128).
		for (const auto &[key, totes] :
		     KeptFor(*rules, economy, {PlantUses(registry, *rules, economy)}))
			World::HauledAt(production.store, key.first, key.second).ground += totes;
		if (!reserves.empty())
			registry.get<World::Deposits>(rules->identities.Require(Kind::Region, economy.regionId))
			    .reserves = std::move(reserves);
		Raise(world, events);
	}
}


namespace
{
// The venue's report as it stands now in its place among the others', the next of it and those before
// it the same.
void AddReport(
    const SimWorld &world, const Rules &rules, World::Reports &reports, const std::string &venueId)
{
	World::Report report = Capture(
	    world.Registry(), rules.identities, DefinitionOf(rules, venueId), world.Clock().Step(),
	    rules.windowSteps);
	report.source = World::Source::Published;
	const auto insert = [&](std::vector<World::Report> &among, std::size_t count)
	{
		among.insert(
		    std::ranges::lower_bound(among, venueId, {}, &World::Report::venueId), count, report);
	};
	insert(reports.reports, 1);
	insert(reports.pending, 1);
	insert(reports.older, rules.olderReports);
}
} // namespace


void PublishNew(
    SimWorld &world, World::Identities &identities, const Content::ContentSet &content,
    const std::string &venueId)
{
	const auto rules = RulesOf(world, identities, content);
	for (auto [entity, reports] : world.Registry().view<World::Reports>().each())
		AddReport(world, *rules, reports, venueId);
}


void Publish(SimWorld &world, World::Identities &identities, const Content::ContentSet &content)
{
	const auto rules = RulesOf(world, identities, content);
	entt::registry &registry = world.Registry();
	const auto held = registry.view<World::Reports>();
	World::Reports &reports = registry.emplace_or_replace<World::Reports>(
	    held.begin() == held.end() ? registry.create() : *held.begin());
	reports.windowSteps = rules->windowSteps;
	for (const std::string &venueId : rules->venueOrder)
		AddReport(world, *rules, reports, venueId);
}


namespace
{
std::optional<std::int64_t> PriceForTender(
    entt::registry &registry, const Rules &rules, const std::string &venueId, const std::string &itemId,
    std::uint64_t step)
{
	const Good *pGood = GoodAt(rules, venueId, itemId);
	if (!pGood)
		return std::nullopt;
	const std::vector<const World::Order *> asks = Makers(registry, venueId, itemId, Side::Buy, step);
	return asks.empty() ? pGood->native.Raw() : asks.front()->limit;
}
} // namespace


std::optional<std::int64_t> Budget(std::int64_t price, double units, double urgency)
{
	const std::optional<std::int64_t> cost = Cost(price, units, true);
	if (!cost || !(urgency >= 0.0))
		return std::nullopt;
	const double budget = std::ceil(static_cast<double>(*cost) * (1.0 + urgency));
	if (!(budget < 0x1p63))
		return std::nullopt;
	return static_cast<std::int64_t>(budget);
}


namespace
{
// Reliefs, on rules made already.
std::vector<Relief> ReliefsBy(entt::registry &registry, const Rules &rules, std::uint64_t step)
{
	const Rules *pRules = &rules;
	std::vector<Relief> reliefs;
	for (const Economy &economy : pRules->economies)
	{
		if (economy.venueId.empty())
			continue;
		const double population =
		    registry
		        .get<const World::Region>(pRules->identities.Require(Kind::Region, economy.regionId))
		        .population;
		const World::Pantry &pantry = registry.get<const World::Pantry>(
		    pRules->identities.Require(Kind::Household, economy.regionId));
		for (const Need &need : pRules->needs)
		{
			const auto unmet = std::ranges::find(pantry.unmet, need.needId, &World::Unmet::needId);
			if (unmet == pantry.unmet.end() || !(unmet->pressure > kReliefPressure))
				continue;
			std::optional<std::int64_t> cheapest;
			const std::string *pItem = nullptr;
			for (const std::string &itemId : need.items)
				if (const std::optional<std::int64_t> price =
				        PriceForTender(registry, *pRules, economy.venueId, itemId, step);
				    price && (!cheapest || *price < *cheapest))
				{
					cheapest = price;
					pItem = &itemId;
				}
			if (!cheapest)
				continue;
			const double unitsPerTote = pRules->unitsPerTote.at(*pItem);
			const double shortfall = need.perThousandPerDay * population / 1'000.0 * unmet->pressure;
			const double totes = std::ceil(shortfall / unitsPerTote);
			const std::optional<std::int64_t> budget =
			    totes < 0x1p63
			        ? Budget(*cheapest, totes * unitsPerTote, kReliefUrgency * unmet->pressure)
			        : std::nullopt;
			if (!budget)
				continue;
			reliefs.push_back(
			    {economy.regionId, need.needId, economy.venueId, *pItem,
			     static_cast<std::uint64_t>(totes), *budget});
		}
	}
	return reliefs;
}
} // namespace


Pricer MakePricer(SimWorld &world, World::Identities &identities, const Content::ContentSet &content)
{
	const World::FromContent<Rules> rules = RulesOf(world, identities, content);
	return {
	    [rules](SimWorld &on, std::string_view venueId, std::string_view itemId)
	    {
		    return PriceForTender(
		        on.Registry(), *rules, std::string{venueId}, std::string{itemId}, on.Clock().Step());
	    },
	    [rules](SimWorld &on) { return ReliefsBy(on.Registry(), *rules, on.Clock().Step()); }};
}
} // namespace Manifest::Trade
