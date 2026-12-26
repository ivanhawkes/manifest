#include "Hosted.h"
#include "Scenario.h"
#include "TestHelpers.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <jettison/serialise/Archive.h>
#include <jettison/sim/SimWorld.h>

#include <manifest/company/Company.h>
#include <manifest/host/Start.h>
#include <manifest/trade/Economy.h>
#include <manifest/trade/Trade.h>
#include <manifest/travel/Travel.h>
#include <manifest/types/Pricing.h>
#include <manifest/world/Customs.h>
#include <manifest/world/Haulage.h>
#include <manifest/world/World.h>

using namespace Manifest::Trade;
using Jettison::Sim::SimWorld;
using Manifest::Content::ContentSet;
using Manifest::World::Kind;
namespace Content = Manifest::Content;
namespace World = Manifest::World;

namespace
{
constexpr std::string_view kPhestos = "VenueKaupangr";
constexpr std::string_view kBriseis = "VenueBreidablik";
constexpr std::string_view kPhestosHighlands = "RegionPhestosHighlands";
constexpr std::string_view kBriseisCoast = "RegionBriseisCoast";
constexpr std::string_view kMedical = "ItemBasicMedicalSupplies";
constexpr std::string_view kCopper = "ItemCopper";
constexpr std::string_view kPassengers = "ItemPassengers";


const ContentSet &Trading()
{
	return Manifest::Test::Scenario("trading");
}


Content::ScenarioDefinition &ScenarioOf(ContentSet &content)
{
	return content.scenarios.at(content.scenario);
}


Content::MarketEntry &Entry(ContentSet &content, std::string_view venueId, std::string_view itemId)
{
	for (Content::VenueDefinition &venue : ScenarioOf(content).venues)
		if (venue.venueId == venueId)
			for (Content::MarketEntry &entry : venue.market)
				if (entry.itemId == itemId)
					return entry;
	FAIL("no such market entry");
	throw;
}


// One employer making one good, Briseis's medical supplies, a tote every 600 s at the full rate for a
// wage bill of 164 credits (a quarter of the tote's 656.25 at base price, to the nearest), and no
// households: every other row's region cleared and both regions empty.
ContentSet OneBatch()
{
	ContentSet content = Trading();
	content.tuning.production.batchSeconds = 600.0;
	content.tuning.production.wageShare = 0.25;
	for (Content::RegionDefinition &region : ScenarioOf(content).regions)
		region.population = 0.0;
	for (Content::VenueDefinition &venue : ScenarioOf(content).venues)
		for (Content::MarketEntry &entry : venue.market)
			entry.regionId.clear();
	Content::MarketEntry &medical = Entry(content, kBriseis, kMedical);
	medical.regionId = kBriseisCoast;

	// 144 totes of 43.75 kg a day, wanted as much, so its price stays near its base, over its floor.
	medical.production = 6'300.0;
	medical.demand = 6'300.0;
	return content;
}


// The trading scenario as the host starts it, the brokers' first quotes made, on one-second steps.
struct Hosted
{
	explicit Hosted(ContentSet set = Trading())
	    : content{std::move(set)},
	      identities{
	          (Manifest::Company::RegisterTypes(), RegisterTypes(), World::RegisterWorld(world))},
	      requests{Manifest::Command::RegisterRequests(world, identities)}
	{
		Manifest::Travel::Fleet &fleet =
		    Manifest::Travel::Register(world, requests, identities, content);
		Manifest::Company::RegisterCommands(world, requests, identities, fleet, content);
		Register(world, requests, identities, content);
		World::CreateInitialState(world, identities, content);
		Manifest::Travel::OpenStations(world, fleet);
		Quote(world, identities, content);
	}


	void StepTo(std::uint64_t step)
	{
		while (world.Clock().Step() < step)
			world.Step();
	}


	template <typename T> const T &Get(Kind kind, std::string_view id) const
	{
		const entt::entity entity = identities.Find(kind, std::string{id});
		REQUIRE(entity != entt::null);
		return world.Registry().get<const T>(entity);
	}


	std::int64_t Balance(Kind kind, std::string_view id) const
	{
		return Get<World::Account>(kind, id).balance;
	}


	// The owner's totes of the item at the venue, available and reserved.
	std::uint64_t Totes(
	    Kind kind, std::string_view id, std::string_view venue, std::string_view item) const
	{
		for (const World::Holding &holding : Get<World::Stock>(kind, id).holdings)
			if (holding.venueId == venue && holding.itemId == item)
				return holding.available + holding.reserved;
		return 0;
	}


	// The request admitted, as the actor's next, and run in the next step.
	template <typename T>
	Manifest::Command::Result Run(
	    const Manifest::Command::Actor &actor, std::string_view command, std::uint32_t version,
	    const T &payload)
	{
		return Manifest::Test::RunNext(world, requests, actor, command, version, payload);
	}


	// A resting ask of a company's, "CompanyA" made at first, for the totes of the item at the venue,
	// which never lapses: an offer the economy's buyers meet on the book.
	void Offer(std::string_view venue, std::string_view item, std::uint64_t totes, std::int64_t limit)
	{
		entt::registry &registry = world.Registry();
		entt::entity company = identities.Find(Kind::Company, "CompanyA");
		if (company == entt::null)
		{
			company = identities.Create(registry, Kind::Company, "CompanyA");
			registry.emplace<World::Stock>(company);
			registry.emplace<World::Account>(
			    identities.Create(registry, Kind::CompanyAccount, "CompanyA"));
		}
		std::vector<World::Holding> &holdings = registry.get<World::Stock>(company).holdings;
		const auto held = std::ranges::find_if(
		    holdings, [&](const World::Holding &holding)
		    { return holding.venueId == venue && holding.itemId == item; });
		if (held == holdings.end())
		{
			holdings.push_back({std::string{venue}, std::string{item}, 0, totes});
			std::ranges::sort(
			    holdings, {}, [](const World::Holding &holding)
			    { return std::tie(holding.venueId, holding.itemId); });
		}
		else
			held->reserved += totes;
		World::Order order;
		order.ownerKind = Kind::Company;
		order.ownerId = "CompanyA";
		order.venueId = venue;
		order.itemId = item;
		order.side = World::Side::Sell;
		order.limit = limit;
		order.totes = totes;
		order.remaining = totes;
		std::string id = identities.MustIssue(Kind::Order);
		order.sequence = identities.LastIssued(Kind::Order);
		registry.emplace<World::Order>(
		    identities.MustCreate(registry, Kind::Order, std::move(id)), std::move(order));
	}


	World::Region &RegionOf(std::string_view id)
	{
		const entt::entity entity = identities.Find(Kind::Region, std::string{id});
		REQUIRE(entity != entt::null);
		return world.Registry().get<World::Region>(entity);
	}


	World::Organisation &GovernorOf(std::string_view region)
	{
		return world.Registry().get<World::Organisation>(
		    identities.Find(Kind::Organisation, RegionOf(region).governorId));
	}


	// The region's people without what they had in store of the item, as if it had run out.
	void Empty(std::string_view region, std::string_view item)
	{
		std::erase_if(
		    world.Registry()
		        .get<World::Pantry>(identities.Find(Kind::Household, std::string{region}))
		        .store,
		    [&](const World::Hauled &each) { return each.itemId == item; });
	}


	// The totes of the item on the ground or on the way up that the region's employer has made.
	std::uint64_t Unhauled(std::string_view region, std::string_view item) const
	{
		std::uint64_t totes = 0;
		for (const World::Hauled &each : Get<World::Production>(Kind::Employer, region).made)
			if (each.itemId == item)
				totes += each.ground + each.moving;
		return totes;
	}


	// The totes of the item on the ground, and on their way down to it, for the employer's own use.
	std::pair<std::uint64_t, std::uint64_t> Stored(std::string_view region, std::string_view item) const
	{
		for (const World::Hauled &each : Get<World::Production>(Kind::Employer, region).store)
			if (each.itemId == item)
				return {each.ground, each.moving};
		return {0, 0};
	}


	double Opened(std::string_view region, std::string_view item) const
	{
		for (const World::Opened &opened : Get<World::Pantry>(Kind::Household, region).opened)
			if (opened.itemId == item)
				return opened.quantity;
		return 0.0;
	}

	ContentSet content;
	SimWorld world{1.0, 0};
	World::Identities &identities;
	Manifest::Command::Requests &requests;
};
} // namespace


TEST_CASE("The work rate falls with health and happiness, each from 1 to its own floor")
{
	Content::ConditionTuning tuning;
	tuning.healthWorkFloor = 0.65;
	tuning.happinessWorkFloor = 0.5;
	CHECK(WorkRate(100.0, 100.0, tuning) == doctest::Approx(1.0));
	CHECK(WorkRate(0.0, 100.0, tuning) == doctest::Approx(0.65));
	CHECK(WorkRate(100.0, 0.0, tuning) == doctest::Approx(0.5));
	CHECK(WorkRate(50.0, 50.0, tuning) == doctest::Approx(0.61875));
	CHECK(WorkRate(0.0, 0.0, tuning) == doctest::Approx(0.325));
	for (double condition = 0.0; condition < 100.0; condition += 10.0)
	{
		CHECK(WorkRate(condition, 70.0, tuning) < WorkRate(condition + 10.0, 70.0, tuning));
		CHECK(WorkRate(70.0, condition, tuning) < WorkRate(70.0, condition + 10.0, tuning));
	}
}


TEST_CASE("Severity weighs each need's unmet share, capped, over the needs required")
{
	// Two needs, one met and one half met.
	const NeedMet half[]{{1.0, 10.0, 10.0}, {1.0, 4.0, 2.0}};
	CHECK(Severity(half) == doctest::Approx(0.25));

	// Food and water met, no medical supplies: a third; a surplus of food makes up for none of it.
	const NeedMet medical[]{{1.0, 8.68, 8.68}, {1.0, 52.08, 52.08}, {1.0, 0.087, 0.0}};
	CHECK(Severity(medical) == doctest::Approx(1.0 / 3.0));
	const NeedMet surplus[]{{1.0, 8.68, 100.0}, {1.0, 52.08, 52.08}, {1.0, 0.087, 0.0}};
	CHECK(Severity(surplus) == doctest::Approx(1.0 / 3.0));

	// A need with nothing required is left out, and with none required there is no shortage.
	const NeedMet unrequired[]{{1.0, 0.0, 0.0}, {1.0, 4.0, 4.0}};
	CHECK(Severity(unrequired) == 0.0);
	CHECK(Severity({}) == 0.0);

	// The weights, not the quantities, set importance.
	const NeedMet weighted[]{{3.0, 1.0, 0.0}, {1.0, 1'000.0, 1'000.0}};
	CHECK(Severity(weighted) == doctest::Approx(0.75));

	// Each need's lack takes its own points of health, whatever its weight, and no surplus gives any
	// back.
	const NeedMet lost[]{
	    {1.0, 4.0, 2.0, 16.0}, {0.5, 3.0, 0.0, 16.0}, {1.0, 1.0, 9.0, 16.0}, {1.0, 0.0, 0.0, 16.0}};
	CHECK(HealthLost(lost) == doctest::Approx(24.0));
	CHECK(HealthLost({}) == 0.0);
}


TEST_CASE(
    "Health settles at what a region's supplies keep it at, and happiness where its people's lives do")
{
	const Content::ConditionTuning &tuning = Trading().tuning.condition;
	constexpr double kTurn = 1.0 / 60.0;
	const auto after = [&](Condition condition, double hours, double lost, double happiness)
	{
		for (int turn = 0; turn < static_cast<int>(hours * 60.0); ++turn)
			condition = Updated(condition, lost, happiness, kTurn, tuning);
		return condition;
	};

	// An hour with none of any need takes about 1 of health, and of nothing to be happy for about 2.6.
	const Condition hour = after({100.0, 100.0}, 1.0, 80.0, 0.0);
	CHECK(hour.health == doctest::Approx(98.94).epsilon(0.001));
	CHECK(hour.happiness == doctest::Approx(97.4).epsilon(0.001));

	// No water, for months, costs 16 of health, and nothing at all leaves 20, from above and from
	// below.
	constexpr double kMonths = 2'000.0;
	CHECK(after({100.0, 100.0}, kMonths, 16.0, 70.0).health == doctest::Approx(84.0).epsilon(0.001));
	CHECK(after({100.0, 100.0}, kMonths, 80.0, 70.0).health == doctest::Approx(20.0).epsilon(0.001));
	CHECK(after({0.0, 0.0}, kMonths, 80.0, 70.0).health == doctest::Approx(20.0).epsilon(0.001));
	CHECK(after({0.0, 0.0}, kMonths, 80.0, 70.0).happiness == doctest::Approx(70.0).epsilon(0.001));

	// Happiness past 100 is held there.
	CHECK(after({100.0, 100.0}, 1.0, 0.0, 120.0).happiness == 100.0);
}


TEST_CASE("A region's classes earn and pay by their shares, and those who cannot pay are paid for")
{
	const std::vector<Content::PopulationClass> classes{
	    {"Poor", 0.5, 0.1, 0.0}, {"Rich", 0.5, 0.9, 1.0}};
	std::vector<World::ClassHome> homes(2);
	Earn(homes, classes, 1'000.0);
	CHECK(homes[0].funds == doctest::Approx(100.0));
	CHECK(homes[1].funds == doctest::Approx(900.0));
	const double people[]{0.5, 0.5};
	PayTogether(homes, people, 100.0);
	CHECK(homes[0].funds == doctest::Approx(50.0));
	CHECK(homes[1].funds == doctest::Approx(850.0));

	// The poor's half of 200 is more than they have; the rich pay the rest.
	PayTogether(homes, people, 200.0);
	CHECK(homes[0].funds == 0.0);
	CHECK(homes[1].funds == doctest::Approx(700.0));
	PayTogether(homes, people, 10'000.0);
	CHECK(homes[1].funds == 0.0);
}


TEST_CASE("What people own wears out unless they buy more, and their happiness goes by their numbers")
{
	const Content::HappinessTuning &tuning = Trading().tuning.happiness;
	CHECK(Afforded(5.0, 10.0) == 0.5);
	CHECK(Afforded(50.0, 10.0) == 1.0);
	CHECK(Afforded(0.0, 0.0) == 1.0);

	// Buying nothing for a day wears a fourteenth of what is owned, and a third of what is new.
	const World::ClassHome worn = Furnished({0.0, 1.0, 1.0}, 0.0, 1.0, tuning);
	CHECK(worn.possessions == doctest::Approx(13.0 / 14.0));
	CHECK(worn.lately == doctest::Approx(2.0 / 3.0));
	CHECK(Furnished({0.0, 0.5, 0.5}, 1.0, 1.0, tuning).possessions > 0.5);

	// The top hundredth going without barely shows; the other ninety-nine going without does.
	const std::vector<Content::PopulationClass> classes{
	    {"Many", 0.99, 0.5, 0.5}, {"Few", 0.01, 0.5, 0.5}};
	const std::vector<World::ClassHome> all{{0.0, 1.0, 1.0}, {0.0, 1.0, 1.0}};
	const std::vector<World::ClassHome> many{{0.0, 1.0, 1.0}, {0.0, 0.0, 0.0}};
	const std::vector<World::ClassHome> few{{0.0, 0.0, 0.0}, {0.0, 1.0, 1.0}};
	CHECK(Contentment(all, classes, 1.0, tuning) == doctest::Approx(80.0));
	CHECK(Contentment(many, classes, 1.0, tuning) == doctest::Approx(79.4));
	CHECK(Contentment(few, classes, 1.0, tuning) == doctest::Approx(20.6));
	CHECK(Contentment(all, classes, 0.5, tuning) == doctest::Approx(70.0));
}


TEST_CASE("Withholding is the rate's share of the gross paid, its parts of a credit carried")
{
	const Withholding hundred = Withhold(100, 0, 1000);
	CHECK(hundred.households == 90);
	CHECK(hundred.treasury == 10);
	CHECK(hundred.carry == 0);

	// Ten one-credit payments withhold what one of ten does.
	std::int64_t carry = 0;
	std::int64_t households = 0;
	std::int64_t treasury = 0;
	for (int payment = 0; payment < 10; ++payment)
	{
		const Withholding paid = Withhold(1, carry, 1000);
		CHECK(paid.households + paid.treasury == 1);
		households += paid.households;
		treasury += paid.treasury;
		carry = paid.carry;
	}
	CHECK(households == 9);
	CHECK(treasury == 1);
	CHECK(carry == 0);
	CHECK(Withhold(7, 0, 0).households == 7);

	// A rate that is no whole fraction: 12.5% of 10 is a credit and a quarter, the quarter carried.
	const Withholding ten = Withhold(10, 0, 1250);
	CHECK(ten.treasury == 1);
	CHECK(ten.carry == 2500);
	CHECK(Withhold(10, ten.carry, 1250).treasury == 1);
	CHECK(Withhold(10, 7500, 1250).treasury == 2);

	// A carry made at one rate is a part of a credit at another.
	CHECK(Withhold(1, 6000, 5000).treasury == 1);
	CHECK(Withhold(1, 6000, 5000).carry == 1000);

	// The whole of the most a ledger holds, the carry with it, and never more than the gross.
	const Withholding most = Withhold(std::numeric_limits<std::int64_t>::max(), 9999, 10'000);
	CHECK(most.treasury == std::numeric_limits<std::int64_t>::max());
	CHECK(most.households == 0);
	CHECK(most.carry == 9999);
}


TEST_CASE("A batch's wages are earned with its work, rounded down, and all of them at its end")
{
	CHECK(Earned(100, 0.0, 600.0) == 0);
	CHECK(Earned(100, 243.0, 600.0) == 40);
	CHECK(Earned(100, 240.0, 600.0) == 40);
	CHECK(Earned(100, 599.0, 600.0) == 99);
	CHECK(Earned(100, 600.0, 600.0) == 100);
}


TEST_CASE("Work added many times at once is to the bit what adding it a step at a time makes")
{
	const auto stepped = [](double progress, double work, std::uint64_t times)
	{
		for (std::uint64_t step = 0; step < times; ++step)
			progress += work;
		return progress;
	};

	// Across binary exponents, from 0, with work that rounds away, and ties to even at 2^53.
	for (const auto &[progress, work, times] : std::vector<std::tuple<double, double, std::uint64_t>>{
	         {0.0, 0.1, 10'000},
	         {0.0, 0.9375, 5'000},
	         {599.5, 0.5625, 3'600},
	         {1.0, 1.0 / 3.0, 100'000},
	         {1e6, 1e-11, 1'000},
	         {1e6, 0x1p-34, 4'000},
	         {0x1p53, 1.0, 7},
	         {0x1p52 + 1.0, 0.5, 9},
	         {12.25, 0.0, 50},
	         {3.0, 0.7071067811865476, 777'777}})
	{
		CAPTURE(progress);
		CAPTURE(work);
		CHECK(Added(progress, work, times) == stepped(progress, work, times));
	}
}


TEST_CASE("A batch reserves its wages, pays them as it works, and sells its goods to the broker")
{
	Hosted hosted{OneBatch()};
	const std::int64_t households = hosted.Balance(Kind::HouseholdAccount, kBriseisCoast);
	const std::int64_t treasury = hosted.Balance(Kind::PublicAccount, kBriseisCoast);
	const std::uint64_t brokered = hosted.Totes(Kind::Broker, kBriseis, kBriseis, kMedical);

	hosted.world.Step();
	const auto &production = hosted.Get<World::Production>(Kind::Employer, kBriseisCoast);
	REQUIRE(production.batches.size() == 1);
	CHECK(production.batches[0].totes == 1);
	CHECK(production.batches[0].duration == 600.0);
	CHECK(production.batches[0].wages == 164);
	CHECK(production.batches[0].progress == 1.0);
	CHECK(hosted.Balance(Kind::EmployerAccount, kBriseisCoast) == 1'000'000 - 164);

	// Phestos's employer makes nothing, and reserves nothing.
	CHECK(hosted.Get<World::Production>(Kind::Employer, kPhestosHighlands).batches.empty());
	CHECK(hosted.Balance(Kind::EmployerAccount, kPhestosHighlands) == 1'000'000);

	// The turn's last step pays what 60 s of 600 have earned, 16 credits: 1 withheld, 0.6 carried.
	hosted.StepTo(60);
	CHECK(production.batches[0].paid == 16);
	CHECK(production.taxCarry == 6000);
	CHECK(hosted.Balance(Kind::HouseholdAccount, kBriseisCoast) == households + 15);
	CHECK(hosted.Balance(Kind::PublicAccount, kBriseisCoast) == treasury + 1);

	// At 600 s the tote is made and the rest is paid: 164 gross in all, 16 of it withheld and 0.4
	// carried, however the payments split. The tote waits on the ground for the hour's round.
	hosted.StepTo(599);
	REQUIRE(production.batches.size() == 1);
	hosted.world.Step();
	CHECK(production.batches.empty());
	CHECK(production.taxCarry == 4000);
	CHECK(hosted.Balance(Kind::HouseholdAccount, kBriseisCoast) == households + 148);
	CHECK(hosted.Balance(Kind::PublicAccount, kBriseisCoast) == treasury + 16);
	CHECK(hosted.Totes(Kind::Employer, kBriseisCoast, kBriseis, kMedical) == 0);
	CHECK(hosted.Unhauled(kBriseisCoast, kMedical) == 1);
	CHECK(hosted.Totes(Kind::Broker, kBriseis, kBriseis, kMedical) == brokered);

	// Landed, it is sold to the broker at its bid that turn.
	hosted.StepTo(7'200);
	CHECK(hosted.Totes(Kind::Employer, kBriseisCoast, kBriseis, kMedical) == 0);
	CHECK(hosted.Totes(Kind::Broker, kBriseis, kBriseis, kMedical) == brokered + 6);

	// The next batch starts on the next step.
	hosted.world.Step();
	CHECK(production.batches.size() == 1);
}


TEST_CASE("Room short of what waits is shared by what each load wants, and none is made or lost")
{
	using Loads = std::vector<std::uint64_t>;
	CHECK(Rationed(Loads{3, 5}, 8) == Loads{3, 5});
	CHECK(Rationed(Loads{10, 30}, 20) == Loads{5, 15});
	CHECK(Rationed(Loads{1, 1, 1}, 2) == Loads{1, 1, 0});
	CHECK(Rationed(Loads{4, 0, 9}, 0) == Loads{0, 0, 0});
	CHECK(Rationed(Loads{}, 5) == Loads{});
}


TEST_CASE(
    "What is made from the land waits for the hour's round, is paid for once and lands an hour on")
{
	Hosted hosted{OneBatch()};
	const auto made = [&hosted]
	{ return hosted.Get<World::Production>(Kind::Employer, kBriseisCoast).made; };
	const auto haulage = [&hosted] { return hosted.Get<World::Haulage>(Kind::Market, kBriseis); };
	const std::uint64_t brokered = hosted.Totes(Kind::Broker, kBriseis, kBriseis, kMedical);
	hosted.StepTo(3'599);
	CHECK(made() == std::vector<World::Hauled>{{std::string{kBriseis}, std::string{kMedical}, 5, 0}});

	// The turn's payroll comes first, 16 credits of it; six totes of 656.25 credits are 39.4 at 1%, so
	// 40, half the crew's, 2 of theirs withheld.
	const std::int64_t employer = hosted.Balance(Kind::EmployerAccount, kBriseisCoast);
	const std::int64_t venue = hosted.Balance(Kind::VenueAccount, kBriseis);
	hosted.world.Step();
	CHECK(made() == std::vector<World::Hauled>{{std::string{kBriseis}, std::string{kMedical}, 0, 6}});
	CHECK(haulage() == World::Haulage{20, 6, 0, 0});
	CHECK(hosted.Balance(Kind::EmployerAccount, kBriseisCoast) == employer - 40);
	CHECK(hosted.Balance(Kind::VenueAccount, kBriseis) == venue + 20);
	CHECK(hosted.Totes(Kind::Broker, kBriseis, kBriseis, kMedical) == brokered);

	// Saved on their way, they land as they would have.
	Hosted loaded{OneBatch()};
	loaded.world.Load(hosted.world.Save());
	hosted.StepTo(7'199);
	CHECK(hosted.Totes(Kind::Broker, kBriseis, kBriseis, kMedical) == brokered);
	CHECK(hosted.Balance(Kind::VenueAccount, kBriseis) == venue + 20);
	hosted.world.Step();
	loaded.StepTo(7'200);
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
	CHECK(hosted.Totes(Kind::Broker, kBriseis, kBriseis, kMedical) == brokered + 6);

	// Fast-forwarded, the rounds come at the same steps.
	Hosted forwarded{OneBatch()};
	Manifest::Host::ForwardTo(forwarded.world, 7'200);
	CHECK(forwarded.world.StateHash() == hosted.world.StateHash());

	// A save of goods on the ground out of order is refused.
	hosted.world.Registry()
	    .get<World::Production>(hosted.identities.Find(Kind::Employer, std::string{kBriseisCoast}))
	    .made.assign(2, {std::string{kBriseis}, std::string{kMedical}, 1, 0});
	CHECK_THROWS_WITH_AS(
	    loaded.world.Load(hosted.world.Save()), doctest::Contains("on the ground"),
	    Jettison::Serialise::FormatError);
}


TEST_CASE("Full shuttles leave the rest on the ground, and an employer with nothing is carried anyway")
{
	ContentSet content = OneBatch();
	content.tuning.haulage.leastTotesPerHour = 4;
	content.tuning.haulage.headroom = 0.01;
	Hosted hosted{content};
	hosted.StepTo(3'599);
	hosted.world.Registry()
	    .get<World::Account>(hosted.identities.Find(Kind::EmployerAccount, std::string{kBriseisCoast}))
	    .balance = 0;
	const std::int64_t venue = hosted.Balance(Kind::VenueAccount, kBriseis);
	hosted.world.Step();
	CHECK(hosted.Get<World::Haulage>(Kind::Market, kBriseis) == World::Haulage{4, 4, 0, 2});
	CHECK(
	    hosted.Get<World::Production>(Kind::Employer, kBriseisCoast).made ==
	    std::vector<World::Hauled>{{std::string{kBriseis}, std::string{kMedical}, 2, 4}});
	CHECK(hosted.Balance(Kind::VenueAccount, kBriseis) == venue);
	CHECK(hosted.Balance(Kind::EmployerAccount, kBriseisCoast) == 0);
}


TEST_CASE("What people buy goes down to them at the hour, saved on its way as it was")
{
	constexpr std::string_view kWater = "ItemDrinkingWater";
	Hosted hosted;
	hosted.StepTo(3'599);
	const std::uint64_t bought = hosted.Totes(Kind::Household, kPhestosHighlands, kPhestos, kWater);
	REQUIRE(bought > 0);
	const auto water = [&hosted, kWater]
	{
		const std::vector<World::Hauled> &store =
		    hosted.Get<World::Pantry>(Kind::Household, kPhestosHighlands).store;
		const auto found = std::ranges::find(store, kWater, &World::Hauled::itemId);
		REQUIRE(found != store.end());
		return *found;
	};
	CHECK(water().moving == 0);
	const std::int64_t venue = hosted.Balance(Kind::VenueAccount, kPhestos);
	hosted.world.Step();
	CHECK(water().moving == bought);
	CHECK(hosted.Get<World::Haulage>(Kind::Market, kPhestos).down >= bought);
	CHECK(hosted.Balance(Kind::VenueAccount, kPhestos) > venue);

	Hosted loaded;
	loaded.world.Load(hosted.world.Save());
	hosted.StepTo(7'199);
	const std::uint64_t ground = water().ground;
	CHECK(water().moving == bought);
	hosted.world.Step();
	CHECK(water().ground + 1 >= ground + bought);
	loaded.StepTo(7'200);
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
}


TEST_CASE("An employer digs its region's reserve of a good and, once it is gone, makes no more")
{
	ContentSet content = OneBatch();
	for (Content::RegionDefinition &region : ScenarioOf(content).regions)
		if (region.regionId == kBriseisCoast)
			region.deposits = {{std::string{kMedical}, 3}};
	Hosted hosted{content};
	const auto left = [&hosted]
	{ return hosted.Get<World::Deposits>(Kind::Region, kBriseisCoast).reserves.at(0).totes; };
	hosted.world.Step();
	CHECK(left() == 2);
	hosted.StepTo(3'000);
	CHECK(left() == 0);
	CHECK(hosted.Get<World::Production>(Kind::Employer, kBriseisCoast).batches.empty());
	CHECK(
	    hosted.Get<World::Production>(Kind::Employer, kBriseisCoast).made ==
	    std::vector<World::Hauled>{{std::string{kBriseis}, std::string{kMedical}, 3, 0}});
}


TEST_CASE("People eat only what was brought down to them, and go short where no shuttle has the room")
{
	const auto shortIntervals = [](double headroom)
	{
		ContentSet content = Trading();
		content.tuning.haulage.headroom = headroom;
		content.tuning.haulage.leastTotesPerHour = 1;
		Hosted hosted{content};
		Manifest::Host::ForwardTo(hosted.world, 8 * 3'600);
		return hosted.Get<World::Pantry>(Kind::Household, kPhestosHighlands).shortIntervals;
	};
	CHECK(shortIntervals(Trading().tuning.haulage.headroom) == 0);
	CHECK(shortIntervals(0.01) > 0);
}


TEST_CASE("Staggered, the first batches are each part done, their wages reserved, spread over a batch")
{
	Hosted hosted;
	std::map<std::string, std::int64_t> before;
	for (const auto [entity, identity, production] :
	     hosted.world.Registry().view<const World::Identity, const World::Production>().each())
		before.emplace(identity.id, hosted.Balance(Kind::EmployerAccount, identity.id));
	Stagger(hosted.world, hosted.identities, hosted.content);
	std::array<int, 4> quarters{};
	int batches = 0;
	for (const auto [entity, identity, production] :
	     hosted.world.Registry().view<const World::Identity, const World::Production>().each())
	{
		CHECK_FALSE(World::Broken(production));
		std::int64_t wages = 0;
		for (const World::Batch &batch : production.batches)
		{
			wages += batch.wages;
			++quarters.at(static_cast<std::size_t>(4.0 * batch.progress / batch.duration));
			++batches;
		}
		CHECK(hosted.Balance(Kind::EmployerAccount, identity.id) == before.at(identity.id) - wages);
	}
	REQUIRE(batches >= 8);
	for (const int quarter : quarters)
		CHECK(std::abs(quarter - batches / 4) <= 2);
}


TEST_CASE("An employer keeps what its broker's bids do not pay its wages for")
{
	ContentSet content = OneBatch();

	// Wanted nowhere, its native price is a fiftieth of its base, under its wages.
	Entry(content, kBriseis, kMedical).demand = 0.0;
	Hosted hosted{std::move(content)};
	const std::uint64_t brokered = hosted.Totes(Kind::Broker, kBriseis, kBriseis, kMedical);
	hosted.StepTo(7'200);
	CHECK(hosted.Totes(Kind::Employer, kBriseisCoast, kBriseis, kMedical) > 0);
	CHECK(hosted.Totes(Kind::Broker, kBriseis, kBriseis, kMedical) == brokered);
	for (const auto [entity, order] : hosted.world.Registry().view<const World::Order>().each())
		CHECK(order.ownerKind != Kind::Employer);
}

TEST_CASE(
    "An employer's sale takes what the bids do though its side of the book is full, and keeps the rest")
{
	Hosted hosted{OneBatch()};
	entt::registry &registry = hosted.world.Registry();
	const std::uint64_t brokered = hosted.Totes(Kind::Broker, kBriseis, kBriseis, kMedical);

	// A company's 64 asks far over any bid fill the side the employer's sale would rest on.
	for (std::size_t each = 0; each < Manifest::Trade::kMaxRestingOrders; ++each)
		hosted.Offer(kBriseis, kMedical, 1, std::int64_t{1'000'000} * 1'000'000);
	registry.get<World::Stock>(hosted.identities.Find(Kind::Employer, std::string{kBriseisCoast}))
	    .holdings = {{std::string{kBriseis}, std::string{kMedical}, 1'000, 0}};
	hosted.StepTo(60);
	const std::uint64_t kept = hosted.Totes(Kind::Employer, kBriseisCoast, kBriseis, kMedical);
	CHECK(kept > 0);
	CHECK(kept < 1'000);
	CHECK(hosted.Totes(Kind::Broker, kBriseis, kBriseis, kMedical) == brokered + 1'000 - kept);
	std::size_t asks = 0;
	for (const auto [entity, order] : registry.view<const World::Order>().each())
	{
		CHECK(order.ownerKind != Kind::Employer);
		asks += order.ownerKind == Kind::Company ? 1 : 0;
	}
	CHECK(asks == Manifest::Trade::kMaxRestingOrders);
}


// OneBatch's medical supplies made by a recipe from copper, whose project unlocks it if asked for, the
// broker's stock of the medical supplies at their venue, and so the bids it posts, eight rungs of the
// batch: deep enough for a batch, whose output its bids alone price.
ContentSet Recipe(std::uint64_t copper, bool unlocked, std::uint64_t made = 40)
{
	ContentSet content = OneBatch();
	content.tuning.recipes.push_back(
	    {"RecipeTest", {{std::string{kCopper}, copper}}, {{std::string{kMedical}, made}}});
	if (unlocked)
	{
		Content::ProjectDefinition &project = content.tuning.projects.emplace_back();
		project.projectId = "ProjectTest";
		project.unlocksRecipe = "RecipeTest";
	}
	Content::MarketEntry &medical = Entry(content, kBriseis, kMedical);
	medical.recipeId = "RecipeTest";
	medical.stock = 8 * made;
	return content;
}


TEST_CASE("At half the work rate a batch takes twice as long, for the same goods and wages")
{
	ContentSet content = OneBatch();

	// Happiness at 0 halves the rate; a recovery too small to move it keeps it there.
	for (Content::RegionDefinition &region : ScenarioOf(content).regions)
		region.happiness = 0.0;
	content.tuning.condition.happinessPerHour = 1e-300;
	Hosted hosted{std::move(content)};
	const std::int64_t households = hosted.Balance(Kind::HouseholdAccount, kBriseisCoast);
	hosted.StepTo(1'199);
	const auto &production = hosted.Get<World::Production>(Kind::Employer, kBriseisCoast);
	REQUIRE(production.batches.size() == 1);
	CHECK(production.batches[0].progress == doctest::Approx(599.5));
	hosted.world.Step();
	CHECK(production.batches.empty());
	CHECK(production.taxCarry == 4000);
	CHECK(hosted.Balance(Kind::HouseholdAccount, kBriseisCoast) == households + 148);
}


TEST_CASE(
    "A recipe's batch starts with its inputs, bought from the broker while it pays, and keeps the next")
{
	constexpr std::uint64_t kDuration = 24'000;

	// Forty totes of medical supplies, some 26,250 credits at base price, from the copper.
	const auto recipe = [](std::uint64_t copper, bool unlocked) { return Recipe(copper, unlocked); };
	Hosted hosted{recipe(1, false)};
	const auto &production = hosted.Get<World::Production>(Kind::Employer, kBriseisCoast);
	const std::uint64_t brokered = hosted.Totes(Kind::Broker, kBriseis, kBriseis, kCopper);
	REQUIRE(brokered >= 2);
	hosted.StepTo(59);
	CHECK(production.batches.empty());

	// The turn's last step buys the tote, which waits at the station for the hour's round (L128).
	hosted.world.Step();
	CHECK(hosted.Totes(Kind::Employer, kBriseisCoast, kBriseis, kCopper) == 1);
	CHECK(hosted.Totes(Kind::Broker, kBriseis, kBriseis, kCopper) == brokered - 1);
	const std::int64_t funds = hosted.Balance(Kind::EmployerAccount, kBriseisCoast);
	CHECK(funds < 1'000'000);
	hosted.StepTo(3'599);
	CHECK(hosted.Totes(Kind::Employer, kBriseisCoast, kBriseis, kCopper) == 1);
	CHECK(hosted.Balance(Kind::EmployerAccount, kBriseisCoast) == funds);
	CHECK(production.batches.empty());

	// It sets out, paid for once, at 1% of what it is worth at base prices.
	hosted.world.Step();
	const std::int64_t charge = World::ChargeOf(World::BaseWorth(hosted.content, kCopper, 1), 100);
	CHECK(hosted.Stored(kBriseisCoast, kCopper) == std::pair<std::uint64_t, std::uint64_t>{0, 1});
	CHECK(hosted.Balance(Kind::EmployerAccount, kBriseisCoast) == funds - charge);
	CHECK(hosted.Get<World::Haulage>(Kind::Market, kBriseis).down == 1);
	hosted.StepTo(7'199);
	CHECK(production.batches.empty());

	// Landed, the next step starts the batch with it, its wages a quarter of what it adds to the
	// copper's base price.
	hosted.world.Step();
	CHECK(hosted.Stored(kBriseisCoast, kCopper) == std::pair<std::uint64_t, std::uint64_t>{1, 0});
	CHECK(hosted.Balance(Kind::EmployerAccount, kBriseisCoast) == funds - charge);
	CHECK(production.batches.empty());
	hosted.world.Step();
	REQUIRE(production.batches.size() == 1);
	CHECK(production.batches[0].totes == 40);
	CHECK(production.batches[0].duration == kDuration);
	CHECK(production.batches[0].wages > 0);
	CHECK(production.batches[0].wages < 164 * 40);
	CHECK(production.store.empty());

	// The next batch's tote is bought, kept from sale and brought down while this one is worked, and no
	// more is.
	hosted.StepTo(7'500);
	CHECK(hosted.Totes(Kind::Employer, kBriseisCoast, kBriseis, kCopper) == 1);
	CHECK(hosted.Totes(Kind::Broker, kBriseis, kBriseis, kCopper) == brokered - 2);
	hosted.StepTo(20'000);
	CHECK(hosted.Stored(kBriseisCoast, kCopper) == std::pair<std::uint64_t, std::uint64_t>{1, 0});
	CHECK(hosted.Totes(Kind::Employer, kBriseisCoast, kBriseis, kCopper) == 0);

	// The step after its last starts the next, and what it made is on the ground, to be hauled up and
	// sold.
	hosted.StepTo(7'200 + kDuration - 1);
	CHECK(hosted.Unhauled(kBriseisCoast, kMedical) == 0);
	hosted.world.Step();
	CHECK(hosted.Unhauled(kBriseisCoast, kMedical) == 40);
	hosted.world.Step();
	REQUIRE(production.batches.size() == 1);
	CHECK(production.batches[0].progress == 1.0);

	// Steps passed over leave the bytes stepping does, across the first tote's landing with nothing
	// under way, the batch's end and the next's start.
	Hosted passed{recipe(1, false)};
	Manifest::Host::ForwardTo(passed.world, 7'200 + kDuration + 200);
	hosted.StepTo(7'200 + kDuration + 200);
	CHECK(passed.world.StateHash() == hosted.world.StateHash());
	CHECK(production.batches.size() == 1);

	// Copper worth more than what it makes is not bought.
	Hosted dear{recipe(10, false)};
	dear.StepTo(120);
	CHECK(dear.Totes(Kind::Employer, kBriseisCoast, kBriseis, kCopper) == 0);
	CHECK(dear.Balance(Kind::EmployerAccount, kBriseisCoast) == 1'000'000);

	// A recipe a project unlocks waits for it.
	Hosted locked{recipe(1, true)};
	locked.StepTo(120);
	CHECK(locked.Totes(Kind::Employer, kBriseisCoast, kBriseis, kCopper) == 0);
	locked.world.Registry()
	    .get<World::Knowledge>(locked.identities.Find(Kind::Region, std::string{kBriseisCoast}))
	    .recipes = {"RecipeTest"};
	Manifest::Host::ForwardTo(locked.world, 7'201);
	CHECK(locked.Get<World::Production>(Kind::Employer, kBriseisCoast).batches.size() == 1);

	// One that needs a skill waits for its region to know it (L31d).
	ContentSet skilled = recipe(1, false);
	skilled.tuning.recipes.back().skillId = "SkillAdvancedLithography";
	Hosted unskilled{std::move(skilled)};
	unskilled.StepTo(120);
	CHECK(unskilled.Totes(Kind::Employer, kBriseisCoast, kBriseis, kCopper) == 0);
	unskilled.world.Registry()
	    .get<World::Knowledge>(unskilled.identities.Find(Kind::Region, std::string{kBriseisCoast}))
	    .skills = {{"SkillAdvancedLithography", 1}};
	Manifest::Host::ForwardTo(unskilled.world, 7'201);
	CHECK(unskilled.Get<World::Production>(Kind::Employer, kBriseisCoast).batches.size() == 1);

	// One worked in a facility of its own waits for that to stand (L31c), its inputs not bought.
	ContentSet milled = recipe(1, false);
	milled.tuning.recipes.back().facility = Content::FacilityKind::SteelMill;
	Hosted waiting{std::move(milled)};
	waiting.StepTo(120);
	CHECK(waiting.Totes(Kind::Employer, kBriseisCoast, kBriseis, kCopper) == 0);
	waiting.world.Registry()
	    .get<World::Facilities>(waiting.identities.Find(Kind::Region, std::string{kBriseisCoast}))
	    .facilities = {{"FacilityMill", Content::FacilityKind::SteelMill, true}};
	Manifest::Host::ForwardTo(waiting.world, 7'201);
	CHECK(waiting.Get<World::Production>(Kind::Employer, kBriseisCoast).batches.size() == 1);
}


TEST_CASE(
    "A recipe's inputs are bought together, only from the asks there now, as the bids there now pay")
{
	// Two totes of copper make eighty of medical supplies.
	const auto bought = [](std::uint64_t copperStock, std::uint64_t medicalStock)
	{
		ContentSet content = Recipe(2, false, 80);
		Entry(content, kBriseis, kCopper).stock = copperStock;
		if (medicalStock > 0)
			Entry(content, kBriseis, kMedical).stock = medicalStock;
		Hosted hosted{std::move(content)};
		hosted.StepTo(60);
		return hosted.Totes(Kind::Employer, kBriseisCoast, kBriseis, kCopper);
	};

	// Both totes on offer, and bids for the whole batch: bought.
	CHECK(bought(13, 0) == 2);

	// One tote on offer: neither bought, rather than one waiting on a deeper book.
	CHECK(bought(1, 0) == 0);

	// Bids for two fifths of the batch, which do not pay for its copper: none bought.
	CHECK(bought(13, 64) == 0);
}


TEST_CASE("A recipe's batch bigger than the book pays for starts with the whole runs it does")
{
	// Two runs planned, each a tote of copper to forty of medical supplies, and as many totes of copper
	// on offer as given, at 2,000 credits a tonne.
	const auto offered = [](std::uint64_t totes)
	{
		ContentSet content = Recipe(1, false, 40);
		content.tuning.production.batchSeconds = 48'000.0;
		Entry(content, kBriseis, kCopper).stock = 0;
		auto hosted = std::make_unique<Hosted>(std::move(content));
		hosted->Offer(kBriseis, kCopper, totes, std::int64_t{2'000} * 1'000'000);
		return hosted;
	};
	const auto pWhole = offered(2);
	pWhole->StepTo(7'201);
	const auto &whole = pWhole->Get<World::Production>(Kind::Employer, kBriseisCoast);
	REQUIRE(whole.batches.size() == 1);
	CHECK(whole.batches[0].totes == 80);

	// Copper for one of them.
	const auto pHosted = offered(1);
	Hosted &hosted = *pHosted;
	hosted.StepTo(60);
	CHECK(hosted.Totes(Kind::Employer, kBriseisCoast, kBriseis, kCopper) == 1);
	hosted.StepTo(7'201);
	const auto &production = hosted.Get<World::Production>(Kind::Employer, kBriseisCoast);
	REQUIRE(production.batches.size() == 1);
	CHECK(production.batches[0].totes == 40);
	CHECK(production.batches[0].duration == 24'000);
	CHECK(hosted.Totes(Kind::Employer, kBriseisCoast, kBriseis, kCopper) == 0);
	CHECK(production.store.empty());

	// Steps passed over leave the bytes stepping does.
	const auto pPassed = offered(1);
	Manifest::Host::ForwardTo(pPassed->world, 7'500);
	hosted.StepTo(7'500);
	CHECK(pPassed->world.StateHash() == hosted.world.StateHash());

	// For the next, a tote that pays and one that does not, past what the first run's output already
	// has of the bids: refused this turn and the turns after, the first one held or not.
	hosted.Offer(kBriseis, kCopper, 1, std::int64_t{16'000} * 1'000'000);
	hosted.Offer(kBriseis, kCopper, 1, std::int64_t{38'000} * 1'000'000);
	hosted.StepTo(7'560);
	CHECK(hosted.Totes(Kind::Employer, kBriseisCoast, kBriseis, kCopper) == 1);
	hosted.StepTo(7'680);
	CHECK(hosted.Totes(Kind::Employer, kBriseisCoast, kBriseis, kCopper) == 1);

	// One that does pay is bought on top.
	hosted.Offer(kBriseis, kCopper, 1, std::int64_t{16'000} * 1'000'000);
	hosted.StepTo(7'740);
	CHECK(hosted.Totes(Kind::Employer, kBriseisCoast, kBriseis, kCopper) == 2);
}


TEST_CASE("A store keeps the next draw and every one that can fall while its goods are on their way")
{
	// Two rounds of an hour from the worst purchase to its landing, and the turn before it is made.
	constexpr double kWait = 2 * 3'600.0 + 60.0;
	for (double period = 60.0; period < 200'000.0; period += 7.0)
		if (static_cast<double>(DrawsKept(period, 3.0)) < std::floor(kWait / period) + 1.0)
			FAIL("too few kept of one drawn every " << period << " s");
	CHECK(DrawsKept(86'400.0, 3.0) == 1);
	CHECK(DrawsKept(6'840.0, 3.0) == 2);
	CHECK(DrawsKept(60.0, 3.0) == 181);
	CHECK(DrawsKept(std::numeric_limits<double>::infinity(), 3.0) == 1);
}


TEST_CASE(
    "A factory whose station holds its input never stops for the haul, wherever a batch ends in the "
    "hour")
{
	// Batches of one run of the minutes given: of 114, each ends six minutes sooner in its hour than
	// the one before, so 26 hours put one at every tenth of an hour, and the others at theirs.
	for (const double minutes : {31.0, 61.0, 97.0, 114.0, 119.0, 121.0, 187.0})
	{
		CAPTURE(minutes);
		ContentSet content = Recipe(1, false, 40);
		content.tuning.production.batchSeconds = 1.0;
		Entry(content, kBriseis, kCopper).stock = 0;
		Content::MarketEntry &medical = Entry(content, kBriseis, kMedical);
		medical.production = medical.demand = 6'300.0 / 144.0 * 40.0 * 1'440.0 / minutes;
		Hosted hosted{std::move(content)};
		entt::registry &registry = hosted.world.Registry();
		hosted.Offer(kBriseis, kCopper, 1'000, std::int64_t{2'000} * 1'000'000);
		auto &shelf =
		    registry.get<World::Stock>(hosted.identities.Find(Kind::Broker, std::string{kBriseis}))
		        .holdings;
		std::int64_t &purse =
		    registry
		        .get<World::Account>(hosted.identities.Find(Kind::BrokerAccount, std::string{kBriseis}))
		        .balance;
		const std::int64_t held = purse;
		const std::uint64_t stocked = hosted.Totes(Kind::Broker, kBriseis, kBriseis, kMedical);
		const auto &production = hosted.Get<World::Production>(Kind::Employer, kBriseisCoast);
		const std::uint64_t first = 7'200;
		for (std::uint64_t hour = 1; hour <= 28; ++hour)
		{
			// A step into the hour, as a batch that ends with one is followed in the next step.
			Manifest::Host::ForwardTo(hosted.world, hour * 3'600 + 1);

			// What it makes is taken off its broker's hands each hour, so that only its goods can stop
			// it.
			for (World::Holding &holding : shelf)
				if (holding.itemId == kMedical)
					holding.available = stocked - std::min(stocked, holding.reserved);
			purse = std::max(purse, held);
			if (hour * 3'600 <= first)
				continue;
			CAPTURE(hour);
			REQUIRE(production.batches.size() == 1);
			const double worked = static_cast<double>(hour * 3'600 + 1 - first);
			CHECK(
			    production.batches[0].progress ==
			    doctest::Approx(std::fmod(worked, minutes * 60.0)).epsilon(1e-6));
		}
	}
}


TEST_CASE("Goods that land while a factory stands idle wake it, steps passed over or taken")
{
	const auto offered = []
	{
		ContentSet content = Recipe(1, false, 40);
		Entry(content, kBriseis, kCopper).stock = 0;
		return std::make_unique<Hosted>(std::move(content));
	};

	// Its first tote comes on sale in the second hour, so sets out at its end and lands at the third's.
	const auto pTaken = offered();
	const auto pPassed = offered();
	pTaken->StepTo(5'000);
	Manifest::Host::ForwardTo(pPassed->world, 5'000);
	for (const auto *pEach : {&pTaken, &pPassed})
		(*pEach)->Offer(kBriseis, kCopper, 1, std::int64_t{2'000} * 1'000'000);
	pTaken->StepTo(9'000);
	const auto &production = pTaken->Get<World::Production>(Kind::Employer, kBriseisCoast);
	CHECK(production.batches.empty());
	CHECK(pTaken->Stored(kBriseisCoast, kCopper) == std::pair<std::uint64_t, std::uint64_t>{0, 1});

	// Saved on its way, it lands as it would have.
	const auto pLoaded = offered();
	pLoaded->world.Load(pTaken->world.Save());
	pTaken->StepTo(10'800);
	CHECK(production.batches.empty());
	pTaken->world.Step();
	CHECK(production.batches.size() == 1);
	for (Hosted *pEach : {pPassed.get(), pLoaded.get()})
	{
		Manifest::Host::ForwardTo(pEach->world, 10'801);
		CHECK(pEach->world.StateHash() == pTaken->world.StateHash());
	}
	pTaken->StepTo(12'000);
	Manifest::Host::ForwardTo(pPassed->world, 12'000);
	CHECK(pPassed->world.StateHash() == pTaken->world.StateHash());
}


TEST_CASE("What an employer makes and uses stays on the ground, neither hauled nor charged for")
{
	// A tote of copper dug every ten minutes, and none on sale.
	ContentSet content = Recipe(3, false, 120);
	Content::MarketEntry &copper = Entry(content, kBriseis, kCopper);
	copper.regionId = kBriseisCoast;
	copper.production = 144.0 * 7.616 / 8.0;
	copper.stock = 0;
	Hosted hosted{std::move(content)};
	const std::int64_t venue = hosted.Balance(Kind::VenueAccount, kBriseis);
	hosted.StepTo(3'600);
	CHECK(hosted.Stored(kBriseisCoast, kCopper) == std::pair<std::uint64_t, std::uint64_t>{3, 0});
	CHECK(hosted.Unhauled(kBriseisCoast, kCopper) == 3);
	CHECK(hosted.Get<World::Haulage>(Kind::Market, kBriseis).up == 3);
	CHECK(hosted.Get<World::Haulage>(Kind::Market, kBriseis).down == 0);
	const std::int64_t charge = World::ChargeOf(World::BaseWorth(hosted.content, kCopper, 3), 100);
	CHECK(hosted.Balance(Kind::VenueAccount, kBriseis) == venue + charge - charge / 2);
	hosted.world.Step();
	const auto &batches = hosted.Get<World::Production>(Kind::Employer, kBriseisCoast).batches;
	CHECK(std::ranges::count(batches, kMedical, &World::Batch::itemId) == 1);
}


TEST_CASE("Shuttles short of room bring an employer's goods in turns, and a broke one's all the same")
{
	ContentSet content = Recipe(3, false, 120);
	content.tuning.haulage.leastTotesPerHour = 2;
	content.tuning.haulage.headroom = 1e-6;
	Hosted hosted{std::move(content)};
	hosted.StepTo(3'599);
	REQUIRE(hosted.Totes(Kind::Employer, kBriseisCoast, kBriseis, kCopper) == 3);
	auto &funds = hosted.world.Registry()
	                  .get<World::Account>(
	                      hosted.identities.Find(Kind::EmployerAccount, std::string{kBriseisCoast}))
	                  .balance;
	const std::int64_t held = std::exchange(funds, 0);
	hosted.world.Step();
	CHECK(hosted.Get<World::Haulage>(Kind::Market, kBriseis) == World::Haulage{2, 0, 2, 1});
	CHECK(hosted.Stored(kBriseisCoast, kCopper) == std::pair<std::uint64_t, std::uint64_t>{0, 2});
	CHECK(funds == 0);
	Manifest::Host::ForwardTo(hosted.world, 7'200);
	CHECK(hosted.Stored(kBriseisCoast, kCopper) == std::pair<std::uint64_t, std::uint64_t>{2, 1});
	funds = held;
	Manifest::Host::ForwardTo(hosted.world, 10'801);
	CHECK(hosted.Get<World::Production>(Kind::Employer, kBriseisCoast).batches.size() == 1);
}


TEST_CASE("A haul dear enough that a recipe's output would not pay for it stops the buying")
{
	const auto bought = [](int haulBps)
	{
		ContentSet content = Recipe(1, false, 40);
		Entry(content, kBriseis, kCopper).stock = 0;
		Hosted hosted{std::move(content)};
		hosted.Offer(kBriseis, kCopper, 1, std::int64_t{16'000} * 1'000'000);
		hosted.world.Registry()
		    .get<World::Fees>(hosted.identities.Find(Kind::Market, std::string{kBriseis}))
		    .haulBps = haulBps;
		hosted.StepTo(60);
		return hosted.Totes(Kind::Employer, kBriseisCoast, kBriseis, kCopper);
	};
	CHECK(bought(100) == 1);
	CHECK(bought(2'000) == 0);
}


TEST_CASE("Variety is of the staples the broker has on offer, not of the stock behind its asks")
{
	constexpr std::string_view kBarley = "ItemBarley";

	// Phestos's people's happiness after the first turn, the broker's barley as prepared before it.
	const auto happiness = [&](bool offered, bool stocked)
	{
		Hosted hosted;
		hosted.StepTo(59);
		entt::registry &registry = hosted.world.Registry();
		std::size_t asks = 0;
		for (auto [entity, order] : registry.view<World::Order>().each())
			if (order.ownerKind == Kind::Broker && order.venueId == kPhestos &&
			    order.itemId == kBarley && order.side == World::Side::Sell)
			{
				++asks;
				if (!offered)
					order.expiresStep = hosted.world.Clock().Step();
			}
		REQUIRE(asks > 0);
		for (World::Holding &holding :
		     registry.get<World::Stock>(hosted.identities.Find(Kind::Broker, std::string{kPhestos}))
		         .holdings)
			if (holding.venueId == kPhestos && holding.itemId == kBarley)
				holding.available = stocked ? std::max<std::uint64_t>(holding.available, 1) : 0;
		hosted.world.Step();
		return hosted.Get<World::Region>(Kind::Region, kPhestosHighlands).happiness;
	};
	CHECK(happiness(true, false) == happiness(true, true));
	CHECK(happiness(false, true) == happiness(false, false));
	CHECK(happiness(false, true) < happiness(true, true));
}


TEST_CASE("A rank raises its goods' rate, and unpaid upkeep lowers what it gives but not the rank")
{
	constexpr std::uint64_t kDay = 86'400;

	// Farming at rank 1, kept up with half a tote of copper a day, half again as fast a rank.
	const auto farming = [](double markup, std::vector<double> recycled)
	{
		ContentSet content = OneBatch();
		content.tuning.projects.clear();
		Content::ProjectDefinition &project = content.tuning.projects.emplace_back();
		project.projectId = "ProjectFarms";
		project.inputs = {{std::string{kCopper}, 1}};
		project.teachesSkill = "SkillAgriculture";
		Content::RanksTuning &ranks = content.tuning.ranks;
		ranks.upkeepDays = 2.0;
		ranks.keptDays = 5.0;
		ranks.upkeepFloor = 0.75;
		ranks.upkeepMarkup = markup;
		ranks.recyclingSkill = "SkillAgriculture";
		ranks.recycledItems = {{std::string{kCopper}}};
		ranks.recycled = std::move(recycled);
		ranks.skills = {{"SkillAgriculture", {{std::string{kMedical}}}, 0.5, 0.0}};
		for (Content::RegionDefinition &region : ScenarioOf(content).regions)
			if (region.regionId == kBriseisCoast)
				region.skills = {{"SkillAgriculture", 1}};
		return content;
	};
	const auto farms = [](Hosted &hosted) -> World::SkillRank &
	{
		return hosted.world.Registry()
		    .get<World::Knowledge>(hosted.identities.Find(Kind::Region, std::string{kBriseisCoast}))
		    .skills.at(0);
	};
	const auto progress = [](const Hosted &hosted)
	{ return hosted.Get<World::Production>(Kind::Employer, kBriseisCoast).batches.at(0).progress; };

	// Tonnes of copper.
	const double tote = 7.616 / 8.0;

	// The rate given is the starting rank's, and the next rank's is 2 / 1.5 of it.
	Hosted hosted{farming(4.0, {})};
	hosted.world.Step();
	CHECK(progress(hosted) == 1.0);
	farms(hosted).rank = 2;
	hosted.world.Step();
	CHECK(progress(hosted) == doctest::Approx(1.0 + 2.0 / 1.5));
	farms(hosted).rank = 1;

	// The first turn buys a tote, which two rounds bring down (L128). The day's last step opens it and
	// uses half, and the next day's the rest, another bought in its place and kept.
	const std::uint64_t brokered = hosted.Totes(Kind::Broker, kBriseis, kBriseis, kCopper);
	hosted.StepTo(60);
	CHECK(hosted.Totes(Kind::Broker, kBriseis, kBriseis, kCopper) == brokered - 1);
	hosted.StepTo(7'200);
	CHECK(hosted.Stored(kBriseisCoast, kCopper) == std::pair<std::uint64_t, std::uint64_t>{1, 0});
	Manifest::Host::ForwardTo(hosted.world, kDay);
	CHECK(hosted.Totes(Kind::Broker, kBriseis, kBriseis, kCopper) == brokered - 1);
	CHECK(hosted.Totes(Kind::Employer, kBriseisCoast, kBriseis, kCopper) == 0);
	CHECK(hosted.Stored(kBriseisCoast, kCopper) == std::pair<std::uint64_t, std::uint64_t>{0, 0});
	REQUIRE(hosted.Get<World::Production>(Kind::Employer, kBriseisCoast).opened.size() == 1);
	CHECK(
	    hosted.Get<World::Production>(Kind::Employer, kBriseisCoast).opened[0].quantity ==
	    doctest::Approx(tote / 2.0));
	Hosted loaded{farming(4.0, {})};
	loaded.world.Load(hosted.world.Save());
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
	Manifest::Host::ForwardTo(hosted.world, 2 * kDay);
	CHECK(hosted.Totes(Kind::Broker, kBriseis, kBriseis, kCopper) == brokered - 2);
	CHECK(hosted.Stored(kBriseisCoast, kCopper) == std::pair<std::uint64_t, std::uint64_t>{1, 0});
	CHECK(farms(hosted) == World::SkillRank{"SkillAgriculture", 1, 1.0});

	// Half recycled, the day takes a quarter.
	Hosted thrifty{farming(4.0, {0.5})};
	Manifest::Host::ForwardTo(thrifty.world, kDay);
	CHECK(
	    thrifty.Get<World::Production>(Kind::Employer, kBriseisCoast).opened.at(0).quantity ==
	    doctest::Approx(tote * 0.75));

	// Unpaid, the rank stays, kept up a fifth less, and its goods come a twentieth slower.
	Hosted poor{farming(0.01, {})};
	Manifest::Host::ForwardTo(poor.world, kDay);
	CHECK(farms(poor).rank == 1);
	CHECK(farms(poor).kept == doctest::Approx(0.8));
	poor.world.Step();
	const double before = progress(poor);
	poor.world.Step();
	CHECK(progress(poor) - before == doctest::Approx(0.95));

	// Steps passed over leave the bytes stepping does, across a day's upkeep.
	Hosted stepped{farming(0.01, {})};
	stepped.StepTo(kDay + 2);
	CHECK(stepped.world.StateHash() == poor.world.StateHash());
}


TEST_CASE("A plant burns what was brought down to it, and never stops while its station has fuel")
{
	// A plant's people draw 10 MW of its 15, for the totes of copper an hour given.
	const auto powered = [](double totesPerHour)
	{
		ContentSet content = OneBatch();
		content.tuning.power.householdWatts = 200.0;
		content.tuning.power.industryWattsPerCredit = 0.0;
		content.tuning.power.plants = {
		    {Content::FacilityKind::GasPlant, 15.0, std::string{kCopper}, totesPerHour * 24.0 / 10.0}};
		for (Content::RegionDefinition &region : ScenarioOf(content).regions)
			if (region.regionId == kBriseisCoast)
			{
				region.population = 50'000.0;
				region.facilities = {{"FacilityGas", Content::FacilityKind::GasPlant, true}};
			}
		Entry(content, kBriseis, kCopper).stock = 0;
		auto hosted = std::make_unique<Hosted>(std::move(content));

		// Fixture bootstrap: an employer that can always pay.
		hosted->world.Registry()
		    .get<World::Account>(
		        hosted->identities.Find(Kind::EmployerAccount, std::string{kBriseisCoast}))
		    .balance = 1'000'000'000;
		return hosted;
	};
	const auto served = [](const Hosted &hosted)
	{
		const auto &grid = hosted.Get<World::Grid>(Kind::Region, kBriseisCoast);
		return grid.made / grid.drawn;
	};

	// A tote bought on the hour's first turn, on its last and in between, at each rate: from its first
	// landing on, it has fuel each turn of a day.
	for (const double rate : {0.05, 0.9, 1.0, 7.3})
	{
		CAPTURE(rate);
		const auto pHosted = powered(rate);
		pHosted->Offer(kBriseis, kCopper, 1'000, std::int64_t{2'000} * 1'000'000);
		pHosted->StepTo(60);
		CHECK(served(*pHosted) == 0.0);
		Manifest::Host::ForwardTo(pHosted->world, 7'199);
		CHECK(served(*pHosted) == 0.0);
		for (std::uint64_t turn = 121; turn <= 26 * 60; ++turn)
		{
			Manifest::Host::ForwardTo(pHosted->world, turn * 60);
			if (served(*pHosted) != doctest::Approx(1.0))
				FAIL("short of fuel at the turn " << turn);
		}
	}

	// In a new world its fuel has landed: at full power, three hours of it and a turn's.
	const auto pNew = powered(1.0);
	Stagger(pNew->world, pNew->identities, pNew->content);
	CHECK(pNew->Stored(kBriseisCoast, kCopper) == std::pair<std::uint64_t, std::uint64_t>{5, 0});
	pNew->StepTo(60);
	CHECK(served(*pNew) == doctest::Approx(1.0));

	// With none on sale it runs dry, and once some is, starts again when that lands.
	Manifest::Host::ForwardTo(pNew->world, 6 * 3'600);
	CHECK(served(*pNew) == 0.0);
	pNew->Offer(kBriseis, kCopper, 1'000, std::int64_t{2'000} * 1'000'000);
	Manifest::Host::ForwardTo(pNew->world, 8 * 3'600 - 1);
	CHECK(served(*pNew) == 0.0);
	pNew->world.Step();
	CHECK(served(*pNew) == doctest::Approx(1.0));
}


TEST_CASE("An employer that cannot fund a batch's wages starts none")
{
	ContentSet content = OneBatch();
	for (Content::RegionDefinition &region : ScenarioOf(content).regions)
		region.employerFunds = 163;
	Hosted hosted{std::move(content)};
	hosted.StepTo(120);
	CHECK(hosted.Get<World::Production>(Kind::Employer, kBriseisCoast).batches.empty());
	CHECK(hosted.Balance(Kind::EmployerAccount, kBriseisCoast) == 163);
}


TEST_CASE("A tote of drinking water is a credit at base price, to a part in a thousand (D-093)")
{
	const auto &items = Trading().gameMode.items;
	const auto water =
	    std::ranges::find(items, std::string{"ItemDrinkingWater"}, &Manifest::Core::ItemNode::itemId);
	REQUIRE(water != items.end());
	MANIFEST_CHECK_NEAR(
	    Manifest::Core::BasePrice(water->basePrice).value().ToDouble() * water->unitsPerCubicMetre /
	        static_cast<double>(Manifest::Core::kTotesPerIbc),
	    1.0, 1e-3);
}


TEST_CASE("Households buy their essentials through the book and consume each interval's need")
{
	Hosted hosted;
	hosted.StepTo(60);
	const auto &pantry = hosted.Get<World::Pantry>(Kind::Household, kPhestosHighlands);
	CHECK(pantry.severity == 0.0);
	CHECK(pantry.unmet.empty());
	CHECK(pantry.shortIntervals == 0);

	// A tote of medical supplies opened, 43.75 kg, less 25,000 people's minute: 125 kg a day.
	CHECK(hosted.Opened(kPhestosHighlands, kMedical) == doctest::Approx(43.75 - 125.0 / 1'440.0));

	// A tote of water opened, 0.09375 kL (an eighth of a packed cube), less 75 kL a day's minute.
	CHECK(
	    hosted.Opened(kPhestosHighlands, "ItemDrinkingWater") ==
	    doctest::Approx(0.09375 - 75.0 / 1'440.0));

	// The food is one need: one grain's tote, the cheapest, opened, and no other.
	double grain = 0.0;
	int grains = 0;
	for (const std::string_view item : {"ItemRice", "ItemWheat", "ItemOats", "ItemBarley"})
		if (const double opened = hosted.Opened(kPhestosHighlands, item); opened > 0.0)
		{
			grain += opened;
			++grains;
		}
	CHECK(grains == 1);
	CHECK(grain > 0.0);

	// Every essential met, the optional goods are bought too, and used once they are brought down:
	// Phestos's households want its glassware. Not in the first minute, whose essentials were in store:
	// the class that starts with nothing holds the others to its first wages until it has spent them.
	hosted.StepTo(180);
	CHECK(hosted.Totes(Kind::Household, kPhestosHighlands, kPhestos, "ItemGlassware") > 0);
	CHECK(hosted.Opened(kPhestosHighlands, "ItemGlassware") == 0.0);
	hosted.StepTo(7'200);
	CHECK(pantry.unmet.empty());
	CHECK(hosted.Opened(kPhestosHighlands, "ItemGlassware") > 0.0);
	CHECK(hosted.Get<World::Region>(Kind::Region, kPhestosHighlands).health == 100.0);

	// No bid of theirs rests.
	for (const auto [entity, order] : hosted.world.Registry().view<const World::Order>().each())
		CHECK(order.ownerKind != Kind::Household);
}


// Phestos Highlands with the funds given, no wages, no needs and nothing made there, so its households
// spend only on optional goods.
ContentSet Idle(std::int64_t funds)
{
	ContentSet content = Trading();
	content.tuning.needs.clear();
	for (Content::RegionDefinition &region : ScenarioOf(content).regions)
		if (region.regionId == kPhestosHighlands)
			region.householdFunds = funds;
	for (Content::VenueDefinition &venue : ScenarioOf(content).venues)
		for (Content::MarketEntry &entry : venue.market)
			if (entry.regionId == kPhestosHighlands && entry.production > 0.0)
				entry.regionId.clear();
	return content;
}


TEST_CASE("No class spends past its savings for optional goods, a tote dearer left on the shelf")
{
	// 10,000 credits, a thousandth of its usual, saving no more than a day's tenth: a tote of any good
	// it wants costs more than its classes' savings together, the turns after as at the first.
	constexpr std::int64_t kFunds = 10'000;
	ContentSet content = Idle(kFunds);
	content.tuning.happiness.saveDays = 1.0;
	Hosted hosted{content};
	hosted.StepTo(600);
	CHECK(hosted.Balance(Kind::HouseholdAccount, kPhestosHighlands) == kFunds);
	const double spend = content.tuning.happiness.spendPerDay;
	const std::vector<World::ClassHome> &classes =
	    hosted.Get<World::Pantry>(Kind::Household, kPhestosHighlands).classes;
	for (std::size_t at = 0; at < classes.size(); ++at)
		CHECK(
		    classes[at].saved ==
		    doctest::Approx(content.tuning.classes[at].wealth * static_cast<double>(kFunds) * spend));
}


TEST_CASE("A class saves what it does not spend of its tenth a day, and buys a tote dearer once saved")
{
	// 100,000,000 credits and nothing saved: a tote of glassware costs more than a turn's allowance,
	// a 1,440th of a day's tenth, but a few turns' savings pay for it.
	constexpr std::int64_t kFunds = 100'000'000;
	constexpr std::uint64_t kTurnSteps = 60;
	constexpr std::uint64_t kTurns = 30;
	Hosted hosted{Idle(kFunds)};
	const entt::entity household =
	    hosted.identities.Find(Kind::Household, std::string{kPhestosHighlands});
	for (World::ClassHome &home : hosted.world.Registry().get<World::Pantry>(household).classes)
		home.saved = 0.0;
	hosted.StepTo(kTurnSteps);
	CHECK(hosted.Balance(Kind::HouseholdAccount, kPhestosHighlands) == kFunds);
	CHECK(hosted.Opened(kPhestosHighlands, "ItemGlassware") == 0.0);
	CHECK(hosted.Get<World::Pantry>(Kind::Household, kPhestosHighlands).classes[1].saved > 0.0);

	// Bought from the savings, and no more spent than the turns' tenths.
	hosted.StepTo(kTurns * kTurnSteps);
	const std::int64_t balance = hosted.Balance(Kind::HouseholdAccount, kPhestosHighlands);
	CHECK(balance < kFunds);
	CHECK(
	    static_cast<double>(balance) >=
	    static_cast<double>(kFunds) *
	        (1.0 - Trading().tuning.happiness.spendPerDay * static_cast<double>(kTurns) / 1'440.0));
}


TEST_CASE("A good priced at nothing is no household's want, and their turns and their governor's go on")
{
	// A base price of 0 is valid for a good no broker quotes; Phestos's households want glassware.
	ContentSet content = Trading();
	auto &items = content.gameMode.items;
	const auto glassware =
	    std::ranges::find(items, std::string{"ItemGlassware"}, &Manifest::Core::ItemNode::itemId);
	REQUIRE(glassware != items.end());
	glassware->basePrice = "0";
	Hosted hosted{std::move(content)};
	hosted.StepTo(60);
	CHECK(hosted.Get<World::Pantry>(Kind::Household, kPhestosHighlands).severity == 0.0);
	CHECK(hosted.Opened(kPhestosHighlands, "ItemGlassware") == 0.0);
	CHECK(hosted.Opened(kPhestosHighlands, kMedical) > 0.0);
	constexpr std::uint64_t kDay = 86'400;
	Manifest::Host::ForwardTo(hosted.world, kDay + 1);
	CHECK(hosted.world.Clock().Step() == kDay + 1);
}


TEST_CASE("An essential that cannot be bought is recorded and lowers health, and the shops stay open")
{
	ContentSet content = Trading();
	Entry(content, kPhestos, kMedical).stock = 0;
	Hosted hosted{std::move(content)};
	hosted.Empty(kPhestosHighlands, kMedical);
	hosted.StepTo(60);
	const auto &pantry = hosted.Get<World::Pantry>(Kind::Household, kPhestosHighlands);

	// One of the needs' 4.5 weights, the medical supplies' 1.
	CHECK(pantry.severity == doctest::Approx(1.0 / 4.5));
	CHECK(pantry.shortIntervals == 1);
	REQUIRE(pantry.unmet.size() == 1);
	CHECK(pantry.unmet[0].needId == "NeedBasicMedicalSupplies");
	CHECK(pantry.unmet[0].quantity == doctest::Approx(125.0 / 1'440.0));

	// All of it unmet, smoothed over an hour of minutes.
	CHECK(pantry.unmet[0].pressure == doctest::Approx(1.0 / 60.0));
	const auto &region = hosted.Get<World::Region>(Kind::Region, kPhestosHighlands);
	CHECK(region.health == doctest::Approx(100.0 - 16.0 * 0.0133 / 60.0));

	// Briseis, supplied, is untouched by Phestos's shortage.
	CHECK(hosted.Get<World::Region>(Kind::Region, kBriseisCoast).health == 100.0);

	// A fresh interval wants a fresh minute's need, not the missed one again.
	hosted.StepTo(120);
	CHECK(pantry.shortIntervals == 2);
	CHECK(pantry.unmet[0].quantity == doctest::Approx(2.0 * 125.0 / 1'440.0));
	CHECK(pantry.unmet[0].pressure == doctest::Approx(1.0 / 60.0 + (1.0 - 1.0 / 60.0) / 60.0));
	hosted.StepTo(180);
	CHECK(hosted.Totes(Kind::Household, kPhestosHighlands, kPhestos, "ItemGlassware") > 0);
}


TEST_CASE(
    "Households buy a need's goods from the asks on the book, the cheapest first, whoever posts them")
{
	// The broker out of medical supplies, a company offers them at 30 credits a kilogram: over the 80
	// the broker's curve gives an empty stock, under the 32 a fed region pays.
	ContentSet content = Trading();
	Entry(content, kPhestos, kMedical).stock = 0;
	Hosted hosted{std::move(content)};
	hosted.Offer(kPhestos, kMedical, 2, 30'000'000);

	// Barley offered under the broker's cheapest grain is the grain bought, though its curve is dearer.
	const std::array<std::string_view, 4> grains{"ItemRice", "ItemWheat", "ItemOats", "ItemBarley"};
	std::int64_t cheapest = std::numeric_limits<std::int64_t>::max();
	for (const auto [entity, order] : hosted.world.Registry().view<const World::Order>().each())
		if (order.side == World::Side::Sell && order.venueId == kPhestos &&
		    std::ranges::find(grains, order.itemId) != grains.end())
			cheapest = std::min(cheapest, order.limit);
	hosted.Offer(kPhestos, "ItemBarley", 1, cheapest - 1);
	hosted.Empty(kPhestosHighlands, kMedical);
	for (const std::string_view grain : grains)
		hosted.Empty(kPhestosHighlands, grain);
	hosted.StepTo(60);
	CHECK(hosted.Totes(Kind::Company, "CompanyA", kPhestos, kMedical) == 1);
	CHECK(hosted.Totes(Kind::Company, "CompanyA", kPhestos, "ItemBarley") == 0);
	CHECK(hosted.Totes(Kind::Household, kPhestosHighlands, kPhestos, kMedical) == 1);
	CHECK(hosted.Totes(Kind::Household, kPhestosHighlands, kPhestos, "ItemBarley") == 1);
}


TEST_CASE("A need's pressure past a quarter calls a relief tender for the day's shortfall")
{
	ContentSet content = Trading();
	Entry(content, kPhestos, kMedical).stock = 0;
	Hosted hosted{std::move(content)};
	hosted.Empty(kPhestosHighlands, kMedical);

	// Each short minute adds a sixtieth of the rest: 17 leave the pressure under a quarter, 18 past it.
	hosted.StepTo(std::uint64_t{60} * 17);
	CHECK(MakePricer(hosted.world, hosted.identities, hosted.content).reliefs(hosted.world).empty());
	hosted.StepTo(std::uint64_t{60} * 18);
	const std::vector<Relief> reliefs =
	    MakePricer(hosted.world, hosted.identities, hosted.content).reliefs(hosted.world);
	REQUIRE(reliefs.size() == 1);
	const Relief &relief = reliefs[0];
	CHECK(relief.regionId == kPhestosHighlands);
	CHECK(relief.needId == "NeedBasicMedicalSupplies");
	CHECK(relief.venueId == kPhestos);
	CHECK(relief.itemId == kMedical);
	const auto &pantry = hosted.Get<World::Pantry>(Kind::Household, kPhestosHighlands);
	const auto medical = std::ranges::find(pantry.unmet, relief.needId, &World::Unmet::needId);
	REQUIRE(medical != pantry.unmet.end());
	const double pressure = medical->pressure;
	CHECK(pressure > kReliefPressure);

	// 125 kg a day, short by the pressure, is a tote of 43.75 kg, rounded up.
	CHECK(relief.totes == 1);

	// Nothing is offered at Phestos, so the tote at its native price, three times the pressure over it.
	const auto price = MakePricer(hosted.world, hosted.identities, hosted.content)
	                       .tenderPrice(hosted.world, kPhestos, kMedical);
	REQUIRE(price);
	CHECK(relief.budget == Budget(*price, 43.75, kReliefUrgency * pressure));
	CHECK(relief.budget > *Budget(*price, 43.75, 0.0));
}


TEST_CASE("Households bid more as their store runs down, before they go short of anything")
{
	ContentSet content = Trading();

	// A tote of medical supplies an interval, 43.75 kg a minute: 125 kg a day times 504.
	for (Content::NeedDefinition &need : content.tuning.needs)
		if (need.needId == "NeedBasicMedicalSupplies")
			need.perThousandPerDay *= 504.0;
	Hosted hosted{std::move(content)};
	const std::uint64_t seeded = hosted.Totes(Kind::Broker, kPhestos, kPhestos, kMedical);
	const auto &pantry = hosted.Get<World::Pantry>(Kind::Household, kPhestosHighlands);

	// With three hours in store they buy nothing; a minute later, at its target the broker asks the
	// reference, and they buy.
	hosted.StepTo(60);
	CHECK(hosted.Totes(Kind::Broker, kPhestos, kPhestos, kMedical) == seeded);
	hosted.StepTo(120);
	CHECK(hosted.Totes(Kind::Broker, kPhestos, kPhestos, kMedical) == seeded - 1);
	CHECK(pantry.unmet.empty());

	// Below it the broker asks more, and their store falls until what they bid meets its ask.
	std::uint64_t step = 120;
	while (hosted.Totes(Kind::Broker, kPhestos, kPhestos, kMedical) == seeded - 1 && step < 6'000)
		hosted.StepTo(step += 60);

	// The ask at 9 totes of 10 is about 9% over the reference, met with some 3% of the store gone.
	CHECK(step > 180);
	CHECK(step < 900);
	CHECK(pantry.unmet.empty());
}


TEST_CASE("A save part-way through a batch and a turn carries on as the world it came from")
{
	Hosted hosted{OneBatch()};
	hosted.StepTo(90);
	const std::vector<std::byte> save = hosted.world.Save();
	Hosted loaded{OneBatch()};
	loaded.world.Load(save);
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
	hosted.StepTo(700);
	loaded.StepTo(700);
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());

	// A batch that has paid more than its wages is refused.
	hosted.world.Registry()
	    .get<World::Production>(hosted.identities.Find(Kind::Employer, std::string{kBriseisCoast}))
	    .batches.at(0)
	    .paid = 165;
	CHECK_THROWS_WITH_AS(
	    loaded.world.Load(hosted.world.Save()), doctest::Contains("paid more than its wages"),
	    Jettison::Serialise::FormatError);
}


TEST_CASE("A governor's wage tax set by command is withheld from the next payroll, and only theirs")
{
	using Manifest::Command::Actor;
	using Manifest::Command::ActorKind;
	using Manifest::Command::Result;
	Hosted hosted{OneBatch()};
	const Actor host{ActorKind::Administrator, "host"};
	const Actor ada{ActorKind::Principal, "Ada"};
	const Actor bea{ActorKind::Principal, "Bea"};
	for (const Actor &player : {ada, bea})
		REQUIRE(
		    hosted.Run(
		        host, Manifest::Company::kProvision, Manifest::Company::kVersion,
		        Manifest::Company::Provision{player.id, player.id, "Co", "Kestrel"}) ==
		    Result::Succeeded);

	// Ada directs Briseis Coast's council; Phestos Highlands has no governor and Phestos Vale's is the
	// AI's.
	hosted.GovernorOf(kBriseisCoast).principalId = ada.id;
	const auto set = [&](const Actor &actor, std::string_view region, int rateBps)
	{ return hosted.Run(actor, kSetWageTax, kVersion, SetWageTax{std::string{region}, rateBps}); };
	CHECK(set(ada, "RegionNowhere", 2000) == Result::UnknownTarget);
	CHECK(set(bea, kBriseisCoast, 2000) == Result::NotAuthorised);
	CHECK(set(ada, kPhestosHighlands, 2000) == Result::NotAuthorised);
	CHECK(set(ada, "RegionPhestosVale", 2000) == Result::NotAuthorised);
	CHECK(set(ada, kBriseisCoast, -1) == Result::InvalidQuantity);
	CHECK(set(ada, kBriseisCoast, 5001) == Result::RateTooHigh);
	CHECK(hosted.RegionOf(kBriseisCoast).wageTaxBps == 1000);

	// The first turn pays 16 credits at the rate the world started with, 1.6 withheld.
	const std::int64_t treasury = hosted.Balance(Kind::PublicAccount, kBriseisCoast);
	const std::int64_t households = hosted.Balance(Kind::HouseholdAccount, kBriseisCoast);
	hosted.StepTo(60);
	const auto &production = hosted.Get<World::Production>(Kind::Employer, kBriseisCoast);
	CHECK(production.taxCarry == 6000);
	CHECK(hosted.Balance(Kind::PublicAccount, kBriseisCoast) == treasury + 1);

	// Set after it, half: the paid turn stands, and the next pays 16 more, 8.6 withheld.
	CHECK(set(ada, kBriseisCoast, 5000) == Result::Succeeded);
	CHECK(hosted.RegionOf(kBriseisCoast).wageTaxBps == 5000);
	CHECK(hosted.Balance(Kind::PublicAccount, kBriseisCoast) == treasury + 1);
	hosted.StepTo(120);
	CHECK(production.taxCarry == 6000);
	CHECK(hosted.Balance(Kind::PublicAccount, kBriseisCoast) == treasury + 9);
	CHECK(hosted.Balance(Kind::HouseholdAccount, kBriseisCoast) == households + 23);

	// Saved and loaded at its rate; a rate that is no share of the wages is refused.
	Hosted loaded{OneBatch()};
	loaded.world.Load(hosted.world.Save());
	CHECK(loaded.RegionOf(kBriseisCoast).wageTaxBps == 5000);
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
	hosted.RegionOf(kBriseisCoast).wageTaxBps = 10'001;
	CHECK_THROWS_WITH_AS(
	    loaded.world.Load(hosted.world.Save()), doctest::Contains("not a share of its wages"),
	    Jettison::Serialise::FormatError);
}


TEST_CASE("A region's power serves its households before its industry, and its data centres last")
{
	using Manifest::Trade::PoweredRate;
	using Manifest::Trade::Shared;
	const auto shares = [](double made, double households, double industry, double dataCentres)
	{
		const Manifest::Trade::Served served = Shared(made, households, industry, dataCentres);
		return std::tuple{served.households, served.industry, served.dataCentres};
	};
	CHECK(shares(12.0, 4.0, 6.0, 2.0) == std::tuple{1.0, 1.0, 1.0});
	CHECK(shares(11.0, 4.0, 6.0, 2.0) == std::tuple{1.0, 1.0, 0.5});
	CHECK(shares(7.0, 4.0, 6.0, 2.0) == std::tuple{1.0, 0.5, 0.0});
	CHECK(shares(2.0, 4.0, 6.0, 2.0) == std::tuple{0.5, 0.0, 0.0});
	CHECK(shares(0.0, 0.0, 0.0, 0.0) == std::tuple{1.0, 1.0, 1.0});

	const Content::PowerTuning power = Trading().tuning.power;
	CHECK(PoweredRate(0.0, power) == power.unpoweredWork);
	CHECK(PoweredRate(1.0, power) == power.poweredWork);
	CHECK(PoweredRate(0.5, power) == doctest::Approx((power.unpoweredWork + power.poweredWork) / 2.0));
}


TEST_CASE("A region's ranks raise what its facilities make, as far as they are kept up")
{
	using Manifest::Trade::FacilityRate;
	using enum Content::FacilityKind;
	Content::RanksTuning ranks;
	ranks.upkeepFloor = 0.75;
	ranks.skills = {
	    {.skillId = "SkillPowerGeneration",
	     .items = {},
	     .outputPerRank = 0.1,
	     .facilities = {{CoalPlant}, {GasPlant}}}};
	World::Knowledge knowledge;
	CHECK(FacilityRate(knowledge, GasPlant, ranks) == 1.0);
	knowledge.skills = {{"SkillPowerGeneration", 3}};
	CHECK(FacilityRate(knowledge, GasPlant, ranks) == doctest::Approx(1.3));
	CHECK(FacilityRate(knowledge, SolarFarm, ranks) == 1.0);
	knowledge.skills.front().kept = 0.0;
	CHECK(FacilityRate(knowledge, CoalPlant, ranks) == doctest::Approx(0.75 * 1.3));
}


TEST_CASE("A governor's quota drives the work on at once, and wears its people down")
{
	using Manifest::Command::Actor;
	using Manifest::Command::ActorKind;
	using Manifest::Command::Result;
	const ContentSet &content = Trading();
	const Content::OverworkTuning overwork = content.tuning.overwork;
	Hosted hosted{content};
	Hosted rested{content};
	const Actor ada{ActorKind::Principal, "Ada"};
	for (Hosted *const pHosted : {&hosted, &rested})
		REQUIRE(
		    pHosted->Run(
		        Actor{ActorKind::Administrator, "host"}, Manifest::Company::kProvision,
		        Manifest::Company::kVersion,
		        Manifest::Company::Provision{"Ada", "Ada", "Co", "Kestrel"}) == Result::Succeeded);
	const auto set = [&](std::string_view region, int quotaBps)
	{ return hosted.Run(ada, kSetQuota, kVersion, SetQuota{std::string{region}, quotaBps}); };
	CHECK(set("RegionNowhere", 12'000) == Result::UnknownTarget);
	CHECK(set(kBriseisCoast, 12'000) == Result::NotAuthorised);
	hosted.GovernorOf(kBriseisCoast).principalId = ada.id;
	CHECK(set(kBriseisCoast, 9'999) == Result::InvalidQuantity);
	CHECK(set(kBriseisCoast, overwork.maxBps + 1) == Result::RateTooHigh);
	REQUIRE(set(kBriseisCoast, overwork.maxBps) == Result::Succeeded);

	// Half as much again is worked in a step.
	const auto progress = [](Hosted &of)
	{ return of.Get<World::Production>(Kind::Employer, kBriseisCoast).batches.at(0).progress; };
	const double start = progress(hosted);
	hosted.world.Step();
	const double driven = progress(hosted) - start;
	const double from = progress(rested);
	rested.world.Step();
	CHECK(driven == doctest::Approx(1.5 * (progress(rested) - from)).epsilon(0.001));

	// Two hours on, they are the sicker and the sadder.
	constexpr std::uint64_t kTwoHours = 7'200;
	hosted.StepTo(kTwoHours);
	rested.StepTo(kTwoHours);
	CHECK(hosted.RegionOf(kBriseisCoast).health < rested.RegionOf(kBriseisCoast).health);
	CHECK(hosted.RegionOf(kBriseisCoast).happiness < rested.RegionOf(kBriseisCoast).happiness - 1.0);

	// Saved and loaded at its quota.
	Hosted loaded{content};
	loaded.world.Load(hosted.world.Save());
	CHECK(loaded.RegionOf(kBriseisCoast).quotaBps == overwork.maxBps);
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());

	CHECK(Overworked(10'000, overwork) == 0.0);
	CHECK(Overworked(12'500, overwork) == doctest::Approx(0.5));

	// A day at the most tires people a tenth, and ten days wear them out; half as hard wears them half
	// as much, in as long; and five days' rest ends it.
	CHECK(Wearied(0.0, 1.0, 1.0, overwork) == doctest::Approx(0.1));
	CHECK(Wearied(0.0, 1.0, 30.0, overwork) == 1.0);
	CHECK(Wearied(0.0, 0.5, 5.0, overwork) == doctest::Approx(0.25));
	CHECK(Wearied(0.0, 0.5, 30.0, overwork) == 0.5);
	CHECK(Wearied(1.0, 0.5, 30.0, overwork) == 0.5);
	CHECK(Wearied(1.0, 0.0, 2.5, overwork) == doctest::Approx(0.5));
	CHECK(Wearied(1.0, 0.0, 5.0, overwork) == doctest::Approx(0.0));
	CHECK(overwork.health == 10.0);

	// Kept up, any quota makes less than the normal rate in the end, and the harder the less; a day of
	// it makes more.
	const Content::ConditionTuning &condition = content.tuning.condition;
	const auto pushed = [&](int quotaBps, int days)
	{
		constexpr double kHour = 1.0 / 24.0;
		const double driven = Overworked(quotaBps, overwork);
		Condition people{100.0, 100.0};
		double fatigue = 0.0;
		for (int hour = 0; hour < days * 24; ++hour)
		{
			fatigue = Wearied(fatigue, driven, kHour, overwork);
			people = Updated(
			    people, overwork.health * fatigue, 100.0 - overwork.happiness * driven, 1.0, condition);
		}
		return WorkRate(people.health, people.happiness, condition) *
		       (1.0 - overwork.workLost * fatigue) * quotaBps / 10'000.0;
	};
	constexpr int kMonths = 90;
	CHECK(pushed(15'000, 1) > 1.25);
	CHECK(pushed(15'000, 3) > 1.1);
	CHECK(pushed(15'000, 7) < 1.0);
	CHECK(pushed(11'000, kMonths) < 1.0);
	CHECK(pushed(12'500, kMonths) < pushed(11'000, kMonths));
	CHECK(pushed(15'000, kMonths) < pushed(12'500, kMonths));
	CHECK(pushed(15'000, kMonths) == doctest::Approx(0.87).epsilon(0.01));
}


TEST_CASE("A governor's basic income goes from the treasury to everyone alike, while it lasts")
{
	using Manifest::Command::Actor;
	using Manifest::Command::ActorKind;
	using Manifest::Command::Result;

	// A thousand people who make nothing and need nothing.
	ContentSet content = OneBatch();
	content.tuning.needs.clear();
	content.tuning.optionalGoods.clear();
	for (Content::RegionDefinition &region : ScenarioOf(content).regions)
		if (region.regionId == kPhestosHighlands || region.regionId == "RegionPhestosVale")
			region.population = 1'000.0;
	constexpr std::string_view kVale = "RegionPhestosVale";
	Hosted hosted{content};
	const Actor ada{ActorKind::Principal, "Ada"};
	REQUIRE(
	    hosted.Run(
	        Actor{ActorKind::Administrator, "host"}, Manifest::Company::kProvision,
	        Manifest::Company::kVersion,
	        Manifest::Company::Provision{"Ada", "Ada", "Co", "Kestrel"}) == Result::Succeeded);
	const auto set = [&](std::string_view region, bool enabled, std::int64_t perThousand)
	{
		return hosted.Run(
		    ada, kSetBasicIncome, kVersion, SetBasicIncome{std::string{region}, enabled, perThousand});
	};
	const std::int64_t most = content.tuning.economy.basicIncome.most;
	CHECK(set("RegionNowhere", true, 500) == Result::UnknownTarget);
	CHECK(set(kVale, true, 500) == Result::NotAuthorised);
	hosted.GovernorOf(kVale).principalId = ada.id;
	CHECK(set(kVale, true, -1) == Result::InvalidQuantity);
	CHECK(set(kVale, true, most + 1) == Result::RateTooHigh);
	CHECK_FALSE(hosted.RegionOf(kVale).basicIncomeOn);

	// An amount set but not turned on pays nothing; turned on, 1,440 a day is a credit a turn.
	const std::int64_t treasury = hosted.Balance(Kind::PublicAccount, kVale);
	const std::int64_t households = hosted.Balance(Kind::HouseholdAccount, kVale);
	const std::vector<World::ClassHome> before =
	    hosted.Get<World::Pantry>(Kind::Household, kVale).classes;
	REQUIRE(set(kVale, false, 1'440) == Result::Succeeded);
	hosted.StepTo(600);
	CHECK(hosted.Balance(Kind::PublicAccount, kVale) == treasury);
	REQUIRE(set(kVale, true, 1'440) == Result::Succeeded);
	hosted.StepTo(1'200);
	CHECK(hosted.Balance(Kind::PublicAccount, kVale) == treasury - 10);
	CHECK(hosted.Balance(Kind::HouseholdAccount, kVale) == households + 10);
	const std::vector<World::ClassHome> &after =
	    hosted.Get<World::Pantry>(Kind::Household, kVale).classes;
	for (std::size_t at = 0; at < after.size(); ++at)
		CHECK(
		    after[at].funds - before[at].funds ==
		    doctest::Approx(10.0 * content.tuning.classes[at].people).epsilon(0.001));

	Hosted loaded{content};
	loaded.world.Load(hosted.world.Save());
	CHECK(loaded.RegionOf(kVale).basicIncomeOn);
	CHECK(loaded.RegionOf(kVale).basicIncome == 1'440);
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());

	// The treasury pays what it has and no more.
	hosted.world.Registry()
	    .get<World::Account>(hosted.identities.Find(Kind::PublicAccount, std::string{kVale}))
	    .balance = 3;
	hosted.StepTo(1'800);
	CHECK(hosted.Balance(Kind::PublicAccount, kVale) == 0);
	CHECK(hosted.Balance(Kind::HouseholdAccount, kVale) == households + 13);

	// Parts of a credit are made up over a day's turns.
	std::int64_t day = 0;
	for (std::uint64_t turn = 0; turn < 1'440; ++turn)
		day += BasicIncomeDue(250, 1'234.0, turn, 1.0 / 1'440.0);
	CHECK(day == 308);
}


TEST_CASE("An AI governor's basic income is paid only from what its treasury holds over its reserve")
{
	// Phestos Vale's thousand people, who make and need nothing, its AI governor paying a credit a turn
	// from a treasury 3 credits over the reserve, 20 a head.
	ContentSet content = OneBatch();
	content.tuning.needs.clear();
	content.tuning.optionalGoods.clear();
	constexpr std::string_view kVale = "RegionPhestosVale";
	for (Content::RegionDefinition &region : ScenarioOf(content).regions)
		if (region.regionId == kVale)
			region.population = 1'000.0;
	Hosted hosted{content};
	REQUIRE(hosted.GovernorOf(kVale).principalId.empty());
	hosted.RegionOf(kVale).basicIncomeOn = true;
	hosted.RegionOf(kVale).basicIncome = 1'440;
	const auto reserve =
	    static_cast<std::int64_t>(1'000.0 * content.tuning.economy.wageTax.reservePerPerson);
	hosted.world.Registry()
	    .get<World::Account>(hosted.identities.Find(Kind::PublicAccount, std::string{kVale}))
	    .balance = reserve + 3;
	const std::int64_t households = hosted.Balance(Kind::HouseholdAccount, kVale);
	hosted.StepTo(600);
	CHECK(hosted.Balance(Kind::PublicAccount, kVale) == reserve);
	CHECK(hosted.Balance(Kind::HouseholdAccount, kVale) == households + 3);
}


TEST_CASE("A trader who sells luxuries to a miserable region cheers it up")
{
	// Phestos Highlands at 20 with none of the luxuries its households want in its shops, then a
	// trader's resting asks for them in one world and not the other.
	constexpr double kMiserable = 20.0;
	constexpr std::uint64_t kDay = 86'400;
	ContentSet content = Trading();
	for (Content::RegionDefinition &region : ScenarioOf(content).regions)
		if (region.regionId == kPhestosHighlands)
			region.happiness = kMiserable;
	constexpr std::array<std::string_view, 3> kLuxuries{
	    "ItemGlassware", "ItemWellnessProducts", "ItemSupplements"};
	for (Content::VenueDefinition &venue : ScenarioOf(content).venues)
		if (venue.venueId == kPhestos)
			for (Content::MarketEntry &entry : venue.market)
				if (std::ranges::find(kLuxuries, entry.itemId) != kLuxuries.end())
					entry.stock = 0.0;
	Hosted bare{content};
	Hosted supplied{content};
	for (const std::string_view item : kLuxuries)
		supplied.Offer(kPhestos, item, 1'000, 1'000);
	bare.StepTo(kDay);
	supplied.StepTo(kDay);
	const auto possessions = [](Hosted &of)
	{
		double sum = 0.0;
		for (const World::ClassHome &home :
		     of.Get<World::Pantry>(Kind::Household, kPhestosHighlands).classes)
			sum += home.possessions;
		return sum;
	};
	const double cheered = supplied.RegionOf(kPhestosHighlands).happiness;
	const double left = bare.RegionOf(kPhestosHighlands).happiness;
	CHECK(possessions(supplied) > possessions(bare));
	CHECK(cheered > left + 1.0);
	CHECK(left < 50.0);
}


TEST_CASE(
    "An AI governor pays a basic income while its people want goods and work below par, as it can")
{
	const Content::BasicIncomeTuning tuning{1'000, 50, 0.95, 0.98, 60.0};
	constexpr double kRich = 1e9;
	constexpr double kPeople = 100'000.0;
	CHECK(SteeredIncome(0, 0.9, true, kRich, kPeople, tuning) == 50);
	CHECK(SteeredIncome(50, 0.9, true, kRich, kPeople, tuning) == 100);
	CHECK(SteeredIncome(1'000, 0.9, true, kRich, kPeople, tuning) == 1'000);
	CHECK(SteeredIncome(300, 0.96, true, kRich, kPeople, tuning) == 300);
	CHECK(SteeredIncome(300, 0.99, true, kRich, kPeople, tuning) == 250);
	CHECK(SteeredIncome(0, 1.0, true, kRich, kPeople, tuning) == 0);

	// 600,000 credits pay 100,000 people 100 a thousand for 60 days.
	CHECK(SteeredIncome(300, 0.9, true, 600'000.0, kPeople, tuning) == 100);
	CHECK(SteeredIncome(300, 0.9, true, 0.0, kPeople, tuning) == 0);
	CHECK(SteeredIncome(300, 0.9, true, kRich, 0.0, tuning) == 0);

	// Its people afford all they want, so more would not buy them more: none, or less of it.
	CHECK(SteeredIncome(0, 0.9, false, kRich, kPeople, tuning) == 0);
	CHECK(SteeredIncome(300, 0.9, false, kRich, kPeople, tuning) == 250);

	// A treasury short of its reserve has nothing to spare (L91).
	CHECK(SteeredIncome(300, 0.9, true, -1'000.0, kPeople, tuning) == 0);
}


TEST_CASE(
    "An AI governor pays a basic income from its treasury's spare, for its people's essentials too")
{
	// Phestos Vale's 25,000 people, miserable, want no optional goods, and its governor's reserve is
	// 500,000 credits.
	constexpr std::string_view kVale = "RegionPhestosVale";
	constexpr std::uint64_t kDay = 86'400;
	ContentSet content = Trading();
	for (Content::RegionDefinition &region : ScenarioOf(content).regions)
		if (region.regionId == kVale)
			region.happiness = 20.0;
	for (Content::VenueDefinition &venue : ScenarioOf(content).venues)
		for (Content::MarketEntry &entry : venue.market)
			if (entry.regionId == kVale)
				entry.demand = 0.0;
	const std::int64_t step = content.tuning.economy.basicIncome.step;

	// The basic income it sets as its first day ends, its treasury and its households' funds as given
	// before the day's last step.
	const auto steered = [&](std::int64_t treasury, std::int64_t households)
	{
		Hosted hosted{content};
		hosted.StepTo(kDay - 1);
		entt::registry &registry = hosted.world.Registry();
		registry.get<World::Account>(hosted.identities.Find(Kind::PublicAccount, std::string{kVale}))
		    .balance = treasury;
		registry.get<World::Account>(hosted.identities.Find(Kind::HouseholdAccount, std::string{kVale}))
		    .balance = households;
		auto &pantry =
		    registry.get<World::Pantry>(hosted.identities.Find(Kind::Household, std::string{kVale}));
		for (std::size_t at = 0; at < pantry.classes.size(); ++at)
			pantry.classes[at].funds =
			    static_cast<double>(households) * content.tuning.classes[at].people;
		hosted.world.Step();
		return hosted.RegionOf(kVale).basicIncome;
	};

	// Its people hold less than a day of their essentials, so more money would feed them.
	CHECK(steered(10'000'000, 0) == step);

	// They hold plenty: none.
	CHECK(steered(10'000'000, 100'000'000) == 0);

	// Its treasury below its reserve pays none, whatever its people lack.
	CHECK(steered(400'000, 0) == 0);
}


TEST_CASE("An employer stops making, and paying for, what does not sell")
{
	// Sold to no one: its broker has no credits to bid with.
	const ContentSet content = OneBatch();
	Hosted hosted{content};
	const auto broke = [&]
	{
		hosted.world.Registry()
		    .get<World::Account>(hosted.identities.Find(Kind::BrokerAccount, std::string{kBriseis}))
		    .balance = 0;
	};
	const auto held = [&]
	{
		return hosted.Totes(Kind::Employer, kBriseisCoast, kBriseis, kMedical) +
		       hosted.Unhauled(kBriseisCoast, kMedical);
	};
	const auto working = [&]
	{ return !hosted.Get<World::Production>(Kind::Employer, kBriseisCoast).batches.empty(); };

	// Its first quotes' escrow is credits too.
	for (const auto &selection : content.scenarios.at(content.scenario).items)
		CancelAt(
		    hosted.world, hosted.identities, Kind::Broker, std::string{kBriseis}, std::string{kBriseis},
		    selection.itemId);
	broke();
	std::uint64_t batch = 0;
	while (hosted.world.Clock().Step() < 7'200)
	{
		hosted.world.Step();
		broke();
		if (batch == 0)
			batch = held();
	}

	// Five batches unsold, one more made, and then none.
	const std::uint64_t unsold = content.tuning.production.unsoldBatches * batch;
	REQUIRE(batch > 0);
	CHECK(held() == unsold + batch);
	CHECK_FALSE(working());
	const std::int64_t households = hosted.Balance(Kind::HouseholdAccount, kBriseisCoast);
	const std::int64_t funds = hosted.Balance(Kind::EmployerAccount, kBriseisCoast);
	Hosted forwarded{content};
	forwarded.world.Load(hosted.world.Save());
	for (int step = 0; step < 50; ++step)
		hosted.world.Step();
	CHECK(hosted.Balance(Kind::HouseholdAccount, kBriseisCoast) == households);
	CHECK(hosted.Balance(Kind::EmployerAccount, kBriseisCoast) == funds);
	Manifest::Host::ForwardTo(forwarded.world, hosted.world.Clock().Step());
	CHECK(forwarded.world.Save() == hosted.world.Save());

	// Sold down to five, it works again.
	auto &holdings =
	    hosted.world.Registry()
	        .get<World::Stock>(hosted.identities.Find(Kind::Employer, std::string{kBriseisCoast}))
	        .holdings;
	for (World::Holding &holding : holdings)
		if (holding.itemId == kMedical)
			holding.available = unsold;
	hosted.world.Step();
	CHECK(working());
}


TEST_CASE("An AI governor steers its wage tax each day towards its budget, within its bounds")
{
	// Briseis Coast's 25,000 people commit 500,000 credits and its treasury holds less; Phestos Vale's
	// holds more than five times its 500,000, Briseis Delta's between the two, and Phestos Highlands
	// has no governor.
	ContentSet content = Trading();
	for (Content::RegionDefinition &region : ScenarioOf(content).regions)
		if (region.regionId == kBriseisCoast || region.regionId == kPhestosHighlands)
			region.publicFunds = 100'000;
		else if (region.regionId == "RegionPhestosVale")
			region.publicFunds = 10'000'000;
	Hosted stepped{content};
	Hosted forwarded{content};
	constexpr std::uint64_t kDay = 86'400;
	const auto rate = [](Hosted &hosted, std::string_view region)
	{ return hosted.RegionOf(region).wageTaxBps; };

	// Moved as the day's last step ends, a step of 1%, not before.
	stepped.StepTo(kDay - 1);
	CHECK(rate(stepped, kBriseisCoast) == 1000);
	stepped.world.Step();
	CHECK(rate(stepped, kBriseisCoast) == 1100);
	CHECK(rate(stepped, "RegionPhestosVale") == 900);
	CHECK(rate(stepped, "RegionBriseisDelta") == 1000);
	CHECK(rate(stepped, kPhestosHighlands) == 1000);

	// Passed over to the day's end alike, to the byte.
	Manifest::Host::ForwardTo(forwarded.world, kDay);
	CHECK(forwarded.world.Save() == stepped.world.Save());

	// Held within 0 and 50%.
	forwarded.RegionOf(kBriseisCoast).wageTaxBps = 4950;
	forwarded.RegionOf("RegionPhestosVale").wageTaxBps = 50;
	Manifest::Host::ForwardTo(forwarded.world, 2 * kDay);
	CHECK(rate(forwarded, kBriseisCoast) == 5000);
	CHECK(rate(forwarded, "RegionPhestosVale") == 0);

	// A region a player governs is theirs to set.
	forwarded.GovernorOf(kBriseisCoast).principalId = "Ada";
	forwarded.RegionOf(kBriseisCoast).wageTaxBps = 3000;
	Manifest::Host::ForwardTo(forwarded.world, 3 * kDay);
	CHECK(rate(forwarded, kBriseisCoast) == 3000);
	CHECK(rate(forwarded, "RegionPhestosVale") == 0);
}


// Briseis's coast makes settlers, a person every 600 s, as its only row: 144 people a day, wanted as
// much at Kaupangr, so its price stays near its base, over its floor; its people, 1,000, and what the
// colony tuning has it keep, 998; and no needs.
namespace
{
ContentSet Settlers()
{
	ContentSet content = OneBatch();
	Entry(content, kBriseis, kMedical).regionId.clear();
	ScenarioOf(content).items.push_back({std::string{kPassengers}});
	for (Content::VenueDefinition &venue : ScenarioOf(content).venues)
	{
		Content::MarketEntry entry;
		entry.itemId = std::string{kPassengers};
		if (venue.venueId == kBriseis)
		{
			entry.regionId = std::string{kBriseisCoast};
			entry.production = 144.0;
			entry.stock = 4;
			venue.market.push_back(entry);
		}
		else if (venue.venueId == kPhestos)
		{
			entry.demand = 144.0;
			entry.stock = 1;
			venue.market.push_back(entry);
		}
	}
	for (Content::RegionDefinition &region : ScenarioOf(content).regions)
		if (region.regionId == kBriseisCoast)
			region.population = 1'000.0;
	content.tuning.colony.emigrationFloor = 998.0;

	// With no need to go short of, its people's health holds and a batch takes the 600 s.
	content.tuning.needs.clear();
	return content;
}
} // namespace


TEST_CASE("A region loses the people its employer makes as settlers, and keeps its floor of them")
{
	Hosted hosted{Settlers()};
	const auto people = [&]
	{ return hosted.Get<World::Region>(Kind::Region, kBriseisCoast).population; };
	const auto &production = hosted.Get<World::Production>(Kind::Employer, kBriseisCoast);
	CHECK(people() == 1'000.0);

	// A batch is four totes of a quarter person, and its people leave as it is made, not before.
	hosted.StepTo(599);
	REQUIRE(production.batches.size() == 1);
	CHECK(production.batches[0].totes == 4);
	CHECK(people() == 1'000.0);
	hosted.StepTo(600);
	CHECK(people() == 999.0);
	CHECK(hosted.Unhauled(kBriseisCoast, kPassengers) == 4);

	// The second leaves it at the floor, and a third that would take it below is not started.
	hosted.StepTo(1'200);
	CHECK(people() == 998.0);
	hosted.StepTo(1'800);
	CHECK(people() == 998.0);
	CHECK(production.batches.empty());

	// Settlers are no other good: the region that makes medical supplies loses no one.
	Hosted others{OneBatch()};
	others.StepTo(1'200);
	CHECK(others.Get<World::Region>(Kind::Region, kBriseisCoast).population == 0.0);
}


TEST_CASE("A household eats from the tote it has opened, then opens whole totes while it is given them")
{
	World::Pantry pantry;
	pantry.opened = {{"ItemRice", 3.0}};
	int totes = 2;
	const auto take = [&totes] { return totes-- > 0; };

	// 3 opened and two totes of 4 are 11 of the 12, the last tote used up and gone from the pantry.
	CHECK(Eaten(pantry, "ItemRice", 4.0, 12.0, take) == 1.0);
	CHECK(pantry.opened.empty());

	// A tote opened for 1.5 keeps the 2.5 left, in its item's place.
	pantry.opened = {{"ItemBeans", 1.0}};
	totes = 1;
	CHECK(Eaten(pantry, "ItemRice", 4.0, 1.5, take) == 0.0);
	CHECK(pantry.opened == std::vector<World::Opened>{{"ItemBeans", 1.0}, {"ItemRice", 2.5}});
}


TEST_CASE("Unhappy workers strike against an employer that gains far more than it pays, and win a rise")
{
	constexpr std::uint64_t kDay = 86'400;
	ContentSet content = OneBatch();
	Content::StrikeTuning &strikes = content.tuning.economy.strikes;
	strikes = {
	    .gainsBps = 15'000,
	    .happinessBelow = 50.0,
	    .days = 1,
	    .restDays = 1,
	    .raiseBps = 1'000,
	    .mostBps = 11'500};

	// Their governor leaves the minimum wage alone, so the rise is the strike's own.
	content.tuning.economy.minimumWage.stepBps = 0;

	// The world at the step, its people as happy as given from the start.
	const auto run = [](Hosted &hosted, double happiness, std::uint64_t step)
	{
		hosted.world.Registry()
		    .get<World::Region>(hosted.identities.Find(Kind::Region, std::string{kBriseisCoast}))
		    .happiness = happiness;
		Manifest::Host::ForwardTo(hosted.world, step);
	};
	Hosted hosted{content};
	run(hosted, 20.0, kDay - 1);
	const auto &production = hosted.Get<World::Production>(Kind::Employer, kBriseisCoast);
	REQUIRE(production.recentWages > 0);
	REQUIRE(production.recentGains > 2 * production.recentWages);
	CHECK(production.wageBps == 10'000);
	CHECK(production.strikeEndsStep == 0);

	// Called as the day ends, for a day: no work is done and no wages are paid.
	hosted.world.Step();
	CHECK(production.strikeEndsStep == 2 * kDay);
	const std::vector<World::Batch> idle = production.batches;
	const std::int64_t households = hosted.Balance(Kind::HouseholdAccount, kBriseisCoast);
	Hosted loaded{content};
	loaded.world.Load(hosted.world.Save());
	Manifest::Host::ForwardTo(hosted.world, 2 * kDay);
	CHECK(production.batches == idle);
	CHECK(hosted.Balance(Kind::HouseholdAccount, kBriseisCoast) == households);

	// Saved and loaded as it began, and stepped rather than passed over, it ends the same.
	loaded.StepTo(2 * kDay);
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());

	// Back at work, every batch begun pays a tenth more: 164 credits, and 16.4.
	Manifest::Host::ForwardTo(hosted.world, 2 * kDay + 1'200);
	REQUIRE(production.batches.size() == 1);
	CHECK(production.batches[0].wages == 181);
	CHECK(hosted.Balance(Kind::HouseholdAccount, kBriseisCoast) > households);

	// They rest a day after, strike again for what is left to the most, and then never.
	Manifest::Host::ForwardTo(hosted.world, 3 * kDay);
	CHECK(production.wageBps == 11'500);
	CHECK(production.strikeEndsStep == 4 * kDay);
	Manifest::Host::ForwardTo(hosted.world, 8 * kDay);
	CHECK(production.wageBps == 11'500);
	CHECK(production.strikeEndsStep == 4 * kDay);

	// Each strike's start and its end are in the activity log, the day's last step theirs.
	std::vector<std::string> logged;
	for (const Jettison::Sim::SimEvent &raised : hosted.world.Events().Take())
		if (const auto *pActivity = raised.event.try_cast<const World::Activity>();
		    pActivity != nullptr && pActivity->what.starts_with("strike"))
			logged.push_back(
			    std::format(
			        "{} {} {} {:.0f}", pActivity->what, pActivity->placeId, raised.step / kDay,
			        pActivity->seconds));
	CHECK(
	    logged == std::vector<std::string>{
	                  std::format("strike {} 0 86400", kBriseisCoast),
	                  std::format("strike-ended {} 1 0", kBriseisCoast),
	                  std::format("strike {} 2 86400", kBriseisCoast),
	                  std::format("strike-ended {} 3 0", kBriseisCoast)});

	// Happier people do not strike, nor any whose employer gains no more than it should.
	Hosted content50{content};
	run(content50, 50.0, 3 * kDay);
	CHECK(content50.Get<World::Production>(Kind::Employer, kBriseisCoast).strikeEndsStep == 0);
	strikes.gainsBps = 100'000;
	Hosted fair{content};
	run(fair, 20.0, 3 * kDay);
	CHECK(fair.Get<World::Production>(Kind::Employer, kBriseisCoast).strikeEndsStep == 0);
}


TEST_CASE(
    "A governor's minimum wage raises what its employer pays, and one that cannot pay makes nothing")
{
	using Manifest::Command::Actor;
	using Manifest::Command::ActorKind;
	using Manifest::Command::Result;
	const ContentSet content = OneBatch();
	const int most = content.tuning.economy.minimumWage.mostBps;
	Hosted hosted{content};
	const Actor ada{ActorKind::Principal, "Ada"};
	REQUIRE(
	    hosted.Run(
	        Actor{ActorKind::Administrator, "host"}, Manifest::Company::kProvision,
	        Manifest::Company::kVersion,
	        Manifest::Company::Provision{"Ada", "Ada", "Co", "Kestrel"}) == Result::Succeeded);
	const auto set = [&](std::string_view region, int wageBps)
	{
		return hosted.Run(ada, kSetMinimumWage, kVersion, SetMinimumWage{std::string{region}, wageBps});
	};
	CHECK(set("RegionNowhere", 12'000) == Result::UnknownTarget);
	CHECK(set(kBriseisCoast, 12'000) == Result::NotAuthorised);
	hosted.GovernorOf(kBriseisCoast).principalId = ada.id;
	CHECK(set(kBriseisCoast, 9'999) == Result::InvalidQuantity);
	CHECK(set(kBriseisCoast, most + 1) == Result::RateTooHigh);

	// The batch under way keeps its wages; the next pays the fifth more.
	const auto &production = hosted.Get<World::Production>(Kind::Employer, kBriseisCoast);
	REQUIRE(set(kBriseisCoast, 12'000) == Result::Succeeded);
	REQUIRE(production.batches.size() == 1);
	CHECK(production.batches[0].wages == 164);
	hosted.StepTo(700);
	REQUIRE(production.batches.size() == 1);
	CHECK(production.batches[0].wages == 197);

	// What its workers have won by striking is paid where it is more.
	const entt::entity employer = hosted.identities.Find(Kind::Employer, std::string{kBriseisCoast});
	hosted.world.Registry().get<World::Production>(employer).wageBps = 15'000;
	hosted.StepTo(1'300);
	REQUIRE(production.batches.size() == 1);
	CHECK(production.batches[0].wages == 246);

	// Short of the wages, it begins no batch, and its region's people earn nothing.
	REQUIRE(set(kBriseisCoast, most) == Result::Succeeded);
	const entt::entity account =
	    hosted.identities.Find(Kind::EmployerAccount, std::string{kBriseisCoast});
	while (!production.batches.empty())
	{
		hosted.world.Registry().get<World::Account>(account).balance = 327;
		hosted.world.Step();
		REQUIRE(hosted.world.Clock().Step() < 3'600);
	}
	hosted.world.Registry().get<World::Account>(account).balance = 328;
	hosted.world.Step();
	REQUIRE(production.batches.size() == 1);
	CHECK(production.batches[0].wages == 328);
}


TEST_CASE(
    "A governor no player directs steers its region's minimum wage by its people and their employer")
{
	const Content::MinimumWageTuning tuning{12'000, 100, 50.0, 20'000, 10'000};
	CHECK(SteeredMinimumWage(10'000, 20.0, 200, 100, tuning) == 10'100);
	CHECK(SteeredMinimumWage(12'000, 20.0, 200, 100, tuning) == 12'000);

	// Content people, or an employer that gains less than twice its wages, leave it as it is.
	CHECK(SteeredMinimumWage(11'000, 50.0, 200, 100, tuning) == 11'000);
	CHECK(SteeredMinimumWage(11'000, 20.0, 199, 100, tuning) == 11'000);

	// An employer that pays what it gains or more, or pays no one, has it lowered, to the normal wage.
	CHECK(SteeredMinimumWage(11'000, 20.0, 100, 100, tuning) == 10'900);
	CHECK(SteeredMinimumWage(11'000, 20.0, 0, 0, tuning) == 10'900);
	CHECK(SteeredMinimumWage(11'000, 80.0, -50, 100, tuning) == 10'900);
	CHECK(SteeredMinimumWage(10'000, 20.0, 0, 100, tuning) == 10'000);
	CHECK(SteeredMinimumWage(11'000, 20.0, 100, 0, tuning) == 10'900);
	CHECK(SteeredMinimumWage(10'000, 20.0, 100, 0, tuning) == 10'000);

	// In the world, as each day ends: the AI's governor and an NPC's, and never a player's.
	constexpr std::uint64_t kDay = 86'400;
	ContentSet content = OneBatch();
	content.tuning.economy.minimumWage.raiseGainsBps = 15'000;
	const auto after = [&content](std::string principalId, bool npc)
	{
		Hosted hosted{content};
		REQUIRE(
		    hosted.Run(
		        Manifest::Command::Actor{Manifest::Command::ActorKind::Administrator, "host"},
		        Manifest::Company::kProvision, Manifest::Company::kVersion,
		        Manifest::Company::Provision{"Ada", "Ada", "Co", "Kestrel"}) ==
		    Manifest::Command::Result::Succeeded);
		hosted.world.Registry()
		    .get<World::Principal>(hosted.identities.Find(Kind::Principal, "Ada"))
		    .npc = npc;
		hosted.GovernorOf(kBriseisCoast).principalId = std::move(principalId);
		hosted.world.Registry()
		    .get<World::Region>(hosted.identities.Find(Kind::Region, std::string{kBriseisCoast}))
		    .happiness = 20.0;
		Manifest::Host::ForwardTo(hosted.world, kDay - 1);
		CHECK(hosted.RegionOf(kBriseisCoast).minimumWageBps == 10'000);
		hosted.world.Step();
		return hosted.RegionOf(kBriseisCoast).minimumWageBps;
	};
	CHECK(after("", false) == 10'100);
	CHECK(after("Ada", true) == 10'100);
	CHECK(after("Ada", false) == 10'000);
}


TEST_CASE(
    "A ban empties a station's shelves of the good, and people pay a smuggler over the odds for it")
{
	constexpr std::uint64_t kDay = 86'400;
	constexpr std::string_view kDelta = "VenueAndvari";
	constexpr std::string_view kDeltaRegion = "RegionBriseisDelta";
	constexpr std::string_view kFurs = "ItemFurs";
	ContentSet content = Trading();
	for (Content::OrganisationDefinition &organisation : ScenarioOf(content).organisations)
		organisation.bans.clear();
	Hosted lawful{content};
	for (Content::OrganisationDefinition &organisation : ScenarioOf(content).organisations)
		if (organisation.organisationId == "OrganisationBriseisDeltaCouncil")
			organisation.bans = {{std::string{kFurs}}};
	Hosted banned{content};
	CHECK(lawful.Totes(Kind::Broker, kDelta, kDelta, kFurs) > 0);
	CHECK(banned.Totes(Kind::Broker, kDelta, kDelta, kFurs) == 0);
	Manifest::Host::ForwardTo(lawful.world, 5 * kDay);
	Manifest::Host::ForwardTo(banned.world, 5 * kDay);
	const auto bid = [&](const Hosted &of)
	{
		std::int64_t best = 0;
		for (const auto [entity, order] : of.world.Registry().view<const World::Order>().each())
			if (order.ownerKind == Kind::Broker && order.venueId == kDelta && order.itemId == kFurs &&
			    order.side == World::Side::Buy)
				best = std::max(best, order.limit);
		return best;
	};
	CHECK(banned.Totes(Kind::Broker, kDelta, kDelta, kFurs) == 0);
	CHECK(bid(banned) > 3 * bid(lawful));

	// As much offered at twice what the lawful shop asks waits there, and sells where it is banned.
	const std::int64_t price = 2 * bid(lawful);
	lawful.Offer(kDelta, kFurs, 6, price);
	banned.Offer(kDelta, kFurs, 6, price);
	Manifest::Host::ForwardTo(lawful.world, 8 * kDay);
	Manifest::Host::ForwardTo(banned.world, 8 * kDay);
	CHECK(lawful.Totes(Kind::Company, "CompanyA", kDelta, kFurs) == 6);
	CHECK(banned.Totes(Kind::Company, "CompanyA", kDelta, kFurs) < 6);
	CHECK(banned.Balance(Kind::HouseholdAccount, kDeltaRegion) > 0);
}


TEST_CASE("A ban stops an employer making and selling the good, and leaves what companies have there")
{
	ContentSet content = OneBatch();
	Hosted made{content};
	Hosted banned{content};
	const auto employed = [&](Hosted &of)
	{ return of.Get<World::Production>(Kind::Employer, kBriseisCoast).batches.size(); };

	// A company's ask resting there and its goods in store, as the ban falls.
	for (Hosted *pHosted : {&made, &banned})
	{
		pHosted->Offer(kBriseis, kMedical, 3, 1'000'000'000);
		pHosted->StepTo(1);
	}
	const std::size_t before = employed(banned);
	REQUIRE(before == 1);
	banned.world.Registry().emplace_or_replace<World::Bans>(
	    banned.identities.Find(Kind::Organisation, "OrganisationBriseisCouncil"),
	    std::vector<World::Ban>{{std::string{kMedical}, 2}});
	made.StepTo(3'050);
	banned.StepTo(3'050);
	CHECK(employed(made) == 1);

	// The batch under way was finished; no other was begun, and what it made is not sold.
	CHECK(employed(banned) == 0);
	CHECK(banned.Unhauled(kBriseisCoast, kMedical) == 1);
	CHECK(banned.Totes(Kind::Company, "CompanyA", kBriseis, kMedical) == 3);
	std::uint64_t resting = 0;
	for (const auto [entity, order] : banned.world.Registry().view<const World::Order>().each())
		if (order.ownerId == "CompanyA")
			resting += order.remaining;
	CHECK(resting == 3);

	// Lifted, the warehouse's totes are sold and the work goes on.
	banned.world.Registry().remove<World::Bans>(
	    banned.identities.Find(Kind::Organisation, "OrganisationBriseisCouncil"));
	banned.StepTo(3'700);
	CHECK(employed(banned) == 1);
	CHECK(banned.Totes(Kind::Employer, kBriseisCoast, kBriseis, kMedical) == 0);
}
