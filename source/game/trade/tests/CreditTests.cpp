#include "Hosted.h"
#include "Scenario.h"
#include "TestHelpers.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <jettison/serialise/Archive.h>
#include <jettison/sim/SimWorld.h>

#include <manifest/company/Company.h>
#include <manifest/host/Start.h>
#include <manifest/trade/Credit.h>
#include <manifest/trade/Economy.h>
#include <manifest/trade/Trade.h>
#include <manifest/travel/Travel.h>
#include <manifest/world/Passengers.h>
#include <manifest/world/World.h>

using namespace Manifest::Trade;
using Jettison::Sim::SimWorld;
using Manifest::Command::Actor;
using Manifest::Command::ActorKind;
using Manifest::Command::Result;
using Manifest::Content::ContentSet;
using Manifest::World::Kind;
namespace Content = Manifest::Content;
namespace World = Manifest::World;

namespace
{
const Actor kAda{ActorKind::Principal, "Ada"};
const Actor kBea{ActorKind::Principal, "Bea"};
const std::string kRegion{"RegionPhestosHighlands"};
const std::string kHome{"VenueKaupangr"};
constexpr std::uint64_t kDay = 86'400;
constexpr int kUsury = 3'500;
constexpr std::int64_t kRich = 100'000'000;
constexpr std::uint64_t kTarget = 100'000;


// The trading scenario with one region peopled, on hourly turns, its market short of no essential
// (Hosted's constructor stocks it past its target) and its employer paying wages whether or not its
// goods sell: what its people go without is what they cannot pay for.
ContentSet OneRegion()
{
	ContentSet content = Manifest::Test::Scenario("trading");
	content.tuning.economy.intervalSeconds = 3'600.0;
	content.tuning.production.unsoldBatches = 1'000;
	Content::ScenarioDefinition &scenario = content.scenarios.at(content.scenario);
	for (Content::RegionDefinition &region : scenario.regions)
		if (region.regionId != kRegion)
			region.population = 0.0;
	for (Content::VenueDefinition &venue : scenario.venues)
		for (Content::MarketEntry &entry : venue.market)
		{
			if (entry.regionId != kRegion)
				entry.regionId.clear();
			const bool needed = std::ranges::any_of(
			    content.tuning.needs,
			    [&](const Content::NeedDefinition &need)
			    {
				    return std::ranges::find(
				               need.items, entry.itemId, &Content::ItemSelection::itemId) !=
				           need.items.end();
			    });
			if (venue.venueId == kHome && needed)
				entry.stock = kTarget;
		}
	return content;
}


// The scenario hosted on one-second steps, Ada's CompanyA and Bea's CompanyB rich, and the region's
// people with nothing: no savings, and no wages while their strike lasts.
struct Hosted
{
	explicit Hosted(ContentSet set = OneRegion())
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
		AddCompany("Ada", "CompanyA");
		AddCompany("Bea", "CompanyB");
		for (World::Holding &holding : Get<World::Stock>(Kind::Broker, kHome).holdings)
			if (holding.available == kTarget)
				holding.available *= 2;
		Balance(Kind::EmployerAccount, kRegion) = kRich;
		Quote(world, identities, content);
		Get<World::Account>(Kind::HouseholdAccount, kRegion).balance = 0;
		for (World::ClassHome &home : Get<World::Pantry>(Kind::Household, kRegion).classes)
			home = {};
	}


	void AddCompany(const std::string &principal, const std::string &company)
	{
		entt::registry &registry = world.Registry();
		registry.emplace<World::Principal>(
		    identities.Create(registry, Kind::Principal, principal), principal);
		const entt::entity entity = identities.Create(registry, Kind::Company, company);
		registry.emplace<World::Company>(entity, principal, company);
		registry.emplace<World::Stock>(entity);
		registry.emplace<World::Account>(
		    identities.Create(registry, Kind::CompanyAccount, company), kRich);
	}


	template <typename T> T &Get(Kind kind, const std::string &id)
	{
		return world.Registry().get<T>(identities.Require(kind, id));
	}


	std::int64_t &Balance(Kind kind, const std::string &id)
	{
		return Get<World::Account>(kind, id).balance;
	}


	void StrikeUntil(std::uint64_t step)
	{
		Get<World::Production>(Kind::Employer, kRegion).strikeEndsStep = step;
	}


	Result Offer(
	    const Actor &actor, std::int64_t limit, int rateBps, const std::string &region = kRegion)
	{
		return Manifest::Test::RunNext(
		    world, requests, actor, kOfferCredit, kVersion, OfferCredit{region, limit, rateBps});
	}


	// The company's line with the region, one of nothing where it has none.
	World::CreditLine Line(std::string_view company = "CompanyA")
	{
		if (const auto *pBorrowing =
		        world.Registry().try_get<World::Borrowing>(identities.Require(Kind::Region, kRegion)))
			for (const World::CreditLine &line : pBorrowing->lines)
				if (line.companyId == company)
					return line;
		return {};
	}


	double Severity()
	{
		return Get<World::Pantry>(Kind::Household, kRegion).severity;
	}


	// Every credit there is: in accounts, in buy orders' escrow, reserved for wages not yet paid and
	// held as passengers' fares.
	std::int64_t Credits() const
	{
		std::int64_t total = 0;
		for (const auto [entity, account] : world.Registry().view<const World::Account>().each())
			total += account.balance;
		for (const auto [entity, order] : world.Registry().view<const World::Order>().each())
			total += order.escrow;
		for (const auto [entity, made] : world.Registry().view<const World::Production>().each())
			for (const World::Batch &batch : made.batches)
				total += batch.wages - batch.paid;
		for (const auto [entity, parties] : world.Registry().view<const World::Parties>().each())
			for (const World::Party &party : parties.parties)
				total += party.fare;
		return total;
	}


	// Forward to the end of the day, the first numbered 0.
	void EndDay(std::uint64_t day)
	{
		Manifest::Host::ForwardTo(world, (day + 1) * kDay);
	}

	ContentSet content;
	SimWorld world{1.0, 0};
	World::Identities &identities;
	Manifest::Command::Requests &requests;
};
} // namespace


TEST_CASE("Credit is offered a region, changed and withdrawn, and refused past its bounds")
{
	Hosted hosted;
	CHECK(hosted.Offer(kAda, 1'000, 500, "RegionNowhere") == Result::UnknownTarget);
	CHECK(hosted.Offer(kAda, 0, 500) == Result::UnknownTarget);
	hosted.world.Registry().emplace<World::Principal>(
	    hosted.identities.Create(hosted.world.Registry(), Kind::Principal, "Cat"), "Cat");
	CHECK(hosted.Offer(Actor{ActorKind::Principal, "Cat"}, 1'000, 500) == Result::NotAuthorised);
	CHECK(hosted.Offer(kAda, -1, 500) == Result::InvalidQuantity);
	CHECK(hosted.Offer(kAda, 1'000, -1) == Result::InvalidQuantity);
	CHECK(hosted.Offer(kAda, 1'000, kUsury + 1) == Result::RateTooHigh);
	CHECK(hosted.world.Registry().view<World::Borrowing>().empty());

	CHECK(hosted.Offer(kAda, 1'000, 500) == Result::Succeeded);
	CHECK(hosted.Offer(kAda, 2'000, kUsury) == Result::Succeeded);
	CHECK(
	    hosted.Line() == World::CreditLine{.companyId = "CompanyA", .limit = 2'000, .rateBps = kUsury});
	CHECK(hosted.Offer(kAda, 0, 0) == Result::Succeeded);
	CHECK(hosted.world.Registry().view<World::Borrowing>().empty());

	// Owed anything, the rate only falls, and withdrawn the debt stands at the rate it had.
	REQUIRE(hosted.Offer(kAda, 2'000, 500) == Result::Succeeded);
	REQUIRE(Borrow(hosted.world, hosted.identities, kRegion, Kind::PublicAccount, 1'500));
	CHECK_FALSE(Borrow(hosted.world, hosted.identities, kRegion, Kind::PublicAccount, 501));
	CHECK(hosted.Offer(kAda, 2'000, 501) == Result::Closed);
	CHECK(hosted.Offer(kAda, 2'000, 400) == Result::Succeeded);
	CHECK(hosted.Offer(kAda, 0, 0) == Result::Succeeded);
	CHECK(hosted.Line().owed == 1'500);
	CHECK(hosted.Line().rateBps == 400);
	CHECK(CreditRoom(hosted.world.Registry(), hosted.identities, kRegion) == 0);

	for (std::size_t lender = 1; lender < World::kMostCreditLines; ++lender)
	{
		const std::string name = "Lender" + std::to_string(lender);
		hosted.AddCompany(name, "Company" + name);
		REQUIRE(hosted.Offer(Actor{ActorKind::Principal, name}, 1, 0) == Result::Succeeded);
	}
	CHECK(hosted.Offer(kBea, 1, 0) == Result::LimitReached);
}


TEST_CASE("A region with nothing is fed through a shortage on credit, and pays it off from its tax")
{
	constexpr std::uint64_t kStrikeDays = 3;
	Hosted hungry;
	Hosted lent;
	for (Hosted *pHosted : {&hungry, &lent})
	{
		pHosted->StrikeUntil(kStrikeDays * kDay);
		pHosted->Get<World::Region>(Kind::Region, kRegion).wageTaxBps = 5'000;
	}
	REQUIRE(lent.Offer(kAda, kRich, 1'000) == Result::Succeeded);
	const std::int64_t credits = lent.Credits();

	// The same people, the same goods on sale: with no credit they starve before the shelves.
	for (Hosted *pHosted : {&hungry, &lent})
		pHosted->EndDay(kStrikeDays - 1);
	CHECK(hungry.Severity() == 1.0);
	CHECK(lent.Severity() == 0.0);
	CHECK(lent.Get<World::Pantry>(Kind::Household, kRegion).shortIntervals == 0);
	CHECK(
	    lent.Get<World::Region>(Kind::Region, kRegion).health >
	    hungry.Get<World::Region>(Kind::Region, kRegion).health);
	const std::int64_t owed = lent.Line().owed;
	CHECK(owed > 0);
	CHECK(lent.Balance(Kind::CompanyAccount, "CompanyA") < kRich);
	CHECK(lent.Credits() == credits);

	// Back at work, its people pay their own way, and the debt shrinks to nothing, never in default.
	std::int64_t before = owed;
	std::uint64_t day = kStrikeDays;
	for (; lent.Line().owed > 0 && day < 200; ++day)
	{
		lent.EndDay(day);
		CHECK_FALSE(lent.Line().defaulted);
		if (day > kStrikeDays)
			CHECK(lent.Line().owed < before);
		before = lent.Line().owed;
		REQUIRE(lent.Credits() == credits);
	}
	MESSAGE("borrowed " << owed << ", repaid on day " << day);
	CHECK(lent.Line().owed == 0);
	CHECK(lent.Line().since == 0);

	// All it lent came back, and its interest.
	CHECK(lent.Balance(Kind::CompanyAccount, "CompanyA") > kRich);
	CHECK(lent.Severity() == 0.0);
}


TEST_CASE("A debt that shrinks slower than its days of grace never defaults")
{
	// Ten days with no wages cost about two months' share of the tax to repay, so its first month ends
	// with more owed than it began with, and less than it came to.
	Hosted hosted;
	hosted.StrikeUntil(10 * kDay);
	REQUIRE(hosted.Offer(kAda, kRich, 1'000) == Result::Succeeded);
	hosted.EndDay(9);
	const std::int64_t most = hosted.Line().most;
	CHECK(most > 0);
	std::uint64_t day = 10;
	std::int64_t before = std::numeric_limits<std::int64_t>::max();
	for (; hosted.Line().owed > 0 && day < 200; ++day)
	{
		hosted.EndDay(day);
		REQUIRE_FALSE(hosted.Line().defaulted);
		REQUIRE(hosted.Line().owed < before);
		before = hosted.Line().owed;
	}
	CHECK(hosted.Line().owed == 0);
	CHECK(day > static_cast<std::uint64_t>(hosted.content.tuning.credit.graceDays) + 5);
}


TEST_CASE("A region with no wages spirals into debt it cannot pay, defaults and is lent no more")
{
	Hosted hosted;
	hosted.StrikeUntil(std::numeric_limits<std::uint64_t>::max());
	hosted.Balance(Kind::PublicAccount, kRegion) = 0;
	REQUIRE(hosted.Offer(kAda, kRich, kUsury) == Result::Succeeded);
	const std::int64_t credits = hosted.Credits();
	std::int64_t before = 0;
	const auto grace = static_cast<std::uint64_t>(hosted.content.tuning.credit.graceDays);
	for (std::uint64_t day = 0; day < grace; ++day)
	{
		hosted.EndDay(day);
		REQUIRE(hosted.Line().owed > before);
		REQUIRE_FALSE(hosted.Line().defaulted);
		REQUIRE(hosted.Severity() == 0.0);
		before = hosted.Line().owed;
	}
	const std::int64_t lent = kRich - hosted.Balance(Kind::CompanyAccount, "CompanyA");
	CHECK(before > lent);
	hosted.EndDay(grace);
	CHECK(hosted.Line().defaulted);
	CHECK(CreditRoom(hosted.world.Registry(), hosted.identities, kRegion) == 0);
	CHECK(hosted.Offer(kAda, kRich, kUsury) == Result::Succeeded);

	// A second lender is no way round it.
	CHECK(hosted.Offer(kBea, kRich, 0) == Result::Succeeded);
	const double health = hosted.Get<World::Region>(Kind::Region, kRegion).health;
	const std::int64_t defaulted = hosted.Line().owed;
	hosted.EndDay(grace + 10);
	CHECK(hosted.Severity() == 1.0);
	CHECK(hosted.Get<World::Region>(Kind::Region, kRegion).health < health - 10.0);
	CHECK(hosted.Line("CompanyB").owed == 0);
	CHECK(hosted.Line().owed > defaulted);
	CHECK(hosted.Line().defaulted);
	CHECK(hosted.Credits() == credits);
	MESSAGE("lent " << lent << ", owed " << defaulted << " in default");
}


TEST_CASE("A debt that does not shrink is paid at its month's end where the treasury can spare it")
{
	Hosted hosted;
	hosted.StrikeUntil(std::numeric_limits<std::uint64_t>::max());
	hosted.Balance(Kind::PublicAccount, kRegion) = kRich;
	REQUIRE(hosted.Offer(kAda, kRich, kUsury) == Result::Succeeded);
	const std::int64_t credits = hosted.Credits();
	hosted.EndDay(static_cast<std::uint64_t>(hosted.content.tuning.credit.graceDays));
	CHECK(hosted.Line().owed == 0);
	CHECK_FALSE(hosted.Line().defaulted);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyA") > kRich);
	CHECK(hosted.Credits() == credits);
}


TEST_CASE("Credit is drawn cheapest first, as far as each lender holds it, and the oldest repaid first")
{
	Hosted hosted;
	REQUIRE(hosted.Offer(kAda, 1'000, 500) == Result::Succeeded);
	REQUIRE(hosted.Offer(kBea, 1'000, 0) == Result::Succeeded);
	hosted.Balance(Kind::CompanyAccount, "CompanyB") = 600;
	const auto room = [&] { return CreditRoom(hosted.world.Registry(), hosted.identities, kRegion); };
	CHECK(room() == 1'600);
	CHECK_FALSE(Borrow(hosted.world, hosted.identities, kRegion, Kind::PublicAccount, 1'601));
	REQUIRE(Borrow(hosted.world, hosted.identities, kRegion, Kind::PublicAccount, 500));
	CHECK(hosted.Line("CompanyB").owed == 500);
	CHECK(hosted.Line("CompanyA").owed == 0);
	hosted.world.Step();
	REQUIRE(Borrow(hosted.world, hosted.identities, kRegion, Kind::PublicAccount, 1'000));
	CHECK(hosted.Line("CompanyB").owed == 600);
	CHECK(hosted.Line("CompanyA").owed == 900);
	CHECK(room() == 100);

	// The tax of 1,000 at a quarter is all Bea's, whose debt is the older; 2,000 more is the rest of
	// hers, then Ada's.
	const Content::CreditTuning &tuning = hosted.content.tuning.credit;
	RepayCredit(hosted.world, hosted.identities, tuning, kRegion, 1'000);
	CHECK(hosted.Line("CompanyB").owed == 350);
	CHECK(hosted.Line("CompanyA").owed == 900);
	RepayCredit(hosted.world, hosted.identities, tuning, kRegion, 2'002);
	CHECK(hosted.Line("CompanyB").owed == 0);
	CHECK(hosted.Line("CompanyA").owed == 750);

	// Half a credit carried, and in default half of the tax: 100 and the carry.
	hosted.world.Registry()
	    .get<World::Borrowing>(hosted.identities.Require(Kind::Region, kRegion))
	    .lines.front()
	    .defaulted = true;
	RepayCredit(hosted.world, hosted.identities, tuning, kRegion, 201);
	CHECK(hosted.Line("CompanyA").owed == 649);
}


TEST_CASE("Nothing is repaid while a region's people go short, of whatever it is")
{
	ContentSet content = OneRegion();
	for (Content::VenueDefinition &venue : content.scenarios.at(content.scenario).venues)
		std::erase_if(
		    venue.market, [](const Content::MarketEntry &entry) { return entry.itemId == "ItemSalt"; });
	Hosted hosted{std::move(content)};
	REQUIRE(hosted.Offer(kAda, 10'000, 0) == Result::Succeeded);
	REQUIRE(Borrow(hosted.world, hosted.identities, kRegion, Kind::PublicAccount, 10'000));

	// The first turn's wages are paid before anyone has gone without.
	hosted.EndDay(0);
	const std::int64_t owed = hosted.Line().owed;
	const std::int64_t treasury = hosted.Balance(Kind::PublicAccount, kRegion);
	CHECK(owed > 9'000);
	hosted.EndDay(2);
	CHECK(hosted.Severity() > 0.0);
	CHECK(hosted.Balance(Kind::PublicAccount, kRegion) > treasury);
	CHECK(hosted.Line().owed == owed);
}


TEST_CASE("A region's debts step and fast-forward alike, and a save mid-debt carries on as its world")
{
	// A day of grace, so the days stepped see borrowing, a default and the interest after it.
	ContentSet content = OneRegion();
	content.tuning.credit.graceDays = 1;
	const auto borrowing = [&]
	{
		auto hosted = std::make_unique<Hosted>(content);
		hosted->StrikeUntil(std::numeric_limits<std::uint64_t>::max());
		hosted->Balance(Kind::PublicAccount, kRegion) = 0;
		REQUIRE(hosted->Offer(kAda, kRich, kUsury) == Result::Succeeded);
		return hosted;
	};
	const auto stepped = borrowing();
	const auto forwarded = borrowing();
	while (stepped->world.Clock().Step() < kDay + kDay / 2)
		stepped->world.Step();
	Manifest::Host::ForwardTo(forwarded->world, kDay + kDay / 2);
	CHECK(stepped->world.StateHash() == forwarded->world.StateHash());
	CHECK(stepped->Line().owed > 0);
	CHECK_FALSE(stepped->Line().defaulted);

	const auto loaded = std::make_unique<Hosted>(content);
	loaded->world.Load(stepped->world.Save());
	CHECK(loaded->Line() == stepped->Line());
	while (stepped->world.Clock().Step() < 3 * kDay)
		stepped->world.Step();
	Manifest::Host::ForwardTo(forwarded->world, 3 * kDay);
	Manifest::Host::ForwardTo(loaded->world, 3 * kDay);
	CHECK(stepped->Line().defaulted);
	CHECK(stepped->world.StateHash() == forwarded->world.StateHash());
	CHECK(stepped->world.StateHash() == loaded->world.StateHash());
}


TEST_CASE("A save refuses a region's debts that break their rules")
{
	Hosted hosted;
	REQUIRE(hosted.Offer(kAda, 1'000, 500) == Result::Succeeded);
	const entt::entity region = hosted.identities.Require(Kind::Region, kRegion);
	const World::Borrowing sound = hosted.world.Registry().get<World::Borrowing>(region);
	Hosted loaded;
	const auto broken = [&](std::string_view why, const auto &change)
	{
		World::Borrowing borrowing = sound;
		change(borrowing);
		hosted.world.Registry().replace<World::Borrowing>(region, borrowing);
		CHECK_THROWS_WITH_AS(
		    loaded.world.Load(hosted.world.Save()), doctest::Contains(std::string{why}.c_str()),
		    Jettison::Serialise::FormatError);
	};
	broken("borrows from no company", [](World::Borrowing &each) { each.lines.clear(); });
	broken("outside [0, 1)", [](World::Borrowing &each) { each.taxCarry = 10'000; });
	broken("debt below 0", [](World::Borrowing &each) { each.lines.front().owed = -1; });
	broken("nothing owed", [](World::Borrowing &each) { each.lines.front().defaulted = true; });
	broken(
	    "lends a region twice",
	    [](World::Borrowing &each) { each.lines.push_back(each.lines.front()); });
	broken(
	    "the world does not hold",
	    [](World::Borrowing &each) { each.lines.front().companyId = "CompanyC"; });
	hosted.world.Registry().replace<World::Borrowing>(region, sound);
	CHECK_NOTHROW(loaded.world.Load(hosted.world.Save()));
	CHECK(loaded.Line() == sound.lines.front());
}
