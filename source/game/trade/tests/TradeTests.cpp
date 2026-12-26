#include "Hosted.h"
#include "Scenario.h"
#include "TestHelpers.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include <jettison/ecs/Scheduler.h>
#include <jettison/serialise/Archive.h>
#include <jettison/sim/SimWorld.h>

#include <manifest/company/Company.h>
#include <manifest/host/Start.h>
#include <manifest/trade/Economy.h>
#include <manifest/trade/Trade.h>
#include <manifest/travel/Travel.h>
#include <manifest/types/Pricing.h>
#include <manifest/world/Markets.h>
#include <manifest/world/Periods.h>
#include <manifest/world/World.h>

using namespace Manifest::Trade;
using Jettison::Sim::SimWorld;
using Manifest::Command::Actor;
using Manifest::Command::ActorKind;
using Manifest::Command::Receipt;
using Manifest::Command::Result;
using Manifest::World::Kind;
using Manifest::World::Side;
namespace World = Manifest::World;

namespace
{
// The trading scenario with its economy taken out (EconomyTests.cpp has it), so that a case sees only
// the orders it places: no employer makes anything and no region's households want anything.
const Manifest::Content::ContentSet &Trading()
{
	static const Manifest::Content::ContentSet loaded = []
	{
		Manifest::Content::ContentSet set = Manifest::Test::Scenario("trading");
		Manifest::Content::ScenarioDefinition &scenario = set.scenarios.at(set.scenario);
		for (Manifest::Content::RegionDefinition &region : scenario.regions)
			region.population = 0.0;
		for (Manifest::Content::VenueDefinition &venue : scenario.venues)
			for (Manifest::Content::MarketEntry &entry : venue.market)
				entry.regionId.clear();
		return set;
	}();
	return loaded;
}


const Actor kAda{ActorKind::Principal, "Ada"};
const Actor kBea{ActorKind::Principal, "Bea"};
constexpr std::string_view kPhestos = "VenueKaupangr";
constexpr std::string_view kFurs = "ItemFurs";


// Raw microcredits for whole credits a unit.
constexpr std::int64_t Credits(std::int64_t whole)
{
	return whole * 1'000'000;
}


// Every balance, holding and order: what a refused command must leave as it was.
struct Business
{
	std::map<std::pair<Kind, std::string>, std::int64_t> balances;
	std::map<std::pair<Kind, std::string>, World::Stock> stocks;
	std::map<std::string, World::Order> orders;


	bool operator==(const Business &) const = default;
};


// The trading scenario as the host starts it, with the brokers' first quotes only when asked for, so
// a case trades against its own companies: Ada and Bea each with a company of their own, bootstrapped
// with 25,000 credits.
struct Hosted
{
	explicit Hosted(bool quoted = false, const Manifest::Content::ContentSet &base = Trading())
	    : identities{(
	          Manifest::Company::RegisterTypes(), RegisterTypes(), World::RegisterWorld(world))},
	      requests{Manifest::Command::RegisterRequests(world, identities)}
	{
		const Manifest::Content::ContentSet &content = identities.SetContent(base);
		pContent = &content;
		Manifest::Travel::Fleet &fleet =
		    Manifest::Travel::Register(world, requests, identities, content);
		Manifest::Company::RegisterCommands(world, requests, identities, fleet, content);
		Register(world, requests, identities, content);
		World::CreateInitialState(world, identities, content);
		Manifest::Travel::OpenStations(world, fleet);
		AddCompany("Ada", "CompanyA");
		AddCompany("Bea", "CompanyB");
		if (quoted)
			Quote(world, identities, content);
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
		    identities.Create(registry, Kind::CompanyAccount, company), 25'000);
	}


	template <typename T> Receipt Admit(const Actor &actor, std::string_view command, const T &payload)
	{
		return requests.Submit(world, actor, command, kVersion, payload).receipt;
	}


	Result Outcome(const Actor &actor, std::uint64_t sequence) const
	{
		const auto completed = requests.Outcome(actor, sequence);
		REQUIRE(completed);
		return completed->result;
	}


	// The order admitted as the actor's next and run in the next step.
	Result Place(
	    const Actor &actor, Side side, std::uint64_t totes, std::int64_t limit,
	    std::string_view item = kFurs, std::string_view venue = kPhestos)
	{
		return Manifest::Test::RunNext(
		    world, requests, actor, kPlace, kVersion,
		    Manifest::Trade::Place{std::string{venue}, std::string{item}, side, totes, limit});
	}


	// As many one-tote orders, admitted as many to a step as an actor may queue.
	void Rest(const Actor &actor, Side side, std::size_t orders, std::int64_t limit)
	{
		for (std::size_t order = 0; order < orders; ++order)
		{
			REQUIRE(
			    Admit(
			        actor, kPlace,
			        Manifest::Trade::Place{std::string{kPhestos}, std::string{kFurs}, side, 1, limit})
			        .status == Receipt::Status::Queued);
			if ((order + 1) % Manifest::Command::kPendingPerActor == 0)
				world.Step();
		}
		world.Step();
	}


	Result Cancel(const Actor &actor, const std::string &orderId)
	{
		return Manifest::Test::RunNext(
		    world, requests, actor, kCancel, kVersion, Manifest::Trade::Cancel{orderId});
	}


	std::int64_t Balance(Kind kind, std::string_view id) const
	{
		const entt::entity entity = identities.Find(kind, std::string{id});
		REQUIRE(entity != entt::null);
		return world.Registry().get<const World::Account>(entity).balance;
	}


	// The owner's holding of the item at the venue, empty where it holds none.
	World::Holding Held(Kind owner, std::string_view id, std::string_view item = kFurs) const
	{
		const entt::entity entity = identities.Find(owner, std::string{id});
		REQUIRE(entity != entt::null);
		for (const World::Holding &holding : world.Registry().get<const World::Stock>(entity).holdings)
			if (holding.venueId == kPhestos && holding.itemId == item)
				return holding;
		return {std::string{kPhestos}, std::string{item}, 0, 0};
	}


	void Give(std::string_view company, std::uint64_t totes, std::string_view item = kFurs)
	{
		world.Registry()
		    .get<World::Stock>(identities.Find(Kind::Company, std::string{company}))
		    .holdings = {{std::string{kPhestos}, std::string{item}, totes, 0}};
	}


	// The order an actor's request placed, if it rests, by ID.
	std::optional<std::pair<std::string, World::Order>> Placed(
	    std::string_view company, std::uint64_t request) const
	{
		for (const auto [entity, identity, order] :
		     world.Registry().view<const World::Identity, const World::Order>().each())
			if (order.ownerId == company && order.request == request)
				return std::pair{identity.id, order};
		return std::nullopt;
	}


	Business Now() const
	{
		Business now;
		const entt::registry &registry = world.Registry();
		for (const auto [entity, identity, account] :
		     registry.view<const World::Identity, const World::Account>().each())
			now.balances[{identity.kind, identity.id}] = account.balance;
		for (const auto [entity, identity, stock] :
		     registry.view<const World::Identity, const World::Stock>().each())
			now.stocks[{identity.kind, identity.id}] = stock;
		for (const auto [entity, identity, order] :
		     registry.view<const World::Identity, const World::Order>().each())
			now.orders[identity.id] = order;
		return now;
	}


	// Credits anywhere: in accounts and in buy orders' escrow.
	std::int64_t Credits() const
	{
		std::int64_t total = 0;
		for (const auto [entity, account] : world.Registry().view<const World::Account>().each())
			total += account.balance;
		for (const auto [entity, order] : world.Registry().view<const World::Order>().each())
			total += order.escrow;
		return total;
	}


	// Totes of the item anywhere at the venue, available and reserved.
	std::uint64_t Totes(std::string_view item = kFurs) const
	{
		std::uint64_t total = 0;
		for (const auto [entity, stock] : world.Registry().view<const World::Stock>().each())
			for (const World::Holding &holding : stock.holdings)
				if (holding.itemId == item)
					total += holding.available + holding.reserved;
		return total;
	}

	SimWorld world{1.0, 0};
	World::Identities &identities;
	Manifest::Command::Requests &requests;
	const Manifest::Content::ContentSet *pContent{nullptr};
};
} // namespace


TEST_CASE(
    "A buy fills against a resting sell at the maker's price, fees to the venue, the rest resting")
{
	Hosted hosted;
	hosted.Give("CompanyB", 2);

	// A tote of furs is 18.75 of them: two at 100 credits are 3,750, a fee of 15 on each side.
	REQUIRE(hosted.Place(kBea, Side::Sell, 2, Credits(100)) == Result::Succeeded);
	CHECK(hosted.Held(Kind::Company, "CompanyB") == World::Holding{"VenueKaupangr", "ItemFurs", 0, 2});
	const std::int64_t credits = hosted.Credits();
	const std::uint64_t totes = hosted.Totes();

	// Ada bids 120 for three: 2,250 a tote and a fee of 9, 6,777 in escrow.
	REQUIRE(hosted.Place(kAda, Side::Buy, 3, Credits(120)) == Result::Succeeded);
	CHECK(hosted.Held(Kind::Company, "CompanyA") == World::Holding{"VenueKaupangr", "ItemFurs", 2, 0});
	CHECK(hosted.Held(Kind::Company, "CompanyB").reserved == 0);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyB") == 25'000 + 3'750 - 15);
	CHECK(hosted.Balance(Kind::VenueAccount, kPhestos) == 30);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyA") == 25'000 - 6'777);
	CHECK_FALSE(hosted.Placed("CompanyB", 1));
	const auto rest = hosted.Placed("CompanyA", 1);
	REQUIRE(rest);
	CHECK(rest->second.totes == 3);
	CHECK(rest->second.remaining == 1);
	CHECK(rest->second.escrow == 6'777 - 3'765);
	CHECK(hosted.Credits() == credits);
	CHECK(hosted.Totes() == totes);

	// Cancelled, the escrow left comes back: Ada paid for two totes and the fee, nothing more.
	REQUIRE(hosted.Cancel(kBea, rest->first) == Result::NotAuthorised);
	REQUIRE(hosted.Cancel(kAda, rest->first) == Result::Succeeded);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyA") == 25'000 - 3'765);
	CHECK_FALSE(hosted.Placed("CompanyA", 1));
	CHECK(hosted.Cancel(kAda, rest->first) == Result::UnknownTarget);
	CHECK(hosted.Credits() == credits);
}


TEST_CASE(
    "A fill and a reservation are a tote's exact cost rounded once, so a buy funded to the credit "
    "rests")
{
	// A tote is 18.75 furs. At 66.32 a fur it costs 1,243.5, a half credit that rounds up; at 67.04
	// exactly 1,257, which a buy reserves with its fee of 6.
	CHECK(Cost(66'320'000, 18.75, false) == 1'244);
	CHECK(Cost(66'320'000, 18.75, true) == 1'244);
	CHECK(Cost(67'040'000, 18.75, false) == 1'257);
	CHECK(Cost(67'040'000, 18.75, true) == 1'257);
	CHECK(PerTote(67'040'000, 18.75, 40) == 1'263);

	// Units a double holds a shade over their decimal, an authored 0.0975 a tote and three tenths
	// reached by a product, cost their decimal.
	CHECK(Cost(400'000'000, 0.0975, true) == 39);
	CHECK(Cost(10'000'000, 0.1 * 3.0, true) == 3);

	Hosted hosted;
	hosted.world.Registry()
	    .get<World::Account>(hosted.identities.Find(Kind::CompanyAccount, "CompanyA"))
	    .balance = 1'263;
	REQUIRE(hosted.Place(kAda, Side::Buy, 1, 67'040'000) == Result::Succeeded);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyA") == 0);
	CHECK(hosted.Placed("CompanyA", 1)->second.escrow == 1'263);

	// Bea's tote resting at 66.32 fills a bid above it at her price: 1,244 less a fee of 5 to her.
	Hosted filled;
	filled.Give("CompanyB", 1);
	REQUIRE(filled.Place(kBea, Side::Sell, 1, 66'320'000) == Result::Succeeded);
	REQUIRE(filled.Place(kAda, Side::Buy, 1, 67'000'000) == Result::Succeeded);
	CHECK(filled.Balance(Kind::CompanyAccount, "CompanyB") == 25'000 + 1'244 - 5);
	CHECK(filled.Balance(Kind::CompanyAccount, "CompanyA") == 25'000 - 1'244 - 5);
}


TEST_CASE("A count costs the same read afresh or kept from an earlier read")
{
	// Cost keeps the decimals it reads; asked again, and again once more counts than it keeps have
	// been read, it costs a count as it did the first time.
	REQUIRE(Cost(400'000'000, 0.0975, true) == 39);
	CHECK(Cost(400'000'000, 0.0975, true) == 39);
	for (int totes = 1; totes <= 4'096; ++totes)
		CHECK(Cost(1'000'000, 0.0975 * totes, true) >= 0);
	CHECK(Cost(400'000'000, 0.0975, true) == 39);
	CHECK(Cost(10'000'000, 0.1 * 3.0, true) == 3);
}


TEST_CASE(
    "An order lapses in its step in a world just loaded, its book not yet listed, as it does in "
    "the world it came from")
{
	Hosted hosted;
	hosted.Give("CompanyB", 2);
	REQUIRE(hosted.Place(kBea, Side::Sell, 2, Credits(100)) == Result::Succeeded);
	const auto placed = hosted.Placed("CompanyB", 1);
	REQUIRE(placed);
	Hosted loaded;
	loaded.world.Load(hosted.world.Save());
	REQUIRE(loaded.world.Registry().ctx().find<World::Books>() == nullptr);
	Manifest::Host::ForwardTo(hosted.world, placed->second.expiresStep + 1);
	Manifest::Host::ForwardTo(loaded.world, placed->second.expiresStep + 1);
	CHECK_FALSE(hosted.Placed("CompanyB", 1));
	CHECK_FALSE(loaded.Placed("CompanyB", 1));
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
}


TEST_CASE("A sell's reserved totes cannot load, and come back when it is cancelled")
{
	Hosted hosted;
	hosted.Give("CompanyA", 4);
	entt::registry &registry = hosted.world.Registry();
	const entt::entity ship = hosted.identities.Create(registry, Kind::Ship, "Ship1");
	registry.emplace<World::Ship>(ship, "CompanyA", "HullLoneTraderStarter", std::string{kPhestos});
	registry.emplace<World::Cargo>(ship);
	REQUIRE(hosted.Place(kAda, Side::Sell, 3, Credits(100)) == Result::Succeeded);
	const auto load = [&](std::uint64_t totes)
	{
		return Manifest::Test::RunNext(
		    hosted.world, hosted.requests, kAda, Manifest::Company::kLoad, kVersion,
		    Manifest::Company::Move{"Ship1", std::string{kPhestos}, std::string{kFurs}, totes});
	};
	CHECK(load(2) == Result::InsufficientStock);
	CHECK(load(1) == Result::Succeeded);
	REQUIRE(hosted.Cancel(kAda, hosted.Placed("CompanyA", 1)->first) == Result::Succeeded);
	CHECK(hosted.Held(Kind::Company, "CompanyA") == World::Holding{"VenueKaupangr", "ItemFurs", 3, 0});
}


TEST_CASE("Within a price the older order fills first, and a better price before both")
{
	Hosted hosted;
	hosted.AddCompany("Cy", "CompanyC");
	const Actor cy{ActorKind::Principal, "Cy"};
	hosted.Give("CompanyA", 1);
	hosted.Give("CompanyB", 1);
	hosted.world.Registry()
	    .get<World::Stock>(hosted.identities.Find(Kind::Company, "CompanyC"))
	    .holdings = {{std::string{kPhestos}, std::string{kFurs}, 1, 0}};

	// Bea's first at 100, then Ada's at 100, then Cy's under both at 90.
	REQUIRE(hosted.Place(kBea, Side::Sell, 1, Credits(100)) == Result::Succeeded);
	REQUIRE(hosted.Place(kAda, Side::Sell, 1, Credits(100)) == Result::Succeeded);
	REQUIRE(hosted.Place(cy, Side::Sell, 1, Credits(90)) == Result::Succeeded);

	hosted.AddCompany("Di", "CompanyD");
	const Actor di{ActorKind::Principal, "Di"};
	REQUIRE(hosted.Place(di, Side::Buy, 2, Credits(100)) == Result::Succeeded);
	CHECK_FALSE(hosted.Placed("CompanyC", 1));
	CHECK_FALSE(hosted.Placed("CompanyB", 1));
	CHECK(hosted.Placed("CompanyA", 1));

	// 90 for one tote then 100 for the other: 1,688 and 1,875, a fee of 7 and 8.
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyD") == 25'000 - 1'688 - 7 - 1'875 - 8);
}


TEST_CASE("An order matches until the step it expires at, and that step's sweep gives it back")
{
	Hosted hosted;
	hosted.Give("CompanyB", 2);
	REQUIRE(hosted.Place(kBea, Side::Sell, 2, Credits(100)) == Result::Succeeded);
	const auto placed = hosted.Placed("CompanyB", 1);
	REQUIRE(placed);
	const std::string id = placed->first;
	const World::Order order = placed->second;

	// Placed in step 0 with a day's life at one-second steps.
	CHECK(order.expiresStep == 86'400);
	CHECK(order.sequence == 1);

	// Brought to the step before: it still trades.
	auto at = [&](std::uint64_t expires)
	{
		hosted.world.Registry().patch<World::Order>(
		    hosted.identities.Find(Kind::Order, id),
		    [&](World::Order &order) { order.expiresStep = expires; });
	};
	at(hosted.world.Clock().Step() + 1);
	REQUIRE(hosted.Place(kAda, Side::Buy, 1, Credits(100)) == Result::Succeeded);
	CHECK(hosted.Held(Kind::Company, "CompanyA").available == 1);

	// At its step a buy runs before the sweep, and finds nothing to fill: it rests instead.
	REQUIRE(hosted.Placed("CompanyB", 1));
	at(hosted.world.Clock().Step());
	const std::int64_t before = hosted.Balance(Kind::CompanyAccount, "CompanyA");
	REQUIRE(hosted.Place(kAda, Side::Buy, 1, Credits(100)) == Result::Succeeded);
	CHECK(hosted.Held(Kind::Company, "CompanyA").available == 1);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyA") == before - 1'883);
	CHECK_FALSE(hosted.Placed("CompanyB", 1));
	CHECK(hosted.Held(Kind::Company, "CompanyB") == World::Holding{"VenueKaupangr", "ItemFurs", 1, 0});
}


TEST_CASE("Every good a station makes, its broker buys at its maker's wages once the shelf is bare")
{
	for (const std::string scenario : {"trading", "governance", "stargates"})
	{
		CAPTURE(scenario);
		Hosted hosted{false, Manifest::Test::Scenario(scenario)};
		entt::registry &registry = hosted.world.Registry();
		for (const auto [entity, identity, stock] :
		     registry.view<const World::Identity, World::Stock>().each())
			if (identity.kind == Kind::Broker)
			{
				stock.holdings.clear();

				// A tote of gold is past its purse, and no matter of price.
				registry.get<World::Account>(hosted.identities.Find(Kind::BrokerAccount, identity.id))
				    .balance = Manifest::Core::kMaxCredits;
			}
		Quote(hosted.world, hosted.identities, *hosted.pContent);

		const Manifest::Content::ContentSet &content = *hosted.pContent;
		for (const Manifest::Content::VenueDefinition &venue : content.scenarios.at(scenario).venues)
			for (const Manifest::Content::MarketEntry &entry : venue.market)
			{
				if (entry.production <= 0.0)
					continue;
				std::int64_t bid = 0;
				for (const entt::entity order : World::Listing(registry, venue.venueId, entry.itemId))
					bid = std::max(bid, registry.get<const World::Order>(order).limit);
				CAPTURE(venue.venueId);
				CAPTURE(entry.itemId);
				CHECK(
				    static_cast<double>(bid) >=
				    static_cast<double>(
				        Manifest::Core::BasePrice(
				            Manifest::Content::FindItem(content, entry.itemId)->basePrice)
				            .value()
				            .Raw()) *
				        content.tuning.production.wageShare);
			}
	}
}


TEST_CASE("A tender is priced from the asks a buyer could take now, not from one at its expiry step")
{
	Hosted hosted;
	const Manifest::Trade::Pricer pricer =
	    Manifest::Trade::MakePricer(hosted.world, hosted.identities, Trading());
	const auto price = [&] { return pricer.tenderPrice(hosted.world, kPhestos, kFurs); };
	const std::optional<std::int64_t> native = price();
	const auto ask =
	    [&](const Manifest::Command::Actor &actor, const std::string &companyId, int credits)
	{
		hosted.Give(companyId, 1);
		REQUIRE(hosted.Place(actor, Side::Sell, 1, Credits(credits)) == Result::Succeeded);
	};
	ask(kAda, "CompanyA", 100);
	ask(kBea, "CompanyB", 60);
	REQUIRE(price() == Credits(60));

	// Both reach their expiry step one after the other, before its sweep has run.
	const auto expire = [&](const std::string &companyId)
	{
		const auto placed = hosted.Placed(companyId, 1);
		REQUIRE(placed);
		hosted.world.Registry().patch<World::Order>(
		    hosted.identities.Find(Kind::Order, placed->first),
		    [&](World::Order &order) { order.expiresStep = hosted.world.Clock().Step(); });
	};
	expire("CompanyB");
	CHECK(price() == Credits(100));
	expire("CompanyA");
	CHECK(price() == native);
}


namespace
{
// Trading() with a market's warehouse listing 5 totes and one company 3 of them.
const Manifest::Content::ContentSet &Capped()
{
	static const Manifest::Content::ContentSet capped = []
	{
		Manifest::Content::ContentSet set = Trading();
		set.tuning.market.consignmentMarketTotes = 5;
		set.tuning.market.consignmentCompanyTotes = 3;
		return set;
	}();
	return capped;
}


// The company's resting order, by ID; its requests before the one that placed it may have been refused.
std::optional<std::pair<std::string, World::Order>> Listing(
    const Hosted &hosted, std::string_view company)
{
	for (const auto [entity, identity, order] :
	     hosted.world.Registry().view<const World::Identity, const World::Order>().each())
		if (order.ownerId == company)
			return std::pair{identity.id, order};
	return std::nullopt;
}


// The brokers with no goods or funds, so that none quotes a day's passing into the listings.
void Unfunded(Hosted &hosted)
{
	for (const auto [entity, identity, account] :
	     hosted.world.Registry().view<const World::Identity, World::Account>().each())
		if (identity.kind == Kind::BrokerAccount)
			account.balance = 0;
	for (const auto [entity, identity, stock] :
	     hosted.world.Registry().view<const World::Identity, World::Stock>().each())
		if (identity.kind == Kind::Broker)
			stock.holdings.clear();
}


constexpr std::uint64_t kDay = 86'400;
constexpr std::int64_t kStorageFee = 20;


Result Listed(
    Hosted &hosted, const Actor &actor, std::uint64_t totes, std::int64_t limit,
    std::string_view item = kFurs)
{
	return Manifest::Test::RunNext(
	    hosted.world, hosted.requests, actor, kConsign, kVersion,
	    Manifest::Trade::Consign{std::string{kPhestos}, std::string{item}, totes, limit});
}
} // namespace


TEST_CASE("A consignment rests with no expiry, sells where it lies and pays its storage fee each day")
{
	Hosted hosted;
	Unfunded(hosted);
	hosted.Give("CompanyB", 4);
	REQUIRE(Trading().tuning.market.consignmentFeePerToteDay == kStorageFee);

	// Only what the warehouse holds available is listed; the rest, a tote, stays free to load.
	CHECK(Listed(hosted, kBea, 5, Credits(10)) == Result::InsufficientStock);
	CHECK(Listed(hosted, kBea, 0, Credits(10)) == Result::InvalidQuantity);
	CHECK(Listed(hosted, kBea, 3, 0) == Result::InvalidPrice);
	CHECK_FALSE(Listing(hosted, "CompanyB"));
	REQUIRE(Listed(hosted, kBea, 3, Credits(10)) == Result::Succeeded);
	const auto listing = Listing(hosted, "CompanyB");
	REQUIRE(listing);
	CHECK(listing->second.consigned);
	CHECK(listing->second.expiresStep == 0);
	CHECK(hosted.Held(Kind::Company, "CompanyB") == World::Holding{"VenueKaupangr", "ItemFurs", 1, 3});

	// A day's last step takes the fee for its three totes, logged as the company's, and the listing a
	// day's life would have ended is still on the book.
	const std::int64_t credits = hosted.Credits();
	(void)hosted.world.Events().Take();
	Manifest::Host::ForwardTo(hosted.world, kDay);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyB") == 25'000 - 3 * kStorageFee);
	std::vector<World::Activity> stored;
	for (const Jettison::Sim::SimEvent &raised : hosted.world.Events().Take())
		if (const auto *pActivity = raised.event.try_cast<const World::Activity>();
		    pActivity && pActivity->what == "storage")
			stored.push_back(*pActivity);
	REQUIRE(stored.size() == 1);
	CHECK(stored.front().companyId == "CompanyB");
	CHECK(stored.front().placeId == kPhestos);
	CHECK(stored.front().itemId == kFurs);
	CHECK(stored.front().totes == 3);
	CHECK(stored.front().credits == -3 * kStorageFee);
	CHECK(hosted.Balance(Kind::VenueAccount, kPhestos) == 3 * kStorageFee);
	CHECK(hosted.Credits() == credits);
	REQUIRE(Listing(hosted, "CompanyB"));

	// A buyer takes two where they lie, at the listed price, the fill's fees as any fill's.
	REQUIRE(hosted.Place(kAda, Side::Buy, 2, Credits(10)) == Result::Succeeded);
	CHECK(hosted.Held(Kind::Company, "CompanyA") == World::Holding{"VenueKaupangr", "ItemFurs", 2, 0});
	CHECK(hosted.Held(Kind::Company, "CompanyB") == World::Holding{"VenueKaupangr", "ItemFurs", 1, 1});
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyB") == 25'000 - 3 * kStorageFee + 375 - 2);
	CHECK(Listing(hosted, "CompanyB")->second.remaining == 1);

	// The next day's fee is for the tote left; withdrawing the listing gives it back to load.
	const std::int64_t balance = hosted.Balance(Kind::CompanyAccount, "CompanyB");
	Manifest::Host::ForwardTo(hosted.world, 2 * kDay);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyB") == balance - kStorageFee);
	REQUIRE(hosted.Cancel(kBea, Listing(hosted, "CompanyB")->first) == Result::Succeeded);
	CHECK(hosted.Held(Kind::Company, "CompanyB") == World::Holding{"VenueKaupangr", "ItemFurs", 2, 0});
	Manifest::Host::ForwardTo(hosted.world, 3 * kDay);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyB") == balance - kStorageFee);
}


TEST_CASE("A consignment past the market's or the company's share is refused whole, until space frees")
{
	Hosted hosted{false, Capped()};
	hosted.Give("CompanyA", 4);
	hosted.Give("CompanyB", 4);
	const Business before = hosted.Now();
	CHECK(Listed(hosted, kAda, 4, Credits(100)) == Result::CapacityExceeded);
	CHECK(hosted.Now() == before);
	REQUIRE(Listed(hosted, kAda, 3, Credits(100)) == Result::Succeeded);
	CHECK(Listed(hosted, kAda, 1, Credits(100)) == Result::CapacityExceeded);

	// The market lists 2 totes more: Bea's 3 would pass her own share but not the market's.
	CHECK(Listed(hosted, kBea, 3, Credits(100)) == Result::CapacityExceeded);
	REQUIRE(Listed(hosted, kBea, 2, Credits(100)) == Result::Succeeded);
	CHECK(Listed(hosted, kBea, 1, Credits(100)) == Result::CapacityExceeded);

	// A listing that sold or was withdrawn frees its space.
	REQUIRE(hosted.Cancel(kAda, Listing(hosted, "CompanyA")->first) == Result::Succeeded);
	REQUIRE(Listed(hosted, kBea, 1, Credits(100)) == Result::Succeeded);
	CHECK(Listed(hosted, kBea, 1, Credits(100)) == Result::CapacityExceeded);
}


TEST_CASE("A good kept in cases is stored by the litre, its caps and its day's fee a tote's 125th each")
{
	Manifest::Content::ContentSet cased = Capped();
	std::ranges::find(cased.gameMode.items, kFurs, &Manifest::Core::ItemNode::itemId)->container =
	    Manifest::Core::Container::Case;
	Hosted hosted{false, cased};
	Unfunded(hosted);
	hosted.Give("CompanyB", 500);

	// The company's 3 totes are 375 cases.
	CHECK(Listed(hosted, kBea, 376, Credits(1'000)) == Result::CapacityExceeded);
	REQUIRE(Listed(hosted, kBea, 126, Credits(1'000)) == Result::Succeeded);
	Manifest::Host::ForwardTo(hosted.world, kDay);

	// A tote's fee and a case's, up to the next whole credit.
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyB") == 25'000 - kStorageFee - 1);
}


TEST_CASE("A case of gold is bought at one venue and sold at another, which a tote of it never was")
{
	constexpr std::string_view kMine = "VenueHiminbjorg";
	constexpr std::string_view kBuyer = "VenueBreidablik";
	constexpr std::string_view kGold = "ItemGold";
	constexpr std::int64_t kFunds = 10'000'000;
	Hosted hosted{true};
	const auto account = [&](Kind kind, std::string_view id) -> World::Account &
	{
		return hosted.world.Registry().get<World::Account>(
		    hosted.identities.Find(kind, std::string{id}));
	};
	account(Kind::CompanyAccount, "CompanyA").balance = kFunds;
	const auto holdings = [&]() -> std::vector<World::Holding> &
	{
		return hosted.world.Registry()
		    .get<World::Stock>(hosted.identities.Find(Kind::Company, "CompanyA"))
		    .holdings;
	};

	REQUIRE(hosted.Place(kAda, Side::Buy, 1, Credits(5'000), kGold, kMine) == Result::Succeeded);
	REQUIRE(holdings() == std::vector<World::Holding>{{std::string{kMine}, std::string{kGold}, 1, 0}});
	const std::int64_t cost = kFunds - hosted.Balance(Kind::CompanyAccount, "CompanyA");
	CHECK(cost > 1'000'000);
	CHECK(cost < 3'500'000);

	// Carried there, it sells to a buyer with the credits for it.
	holdings().front().venueId = kBuyer;
	account(Kind::CompanyAccount, "CompanyB").balance = kFunds;
	REQUIRE(hosted.Place(kBea, Side::Buy, 1, Credits(4'000), kGold, kBuyer) == Result::Succeeded);
	const std::int64_t before = hosted.Balance(Kind::CompanyAccount, "CompanyA");
	REQUIRE(hosted.Place(kAda, Side::Sell, 1, Credits(3'000), kGold, kBuyer) == Result::Succeeded);
	CHECK(holdings().empty());
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyA") > before + 1'500'000);
}


TEST_CASE("A consignment whose owner cannot pay a day's fee goes to auction for it")
{
	Hosted hosted;
	Unfunded(hosted);
	hosted.Give("CompanyA", 2);
	hosted.Give("CompanyB", 3);
	REQUIRE(Listed(hosted, kAda, 2, Credits(100)) == Result::Succeeded);
	REQUIRE(Listed(hosted, kBea, 3, Credits(100)) == Result::Succeeded);
	hosted.world.Registry()
	    .get<World::Account>(hosted.identities.Find(Kind::CompanyAccount, "CompanyB"))
	    .balance = 3 * kStorageFee - 1;
	Manifest::Host::ForwardTo(hosted.world, kDay);

	// Ada, ahead in the book, paid; Bea's listing is gone and nothing was taken from her.
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyA") == 25'000 - 2 * kStorageFee);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyB") == 3 * kStorageFee - 1);
	CHECK(hosted.Balance(Kind::VenueAccount, kPhestos) == 2 * kStorageFee);
	CHECK(Listing(hosted, "CompanyA"));
	CHECK_FALSE(Listing(hosted, "CompanyB"));
	CHECK(hosted.Held(Kind::Company, "CompanyB").available == 0);
	CHECK(hosted.Held(Kind::Company, "CompanyB").reserved == 0);
	const auto auction = hosted.world.Registry().get<const World::Auction>(
	    hosted.identities.Find(Kind::Auction, "Auction1"));
	CHECK(auction.debtorId == "CompanyB");
	CHECK(auction.itemId == kFurs);
	CHECK(auction.totes == 3);
	CHECK(auction.owed == 3 * kStorageFee);
}


TEST_CASE("A save keeps a consignment, and refuses one that expires or is not a company's sell")
{
	Hosted hosted;
	Unfunded(hosted);
	hosted.Give("CompanyB", 3);
	REQUIRE(Listed(hosted, kBea, 3, Credits(500)) == Result::Succeeded);
	Hosted loaded;
	Unfunded(loaded);
	loaded.world.Load(hosted.world.Save());
	CHECK(loaded.Now() == hosted.Now());
	CHECK(Listing(loaded, "CompanyB")->second.consigned);
	Manifest::Host::ForwardTo(hosted.world, kDay);
	Manifest::Host::ForwardTo(loaded.world, kDay);
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());

	hosted.world.Registry().patch<World::Order>(
	    hosted.identities.Find(Kind::Order, Listing(hosted, "CompanyB")->first),
	    [](World::Order &order) { order.expiresStep = 5; });
	CHECK_THROWS_WITH_AS(
	    loaded.world.Load(hosted.world.Save()), doctest::Contains("a consignment that is not"),
	    Jettison::Serialise::FormatError);
}


namespace
{
template <typename T>
Result Ran(Hosted &hosted, const Actor &actor, std::string_view command, const T &payload)
{
	return Manifest::Test::RunNext(hosted.world, hosted.requests, actor, command, kVersion, payload);
}


Result Issued(Hosted &hosted, const Actor &actor, std::uint64_t totes)
{
	return Ran(
	    hosted, actor, kIssueWarrant, IssueWarrant{std::string{kPhestos}, std::string{kFurs}, totes});
}


// The receipt the company holds, by ID.
std::optional<std::pair<std::string, World::Warrant>> HeldWarrant(
    const Hosted &hosted, std::string_view company)
{
	for (const auto [entity, identity, warrant] :
	     hosted.world.Registry().view<const World::Identity, const World::Warrant>().each())
		if (warrant.holderId == company)
			return std::pair{identity.id, warrant};
	return std::nullopt;
}


std::vector<World::Activity> Activities(Hosted &hosted, std::string_view what)
{
	std::vector<World::Activity> taken;
	for (const Jettison::Sim::SimEvent &raised : hosted.world.Events().Take())
		if (const auto *pActivity = raised.event.try_cast<const World::Activity>();
		    pActivity && pActivity->what == what)
			taken.push_back(*pActivity);
	return taken;
}
} // namespace


TEST_CASE("A warehouse receipt changes hands at its price, and its new holder collects the goods")
{
	Hosted hosted;
	Unfunded(hosted);
	hosted.Give("CompanyB", 4);
	CHECK(Issued(hosted, kBea, 5) == Result::InsufficientStock);
	CHECK(Issued(hosted, kBea, 0) == Result::InvalidQuantity);
	CHECK(
	    Ran(hosted, kBea, kIssueWarrant, IssueWarrant{std::string{kPhestos}, "ItemNowhere", 1}) ==
	    Result::UnknownTarget);
	REQUIRE(Issued(hosted, kBea, 3) == Result::Succeeded);
	const auto issued = HeldWarrant(hosted, "CompanyB");
	REQUIRE(issued);
	const std::string id = issued->first;
	CHECK(id == "Warrant1");
	CHECK(issued->second == World::Warrant{"CompanyB", "VenueKaupangr", "ItemFurs", 3, 0});
	CHECK(hosted.Held(Kind::Company, "CompanyB") == World::Holding{"VenueKaupangr", "ItemFurs", 1, 0});

	// Not offered, it is not for sale; only its holder offers it, at a price an account holds.
	CHECK(Ran(hosted, kAda, kBuyWarrant, BuyWarrant{id, 3, 0}) == Result::InvalidPrice);
	CHECK(Ran(hosted, kAda, kOfferWarrant, OfferWarrant{id, 600}) == Result::NotAuthorised);
	CHECK(Ran(hosted, kBea, kOfferWarrant, OfferWarrant{id, -1}) == Result::InvalidPrice);
	CHECK(Ran(hosted, kBea, kOfferWarrant, OfferWarrant{"Warrant9", 600}) == Result::UnknownTarget);
	REQUIRE(Ran(hosted, kBea, kOfferWarrant, OfferWarrant{id, 600}) == Result::Succeeded);

	// The buyer's quote must be the offer as it stands, and a holder does not buy its own.
	const Business before = hosted.Now();
	CHECK(Ran(hosted, kBea, kBuyWarrant, BuyWarrant{id, 3, 600}) == Result::NotAuthorised);
	CHECK(Ran(hosted, kAda, kBuyWarrant, BuyWarrant{id, 3, 500}) == Result::InvalidPrice);
	CHECK(Ran(hosted, kAda, kBuyWarrant, BuyWarrant{id, 2, 600}) == Result::InvalidPrice);
	CHECK(hosted.Now() == before);

	// Bought, the title passes whole and the goods stay where they lie; each side pays the listing fee.
	const std::int64_t fee = *Fee(600, Trading().tuning.market.listingFeeBps);
	REQUIRE(fee > 0);
	const std::int64_t credits = hosted.Credits();
	(void)hosted.world.Events().Take();
	REQUIRE(Ran(hosted, kAda, kBuyWarrant, BuyWarrant{id, 3, 600}) == Result::Succeeded);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyA") == 25'000 - 600 - fee);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyB") == 25'000 + 600 - fee);
	CHECK(hosted.Balance(Kind::VenueAccount, kPhestos) == 2 * fee);
	CHECK(hosted.Credits() == credits);
	const std::vector<World::Activity> traded = Activities(hosted, "receipt");
	REQUIRE(traded.size() == 2);
	CHECK(traded[0].companyId == "CompanyA");
	CHECK(traded[0].credits == -600 - fee);
	CHECK(traded[1].companyId == "CompanyB");
	CHECK(traded[1].credits == 600 - fee);
	CHECK(traded[1].totes == 3);
	CHECK_FALSE(HeldWarrant(hosted, "CompanyB"));
	CHECK(
	    HeldWarrant(hosted, "CompanyA")->second ==
	    World::Warrant{"CompanyA", "VenueKaupangr", "ItemFurs", 3, 0});
	CHECK(Ran(hosted, kBea, kBuyWarrant, BuyWarrant{id, 3, 600}) == Result::InvalidPrice);

	// The new holder collects part, then the rest, which ends the receipt.
	CHECK(Ran(hosted, kBea, kCollectWarrant, CollectWarrant{id, 1}) == Result::NotAuthorised);
	CHECK(Ran(hosted, kAda, kCollectWarrant, CollectWarrant{id, 4}) == Result::InvalidQuantity);
	REQUIRE(Ran(hosted, kAda, kCollectWarrant, CollectWarrant{id, 2}) == Result::Succeeded);
	CHECK(hosted.Held(Kind::Company, "CompanyA") == World::Holding{"VenueKaupangr", "ItemFurs", 2, 0});
	CHECK(HeldWarrant(hosted, "CompanyA")->second.totes == 1);
	REQUIRE(Ran(hosted, kAda, kCollectWarrant, CollectWarrant{id, 1}) == Result::Succeeded);
	CHECK(hosted.Held(Kind::Company, "CompanyA") == World::Holding{"VenueKaupangr", "ItemFurs", 3, 0});
	CHECK_FALSE(HeldWarrant(hosted, "CompanyA"));
	CHECK(Ran(hosted, kAda, kCollectWarrant, CollectWarrant{id, 1}) == Result::UnknownTarget);
}


TEST_CASE("A receipt is stored within the consignment caps, its holder paying daily or losing it")
{
	Hosted hosted{false, Capped()};
	Unfunded(hosted);
	hosted.Give("CompanyA", 4);
	hosted.Give("CompanyB", 4);

	// Ada's receipt fills her share, listing or receipt; the market has 2 totes left for Bea.
	REQUIRE(Issued(hosted, kAda, 3) == Result::Succeeded);
	CHECK(Issued(hosted, kAda, 1) == Result::CapacityExceeded);
	CHECK(Listed(hosted, kAda, 1, Credits(100)) == Result::CapacityExceeded);
	CHECK(Issued(hosted, kBea, 3) == Result::CapacityExceeded);
	REQUIRE(Issued(hosted, kBea, 2) == Result::Succeeded);

	// Bought, Bea's would pass Ada's share.
	const std::string bea = HeldWarrant(hosted, "CompanyB")->first;
	REQUIRE(Ran(hosted, kBea, kOfferWarrant, OfferWarrant{bea, 100}) == Result::Succeeded);
	CHECK(Ran(hosted, kAda, kBuyWarrant, BuyWarrant{bea, 2, 100}) == Result::CapacityExceeded);

	// A day's last step: Ada pays for her three totes; Bea cannot pay for her two, which go to auction.
	hosted.world.Registry()
	    .get<World::Account>(hosted.identities.Find(Kind::CompanyAccount, "CompanyB"))
	    .balance = 2 * kStorageFee - 1;
	(void)hosted.world.Events().Take();
	Manifest::Host::ForwardTo(hosted.world, kDay);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyA") == 25'000 - 3 * kStorageFee);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyB") == 2 * kStorageFee - 1);
	CHECK(hosted.Balance(Kind::VenueAccount, kPhestos) == 3 * kStorageFee);
	const std::vector<World::Activity> stored = Activities(hosted, "storage");
	REQUIRE(stored.size() == 1);
	CHECK(stored.front().companyId == "CompanyA");
	CHECK(stored.front().totes == 3);
	CHECK(stored.front().credits == -3 * kStorageFee);
	CHECK(HeldWarrant(hosted, "CompanyA"));
	CHECK_FALSE(HeldWarrant(hosted, "CompanyB"));
	CHECK(hosted.Held(Kind::Company, "CompanyB") == World::Holding{"VenueKaupangr", "ItemFurs", 2, 0});
	CHECK(hosted.identities.Find(Kind::Auction, "Auction1") != entt::null);
}


TEST_CASE("A save keeps a warehouse receipt, and refuses one held by no company or holding nothing")
{
	Hosted hosted;
	Unfunded(hosted);
	hosted.Give("CompanyB", 3);
	REQUIRE(Issued(hosted, kBea, 3) == Result::Succeeded);
	const std::string id = HeldWarrant(hosted, "CompanyB")->first;
	REQUIRE(Ran(hosted, kBea, kOfferWarrant, OfferWarrant{id, 900}) == Result::Succeeded);
	Hosted loaded;
	Unfunded(loaded);
	loaded.world.Load(hosted.world.Save());
	CHECK(HeldWarrant(loaded, "CompanyB") == HeldWarrant(hosted, "CompanyB"));
	Manifest::Host::ForwardTo(hosted.world, kDay);
	Manifest::Host::ForwardTo(loaded.world, kDay);
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());

	// A receipt issued after the load is numbered on from the save's.
	hosted.Give("CompanyA", 1);
	loaded.Give("CompanyA", 1);
	REQUIRE(Issued(loaded, kAda, 1) == Result::Succeeded);
	CHECK(HeldWarrant(loaded, "CompanyA")->first == "Warrant2");

	const entt::entity entity = hosted.identities.Find(Kind::Warrant, id);
	hosted.world.Registry().patch<World::Warrant>(
	    entity, [](World::Warrant &warrant) { warrant.holderId = "CompanyZ"; });
	CHECK_THROWS_WITH_AS(
	    loaded.world.Load(hosted.world.Save()), doctest::Contains("held by a company"),
	    Jettison::Serialise::FormatError);
	hosted.world.Registry().patch<World::Warrant>(
	    entity,
	    [](World::Warrant &warrant)
	    {
		    warrant.holderId = "CompanyB";
		    warrant.totes = 0;
	    });
	CHECK_THROWS_WITH_AS(
	    loaded.world.Load(hosted.world.Save()), doctest::Contains("holds no totes"),
	    Jettison::Serialise::FormatError);
}


namespace
{
// A forward contract at Phestos for furs, offered by the actor.
Result Promised(
    Hosted &hosted, const Actor &actor, std::uint64_t totes, std::int64_t price, std::uint32_t days,
    bool sell)
{
	return Ran(
	    hosted, actor, kOfferForward,
	    OfferForward{std::string{kPhestos}, std::string{kFurs}, totes, price, days, sell});
}


const World::Forward *ForwardBy(const Hosted &hosted, const std::string &id)
{
	const entt::entity entity = hosted.identities.Find(Kind::Forward, id);
	return entity == entt::null ? nullptr : &hosted.world.Registry().get<const World::Forward>(entity);
}


void SetBalance(Hosted &hosted, std::string_view company, std::int64_t credits)
{
	hosted.world.Registry()
	    .get<World::Account>(hosted.identities.Find(Kind::CompanyAccount, std::string{company}))
	    .balance = credits;
}


// The last step of the day after the first, which a contract of one day made on the first is due by.
constexpr std::uint64_t kDue = 2 * kDay - 1;
} // namespace


TEST_CASE("A forward contract is delivered with a receipt, its price paid and both margins returned")
{
	Hosted hosted;
	Unfunded(hosted);
	hosted.Give("CompanyB", 4);
	const std::int64_t credits = hosted.Credits();

	// Bea need not hold the goods to promise them; a fifth of the price is her margin.
	REQUIRE(Promised(hosted, kBea, 3, 1'000, 1, true) == Result::Succeeded);
	const std::string id = "Forward1";
	REQUIRE(ForwardBy(hosted, id));
	CHECK(
	    *ForwardBy(hosted, id) ==
	    World::Forward{"CompanyB", "", "VenueKaupangr", "ItemFurs", 3, 1'000, 200, kDue});
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyB") == 25'000 - 200);
	CHECK(hosted.Balance(Kind::BondAccount, id) == 200);

	// Accepted only as it stands, and only by another company, once.
	CHECK(
	    Ran(hosted, kBea, kAcceptForward, AcceptForward{id, 3, 1'000, kDue}) == Result::NotAuthorised);
	CHECK(Ran(hosted, kAda, kAcceptForward, AcceptForward{id, 3, 900, kDue}) == Result::InvalidPrice);
	CHECK(Ran(hosted, kAda, kAcceptForward, AcceptForward{id, 2, 1'000, kDue}) == Result::InvalidPrice);
	CHECK(
	    Ran(hosted, kAda, kAcceptForward, AcceptForward{id, 3, 1'000, kDue + 1}) ==
	    Result::InvalidPrice);
	CHECK(
	    Ran(hosted, kAda, kAcceptForward, AcceptForward{"Forward9", 3, 1'000, kDue}) ==
	    Result::UnknownTarget);
	REQUIRE(Ran(hosted, kAda, kAcceptForward, AcceptForward{id, 3, 1'000, kDue}) == Result::Succeeded);
	CHECK(ForwardBy(hosted, id)->buyerId == "CompanyA");
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyA") == 25'000 - 200);
	CHECK(hosted.Balance(Kind::BondAccount, id) == 400);
	CHECK(Ran(hosted, kBea, kWithdrawForward, WithdrawForward{id}) == Result::Closed);

	// Delivered by its seller alone, with a receipt it holds for exactly the goods.
	REQUIRE(Issued(hosted, kBea, 1) == Result::Succeeded);
	REQUIRE(Issued(hosted, kBea, 3) == Result::Succeeded);
	CHECK(Ran(hosted, kAda, kDeliverForward, DeliverForward{id, "Warrant2"}) == Result::NotAuthorised);
	CHECK(
	    Ran(hosted, kBea, kDeliverForward, DeliverForward{id, "Warrant1"}) == Result::InvalidQuantity);
	CHECK(Ran(hosted, kBea, kDeliverForward, DeliverForward{id, "Warrant9"}) == Result::UnknownTarget);
	CHECK(hosted.Credits() == credits);
	const std::int64_t fee = *Fee(1'000, Trading().tuning.market.listingFeeBps);
	(void)hosted.world.Events().Take();
	REQUIRE(Ran(hosted, kBea, kDeliverForward, DeliverForward{id, "Warrant2"}) == Result::Succeeded);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyA") == 25'000 - 1'000 - fee);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyB") == 25'000 + 1'000 - fee);
	CHECK(hosted.Balance(Kind::VenueAccount, kPhestos) == 2 * fee);
	CHECK(hosted.Credits() == credits);
	CHECK(Activities(hosted, "forward").size() == 2);
	CHECK(
	    HeldWarrant(hosted, "CompanyA")->second ==
	    World::Warrant{"CompanyA", "VenueKaupangr", "ItemFurs", 3, 0});
	CHECK_FALSE(ForwardBy(hosted, id));
	CHECK(hosted.identities.Find(Kind::BondAccount, id) == entt::null);
}


TEST_CASE("A forward contract defaulted on is settled by its margins, and one unaccepted lapses")
{
	Hosted hosted;
	Unfunded(hosted);
	hosted.Give("CompanyB", 3);
	const std::int64_t credits = hosted.Credits();

	SUBCASE("a seller who has not delivered by the due step")
	{
		REQUIRE(Promised(hosted, kAda, 3, 1'000, 1, false) == Result::Succeeded);
		CHECK(ForwardBy(hosted, "Forward1")->buyerId == "CompanyA");
		REQUIRE(
		    Ran(hosted, kBea, kAcceptForward, AcceptForward{"Forward1", 3, 1'000, kDue}) ==
		    Result::Succeeded);
		Manifest::Host::ForwardTo(hosted.world, kDue);
		CHECK(ForwardBy(hosted, "Forward1"));
		Manifest::Host::ForwardTo(hosted.world, kDue + 1);
		CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyA") == 25'000 + 200);
		CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyB") == 25'000 - 200);
	}
	SUBCASE("a buyer who cannot pay on delivery")
	{
		REQUIRE(Promised(hosted, kBea, 3, 1'000, 1, true) == Result::Succeeded);
		REQUIRE(
		    Ran(hosted, kAda, kAcceptForward, AcceptForward{"Forward1", 3, 1'000, kDue}) ==
		    Result::Succeeded);
		REQUIRE(Issued(hosted, kBea, 3) == Result::Succeeded);

		// A credit short of the price and its fee, his margin counted towards them.
		const std::int64_t fee = *Fee(1'000, Trading().tuning.market.listingFeeBps);
		SetBalance(hosted, "CompanyA", 1'000 + fee - 200 - 1);
		const std::int64_t left = hosted.Credits();
		REQUIRE(
		    Ran(hosted, kBea, kDeliverForward, DeliverForward{"Forward1", "Warrant1"}) ==
		    Result::Succeeded);
		CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyA") == 1'000 + fee - 200 - 1);
		CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyB") == 25'000 + 200);
		CHECK(HeldWarrant(hosted, "CompanyB"));
		CHECK_FALSE(HeldWarrant(hosted, "CompanyA"));
		CHECK(hosted.Credits() == left);
		SetBalance(hosted, "CompanyA", 25'000 - 200);
	}
	SUBCASE("an offer no company accepted")
	{
		REQUIRE(Promised(hosted, kBea, 3, 1'000, 1, true) == Result::Succeeded);
		Manifest::Host::ForwardTo(hosted.world, kDue + 1);
		CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyB") == 25'000);
	}
	SUBCASE("an offer withdrawn")
	{
		REQUIRE(Promised(hosted, kBea, 3, 1'000, 1, true) == Result::Succeeded);
		CHECK(
		    Ran(hosted, kAda, kWithdrawForward, WithdrawForward{"Forward1"}) == Result::NotAuthorised);
		REQUIRE(Ran(hosted, kBea, kWithdrawForward, WithdrawForward{"Forward1"}) == Result::Succeeded);
		CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyB") == 25'000);
	}
	CHECK(hosted.Credits() == credits);
	CHECK_FALSE(ForwardBy(hosted, "Forward1"));
	CHECK(hosted.identities.Find(Kind::BondAccount, "Forward1") == entt::null);
}


TEST_CASE(
    "Each tier of a station's warehousing adds the consignment caps again, for all that they bound")
{
	Hosted hosted{false, Capped()};
	Unfunded(hosted);
	hosted.Give("CompanyA", 9);
	hosted.Give("CompanyB", 9);
	const auto fit = [&](std::string_view venueId, int tier)
	{
		hosted.world.Registry().emplace_or_replace<World::Systems>(
		    hosted.identities.Require(Kind::Market, venueId),
		    std::vector<World::Fitting>{{"SkillYardOutfitting", 1}, {"SkillYardWarehousing", tier}});
	};

	// Three totes a company and five in all; another station's warehousing adds nothing here.
	fit("VenueBreidablik", 3);
	CHECK(Listed(hosted, kAda, 4, Credits(100)) == Result::CapacityExceeded);
	CHECK(Promised(hosted, kBea, 4, 1'000, 1, true) == Result::InvalidQuantity);

	// One tier: six a company, ten in all.
	fit(kPhestos, 1);
	CHECK(Promised(hosted, kBea, 7, 1'000, 1, true) == Result::InvalidQuantity);
	CHECK(Promised(hosted, kBea, 6, 1'000, 1, true) == Result::Succeeded);
	CHECK(Listed(hosted, kAda, 7, Credits(100)) == Result::CapacityExceeded);
	REQUIRE(Listed(hosted, kAda, 6, Credits(100)) == Result::Succeeded);
	CHECK(Issued(hosted, kBea, 5) == Result::CapacityExceeded);
	REQUIRE(Issued(hosted, kBea, 3) == Result::Succeeded);

	// Bea's receipt, bought, would pass Ada's six; a second tier's nine take it.
	const std::string bea = HeldWarrant(hosted, "CompanyB")->first;
	REQUIRE(Ran(hosted, kBea, kOfferWarrant, OfferWarrant{bea, 100}) == Result::Succeeded);
	CHECK(Ran(hosted, kAda, kBuyWarrant, BuyWarrant{bea, 3, 100}) == Result::CapacityExceeded);
	fit(kPhestos, 2);
	CHECK(Ran(hosted, kAda, kBuyWarrant, BuyWarrant{bea, 3, 100}) == Result::Succeeded);
}


TEST_CASE("A forward contract is refused past its bounds, and writes nothing")
{
	Hosted hosted;
	Unfunded(hosted);
	const Manifest::Content::MarketTuning &tuning = Trading().tuning.market;
	const Business before = hosted.Now();
	CHECK(Promised(hosted, kBea, 0, 1'000, 1, true) == Result::InvalidQuantity);
	CHECK(
	    Promised(hosted, kBea, tuning.consignmentCompanyTotes + 1, 1'000, 1, true) ==
	    Result::InvalidQuantity);
	CHECK(Promised(hosted, kBea, 1, 1'000, 0, true) == Result::InvalidQuantity);
	CHECK(
	    Promised(hosted, kBea, 1, 1'000, tuning.forwardMostDays + 1, true) == Result::InvalidQuantity);
	CHECK(Promised(hosted, kBea, 1, 0, 1, true) == Result::InvalidPrice);
	CHECK(
	    Promised(hosted, kBea, 1, std::numeric_limits<std::int64_t>::max(), 1, true) ==
	    Result::InvalidPrice);
	CHECK(Promised(hosted, kBea, 1, 125'001, 1, true) == Result::InsufficientFunds);
	CHECK(
	    Ran(hosted, kBea, kOfferForward,
	        OfferForward{std::string{kPhestos}, "ItemNowhere", 1, 1'000, 1, true}) ==
	    Result::UnknownTarget);
	CHECK(hosted.Now() == before);

	// A company is a side of so many, whoever wrote them.
	const std::uint32_t most = Trading().tuning.procurement.maxOpenTenders;
	for (std::uint32_t each = 0; each < most; ++each)
		REQUIRE(Promised(hosted, kBea, 1, 1, 1, true) == Result::Succeeded);
	CHECK(Promised(hosted, kBea, 1, 1, 1, false) == Result::LimitReached);
	REQUIRE(Promised(hosted, kAda, 1, 1, 1, false) == Result::Succeeded);
	CHECK(
	    Ran(hosted, kBea, kAcceptForward,
	        AcceptForward{std::format("Forward{}", most + 1), 1, 1, kDue}) == Result::LimitReached);
}


TEST_CASE("A save keeps a forward contract, and refuses one whose margins are not held")
{
	Hosted hosted;
	Unfunded(hosted);
	REQUIRE(Promised(hosted, kBea, 3, 1'000, 1, true) == Result::Succeeded);
	REQUIRE(
	    Ran(hosted, kAda, kAcceptForward, AcceptForward{"Forward1", 3, 1'000, kDue}) ==
	    Result::Succeeded);
	Hosted loaded;
	Unfunded(loaded);
	loaded.world.Load(hosted.world.Save());
	REQUIRE(ForwardBy(loaded, "Forward1"));
	CHECK(*ForwardBy(loaded, "Forward1") == *ForwardBy(hosted, "Forward1"));
	const auto broken = [&](std::string_view why)
	{
		CHECK_THROWS_WITH_AS(
		    loaded.world.Load(hosted.world.Save()), doctest::Contains(std::string{why}.c_str()),
		    Jettison::Serialise::FormatError);
	};
	entt::registry &registry = hosted.world.Registry();
	auto &margins =
	    registry.get<World::Account>(hosted.identities.Find(Kind::BondAccount, "Forward1")).balance;
	margins = 399;
	broken("holds other than its margins");
	margins = 400;
	auto &forward = registry.get<World::Forward>(hosted.identities.Find(Kind::Forward, "Forward1"));
	forward.buyerId = "CompanyZ";
	broken("is between companies");
	forward.buyerId = forward.sellerId;
	broken("names neither side or one company as both");
	forward.buyerId = "CompanyA";

	// Loaded, it goes on to the same default.
	Manifest::Host::ForwardTo(hosted.world, kDue + 1);
	Manifest::Host::ForwardTo(loaded.world, kDue + 1);
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
	CHECK(loaded.Balance(Kind::CompanyAccount, "CompanyA") == 25'000 + 200);
}


namespace
{
const World::Auction *AuctionBy(const Hosted &hosted, const std::string &id)
{
	const entt::entity entity = hosted.identities.Find(Kind::Auction, id);
	return entity == entt::null ? nullptr : &hosted.world.Registry().get<const World::Auction>(entity);
}


// Bea's receipt for three totes, seized as the first day ends for a fee she is a credit short of:
// Auction1, closing as the fourth does.
void Seized(Hosted &hosted)
{
	Unfunded(hosted);
	hosted.Give("CompanyB", 3);
	REQUIRE(Issued(hosted, kBea, 3) == Result::Succeeded);
	SetBalance(hosted, "CompanyB", 3 * kStorageFee - 1);
	Manifest::Host::ForwardTo(hosted.world, kDay);
	REQUIRE(AuctionBy(hosted, "Auction1"));
}


constexpr std::uint64_t kClosed = 4 * kDay;
} // namespace


TEST_CASE("Goods seized for storage are auctioned, the bid paying the fee and their owner the rest")
{
	Hosted hosted;
	Seized(hosted);
	const std::int64_t credits = hosted.Credits();
	const std::string id = "Auction1";
	const std::int64_t least = AuctionBy(hosted, id)->least;

	// Half the base price of three totes, each 18.75 units, rounded up.
	const auto price =
	    Manifest::Core::Decimal::TryParse(Manifest::Content::FindItem(Trading(), kFurs)->basePrice);
	REQUIRE(price);
	CHECK(least == (*Cost(price->Raw(), 3 * 18.75, true) + 1) / 2);
	CHECK(
	    *AuctionBy(hosted, id) == World::Auction{
	                                  "CompanyB", "", "VenueKaupangr", "ItemFurs", 3, 3 * kStorageFee,
	                                  "", 0, least, kClosed - 1});

	// Refused under the least, past an account, or for one the world does not have.
	const auto bids = [&](const Actor &actor, std::int64_t bid)
	{ return Ran(hosted, actor, kBidAuction, BidAuction{id, bid}); };
	CHECK(bids(kAda, least - 1) == Result::InvalidPrice);
	CHECK(bids(kAda, 25'001) == Result::InsufficientFunds);
	CHECK(bids(kAda, Manifest::Core::kMaxCredits) == Result::InvalidPrice);
	CHECK(Ran(hosted, kAda, kBidAuction, BidAuction{"Auction9", least}) == Result::UnknownTarget);

	// A bid is held, the next a twentieth more at least, and one passed returned: the debtor may bid.
	REQUIRE(bids(kAda, least) == Result::Succeeded);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyA") == 25'000 - least);
	CHECK(hosted.Balance(Kind::BondAccount, id) == least);
	const std::int64_t next = AuctionBy(hosted, id)->least;
	CHECK(next == least + (least + 19) / 20);
	SetBalance(hosted, "CompanyB", 10'000);
	CHECK(bids(kBea, next - 1) == Result::InvalidPrice);
	REQUIRE(bids(kBea, next) == Result::Succeeded);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyA") == 25'000);
	const std::int64_t won = AuctionBy(hosted, id)->least;
	REQUIRE(bids(kAda, won) == Result::Succeeded);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyB") == 10'000);
	CHECK(hosted.Credits() == credits + 10'000 - (3 * kStorageFee - 1));

	// Closed: the venue its fee, Bea the rest, Ada the receipt.
	Manifest::Host::ForwardTo(hosted.world, kClosed - 1);
	CHECK(AuctionBy(hosted, id));
	(void)hosted.world.Events().Take();
	Manifest::Host::ForwardTo(hosted.world, kClosed);
	CHECK_FALSE(AuctionBy(hosted, id));
	CHECK(hosted.identities.Find(Kind::BondAccount, id) == entt::null);
	CHECK(hosted.Balance(Kind::VenueAccount, kPhestos) == 3 * kStorageFee);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyB") == 10'000 + won - 3 * kStorageFee);
	CHECK(
	    HeldWarrant(hosted, "CompanyA")->second ==
	    World::Warrant{"CompanyA", "VenueKaupangr", "ItemFurs", 3, 0});
	CHECK(hosted.Credits() == credits + 10'000 - (3 * kStorageFee - 1));
	const std::vector<World::Activity> settled = Activities(hosted, "auction");
	REQUIRE(settled.size() == 1);
	CHECK(settled.front().companyId == "CompanyB");
	CHECK(settled.front().credits == won);
}


TEST_CASE("Goods nobody bids for go back to their owner by receipt, nothing paid")
{
	Hosted hosted;
	Seized(hosted);
	Manifest::Host::ForwardTo(hosted.world, kClosed);
	CHECK_FALSE(AuctionBy(hosted, "Auction1"));
	CHECK(hosted.Balance(Kind::VenueAccount, kPhestos) == 0);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyB") == 3 * kStorageFee - 1);
	CHECK(
	    HeldWarrant(hosted, "CompanyB")->second ==
	    World::Warrant{"CompanyB", "VenueKaupangr", "ItemFurs", 3, 0});

	// Unpaid for again, they are seized again.
	Manifest::Host::ForwardTo(hosted.world, kClosed + kDay);
	CHECK(AuctionBy(hosted, "Auction2"));
	CHECK_FALSE(HeldWarrant(hosted, "CompanyB"));
}


TEST_CASE("A save keeps an auction, and refuses one whose bid is not held")
{
	Hosted hosted;
	Seized(hosted);
	const std::int64_t bid = AuctionBy(hosted, "Auction1")->least;
	REQUIRE(Ran(hosted, kAda, kBidAuction, BidAuction{"Auction1", bid}) == Result::Succeeded);
	Hosted loaded;
	Unfunded(loaded);
	loaded.world.Load(hosted.world.Save());
	REQUIRE(AuctionBy(loaded, "Auction1"));
	CHECK(*AuctionBy(loaded, "Auction1") == *AuctionBy(hosted, "Auction1"));
	const auto broken = [&](std::string_view why)
	{
		CHECK_THROWS_WITH_AS(
		    loaded.world.Load(hosted.world.Save()), doctest::Contains(std::string{why}.c_str()),
		    Jettison::Serialise::FormatError);
	};
	entt::registry &registry = hosted.world.Registry();
	auto &held =
	    registry.get<World::Account>(hosted.identities.Find(Kind::BondAccount, "Auction1")).balance;
	held = bid - 1;
	broken("holds other than its leading bid");
	held = bid;
	auto &auction = registry.get<World::Auction>(hosted.identities.Find(Kind::Auction, "Auction1"));
	auction.bidderId = "CompanyZ";
	broken("names a company");
	auction.bidderId.clear();
	broken("a bid with no bidder");
	auction.bidderId = "CompanyA";

	// Loaded, it closes the same.
	Manifest::Host::ForwardTo(hosted.world, kClosed);
	Manifest::Host::ForwardTo(loaded.world, kClosed);
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
	CHECK(HeldWarrant(loaded, "CompanyA"));
}


namespace
{
const World::Loan *LoanBy(const Hosted &hosted, const std::string &id)
{
	const entt::entity entity = hosted.identities.Find(Kind::Loan, id);
	return entity == entt::null ? nullptr : &hosted.world.Registry().get<const World::Loan>(entity);
}


// Bea's request for a loan against her first receipt.
Result Asked(Hosted &hosted, std::int64_t principal, int rateBps, std::uint32_t days)
{
	return Ran(hosted, kBea, kAskLoan, AskLoan{"Warrant1", principal, rateBps, days});
}


// The loan as Ada lends it on the first day: 10,000 for a day at 35% a year, 9 credits of interest.
void Lent(Hosted &hosted)
{
	Unfunded(hosted);
	hosted.Give("CompanyB", 3);
	REQUIRE(Issued(hosted, kBea, 3) == Result::Succeeded);
	REQUIRE(Asked(hosted, 10'000, 3'500, 1) == Result::Succeeded);
	REQUIRE(Ran(hosted, kAda, kGrantLoan, GrantLoan{"Loan1", 10'000, 9, 1}) == Result::Succeeded);
}
} // namespace


TEST_CASE("A loan against a receipt is lent as asked and repaid with its interest, the goods freed")
{
	Hosted hosted;
	Unfunded(hosted);
	hosted.Give("CompanyB", 3);
	const std::int64_t credits = hosted.Credits();
	REQUIRE(Issued(hosted, kBea, 3) == Result::Succeeded);

	// Refused past its bounds, the rate's the usury limit.
	const Manifest::Content::ContentSet &content = Trading();
	const int most = content.tuning.charges.maxArrearsRateBps;
	CHECK(Asked(hosted, 10'000, most + 1, 1) == Result::RateTooHigh);
	CHECK(Asked(hosted, 10'000, -1, 1) == Result::InvalidQuantity);
	CHECK(Asked(hosted, 10'000, most, 0) == Result::InvalidQuantity);
	CHECK(
	    Asked(hosted, 10'000, most, content.tuning.market.loanMostDays + 1) == Result::InvalidQuantity);
	CHECK(Asked(hosted, 0, most, 1) == Result::InvalidPrice);
	CHECK(Asked(hosted, Manifest::Core::kMaxCredits, most, 1) == Result::InvalidPrice);
	CHECK(Ran(hosted, kAda, kAskLoan, AskLoan{"Warrant1", 10'000, most, 1}) == Result::NotAuthorised);
	CHECK(Ran(hosted, kBea, kAskLoan, AskLoan{"Warrant9", 10'000, most, 1}) == Result::UnknownTarget);

	// Asked for, withdrawn and asked again; pledged, the receipt is neither offered, collected nor
	// pledged twice.
	REQUIRE(Asked(hosted, 10'000, 3'500, 1) == Result::Succeeded);
	CHECK(*LoanBy(hosted, "Loan1") == World::Loan{"CompanyB", "", "Warrant1", 10'000, 9, 1, 0});
	CHECK(Asked(hosted, 10'000, 3'500, 1) == Result::Closed);
	CHECK(Ran(hosted, kBea, kOfferWarrant, OfferWarrant{"Warrant1", 600}) == Result::Closed);
	CHECK(Ran(hosted, kBea, kCollectWarrant, CollectWarrant{"Warrant1", 1}) == Result::Closed);
	CHECK(Ran(hosted, kAda, kEndLoan, EndLoan{"Loan1"}) == Result::NotAuthorised);
	REQUIRE(Ran(hosted, kBea, kEndLoan, EndLoan{"Loan1"}) == Result::Succeeded);
	CHECK_FALSE(LoanBy(hosted, "Loan1"));
	REQUIRE(Asked(hosted, 10'000, 3'500, 1) == Result::Succeeded);

	// Lent as it stands, by another company, once.
	const auto lent = [&](const Actor &actor, const GrantLoan &grant)
	{ return Ran(hosted, actor, kGrantLoan, grant); };
	CHECK(lent(kBea, {"Loan2", 10'000, 9, 1}) == Result::NotAuthorised);
	CHECK(lent(kAda, {"Loan2", 9'000, 9, 1}) == Result::InvalidPrice);
	CHECK(lent(kAda, {"Loan2", 10'000, 10, 1}) == Result::InvalidPrice);
	CHECK(lent(kAda, {"Loan2", 10'000, 9, 2}) == Result::InvalidPrice);
	CHECK(lent(kAda, {"Loan1", 10'000, 9, 1}) == Result::UnknownTarget);
	REQUIRE(lent(kAda, {"Loan2", 10'000, 9, 1}) == Result::Succeeded);
	CHECK(lent(kAda, {"Loan2", 10'000, 9, 1}) == Result::Closed);
	CHECK(LoanBy(hosted, "Loan2")->dueStep == kDue);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyA") == 15'000);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyB") == 35'000);

	// Repaid only whole; the receipt is Bea's own again.
	SetBalance(hosted, "CompanyB", 10'008);
	CHECK(Ran(hosted, kBea, kEndLoan, EndLoan{"Loan2"}) == Result::InsufficientFunds);
	SetBalance(hosted, "CompanyB", 35'000);
	REQUIRE(Ran(hosted, kBea, kEndLoan, EndLoan{"Loan2"}) == Result::Succeeded);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyA") == 25'009);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyB") == 24'991);
	CHECK(hosted.Credits() == credits);
	CHECK_FALSE(LoanBy(hosted, "Loan2"));
	CHECK(
	    hosted.world.Registry()
	        .get<World::SocialScore>(hosted.identities.Find(Kind::Company, "CompanyB"))
	        .marks ==
	    std::vector<World::Mark>{
	        {World::Conduct::LoanRepaid, 10, hosted.world.Clock().Step() - 1, "CompanyA"}});
	CHECK(
	    HeldWarrant(hosted, "CompanyB")->second ==
	    World::Warrant{"CompanyB", "VenueKaupangr", "ItemFurs", 3, 0});
}


TEST_CASE("A loan not repaid is taken from its borrower's account, or its goods pass to the lender")
{
	Hosted hosted;
	Lent(hosted);
	SUBCASE("the account holds the debt on the due step")
	{
		Manifest::Host::ForwardTo(hosted.world, kDue + 1);
		CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyA") == 25'009);
		CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyB") == 24'991 - 2 * 3 * kStorageFee);
		CHECK(HeldWarrant(hosted, "CompanyB"));
	}
	SUBCASE("the account is a credit short once its storage is paid")
	{
		SetBalance(hosted, "CompanyB", 10'008 + 2 * 3 * kStorageFee);
		Manifest::Host::ForwardTo(hosted.world, kDue);
		CHECK(LoanBy(hosted, "Loan1"));
		(void)hosted.world.Events().Take();
		Manifest::Host::ForwardTo(hosted.world, kDue + 1);
		CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyA") == 15'000);
		CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyB") == 10'008);
		CHECK_FALSE(HeldWarrant(hosted, "CompanyB"));
		CHECK(
		    HeldWarrant(hosted, "CompanyA")->second ==
		    World::Warrant{"CompanyA", "VenueKaupangr", "ItemFurs", 3, 0});
		CHECK(Activities(hosted, "loan-default").size() == 2);
		CHECK(
		    hosted.world.Registry()
		        .get<World::SocialScore>(hosted.identities.Find(Kind::Company, "CompanyB"))
		        .marks ==
		    std::vector<World::Mark>{{World::Conduct::LoanDefaulted, -50, kDue, "CompanyA"}});
	}
	SUBCASE("its storage goes unpaid before it is due")
	{
		SetBalance(hosted, "CompanyB", 3 * kStorageFee - 1);
		Manifest::Host::ForwardTo(hosted.world, kDay);
		CHECK(HeldWarrant(hosted, "CompanyA"));
		CHECK(hosted.identities.Find(Kind::Auction, "Auction1") == entt::null);
	}
	CHECK_FALSE(LoanBy(hosted, "Loan1"));
}


TEST_CASE("A receipt pledged for a loan nobody lent goes to auction when its storage goes unpaid")
{
	Hosted hosted;
	Unfunded(hosted);
	hosted.Give("CompanyB", 3);
	REQUIRE(Issued(hosted, kBea, 3) == Result::Succeeded);
	REQUIRE(Asked(hosted, 10'000, 3'500, 1) == Result::Succeeded);
	SetBalance(hosted, "CompanyB", 0);
	Manifest::Host::ForwardTo(hosted.world, kDay);
	CHECK_FALSE(LoanBy(hosted, "Loan1"));
	CHECK(AuctionBy(hosted, "Auction1"));
}


TEST_CASE("A save keeps a loan, and refuses one whose receipt is not pledged for it")
{
	Hosted hosted;
	Lent(hosted);
	Hosted loaded;
	Unfunded(loaded);
	loaded.world.Load(hosted.world.Save());
	REQUIRE(LoanBy(loaded, "Loan1"));
	CHECK(*LoanBy(loaded, "Loan1") == *LoanBy(hosted, "Loan1"));
	const auto broken = [&](std::string_view why)
	{
		CHECK_THROWS_WITH_AS(
		    loaded.world.Load(hosted.world.Save()), doctest::Contains(std::string{why}.c_str()),
		    Jettison::Serialise::FormatError);
	};
	entt::registry &registry = hosted.world.Registry();
	auto &warrant = registry.get<World::Warrant>(hosted.identities.Find(Kind::Warrant, "Warrant1"));
	warrant.loanId = "Loan9";
	broken("is not pledged as its loan has it");
	warrant.loanId.clear();
	broken("against no receipt its borrower pledged");
	warrant.loanId = "Loan1";
	auto &loan = registry.get<World::Loan>(hosted.identities.Find(Kind::Loan, "Loan1"));
	loan.lenderId = "CompanyB";
	broken("its borrower as its lender");
	loan.lenderId = "CompanyA";

	// Loaded, it is repaid the same.
	Manifest::Host::ForwardTo(hosted.world, kDue + 1);
	Manifest::Host::ForwardTo(loaded.world, kDue + 1);
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
	CHECK_FALSE(LoanBy(loaded, "Loan1"));
}


TEST_CASE("A refused order writes nothing a trade would")
{
	Hosted hosted;
	hosted.Give("CompanyA", 5);
	hosted.Give("CompanyB", 5);
	REQUIRE(hosted.Place(kBea, Side::Sell, 1, Credits(100)) == Result::Succeeded);
	const Business before = hosted.Now();
	const std::int64_t huge = std::numeric_limits<std::int64_t>::max();
	const struct
	{
		Side side;
		std::uint64_t totes;
		std::int64_t limit;
		std::string_view item;
		std::string_view venue;
		Result expected;
	} refused[]{
	    {Side::Buy, 1, Credits(100), "ItemBronze", kPhestos, Result::UnknownTarget},
	    // The scenario's tin, which Phestos's market does not list, so its reports could never show it.
	    {Side::Buy, 1, Credits(100), "ItemTin", kPhestos, Result::UnknownTarget},
	    {Side::Buy, 1, Credits(100), kFurs, "VenueNowhere", Result::UnknownTarget},
	    {Side::Buy, 0, Credits(100), kFurs, kPhestos, Result::InvalidQuantity},
	    {Side::Buy, Manifest::Core::kMaxWarehouseTotes + 1, Credits(100), kFurs, kPhestos,
	     Result::InvalidQuantity},
	    {Side::Buy, 1, 0, kFurs, kPhestos, Result::InvalidPrice},
	    {Side::Sell, 1, -1, kFurs, kPhestos, Result::InvalidPrice},
	    {Side::Buy, 100'000, huge, kFurs, kPhestos, Result::InvalidPrice},
	    {Side::Buy, 14, Credits(100), kFurs, kPhestos, Result::InsufficientFunds},
	    {Side::Sell, 6, Credits(100), kFurs, kPhestos, Result::InsufficientStock},
	};
	for (const auto &[side, totes, limit, item, venue, expected] : refused)
	{
		CAPTURE(totes);
		CAPTURE(limit);
		CHECK(hosted.Place(kAda, side, totes, limit, item, venue) == expected);
		CHECK(hosted.Now() == before);
	}
	const Actor nobody{ActorKind::Principal, "Nobody"};
	hosted.world.Registry().emplace<World::Principal>(
	    hosted.identities.Create(hosted.world.Registry(), Kind::Principal, "Nobody"), "Nobody");
	CHECK(hosted.Place(nobody, Side::Buy, 1, Credits(100)) == Result::NotAuthorised);
	CHECK(hosted.Now() == before);
}


TEST_CASE("Two buys in one step compete for one account's funds, in admission order")
{
	Hosted hosted;

	// 13 totes at 100 are 24,479 with fees, of Ada's 25,000.
	const Manifest::Trade::Place thirteen{
	    std::string{kPhestos}, std::string{kFurs}, Side::Buy, 13, Credits(100)};
	REQUIRE(hosted.Admit(kAda, kPlace, thirteen).status == Receipt::Status::Queued);
	REQUIRE(hosted.Admit(kAda, kPlace, thirteen).status == Receipt::Status::Queued);
	hosted.world.Step();
	CHECK(hosted.Outcome(kAda, 1) == Result::Succeeded);
	CHECK(hosted.Outcome(kAda, 2) == Result::InsufficientFunds);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyA") == 25'000 - 24'479);
}


TEST_CASE("A side of the book holds 64 resting orders; one past them that would rest is BookFull")
{
	Hosted hosted;
	hosted.Give("CompanyB", 100);
	hosted.Rest(kBea, Side::Sell, kMaxRestingOrders, Credits(200));
	const Business full = hosted.Now();
	CHECK(full.orders.size() == kMaxRestingOrders);
	CHECK(hosted.Place(kBea, Side::Sell, 1, Credits(200)) == Result::BookFull);
	CHECK(hosted.Now() == full);

	// One that fills whole rests nothing, so the full side does not refuse it; nor does the other.
	CHECK(hosted.Place(kAda, Side::Buy, 1, Credits(200)) == Result::Succeeded);
	CHECK(hosted.Place(kAda, Side::Buy, 1, Credits(100)) == Result::Succeeded);
}


TEST_CASE("One pass settles at most 64 fills, the remainder resting")
{
	Hosted hosted;
	hosted.Give("CompanyB", 70);
	hosted.world.Registry()
	    .get<World::Account>(hosted.identities.Find(Kind::CompanyAccount, "CompanyA"))
	    .balance = 1'000'000;
	hosted.Rest(kBea, Side::Sell, kMaxRestingOrders, Credits(100));
	REQUIRE(hosted.Place(kAda, Side::Buy, 65, Credits(100)) == Result::Succeeded);
	CHECK(hosted.Held(Kind::Company, "CompanyA").available == 64);
	CHECK(hosted.Placed("CompanyA", 1)->second.remaining == 1);
}


TEST_CASE("Each broker posts a ladder about its stock and requotes each turn, its orders not piling up")
{
	Hosted hosted{true};

	// Phestos makes furs and Briseis wants them: Phestos's native price, 58.931104, its target the 21
	// totes it is seeded with, in rungs of 3, each priced at its middle on 58.931104 x 4 x 21 / (21 +
	// 3h), the asks 5% over it rounded up and the bids 5% under rounded down.
	const Business start = hosted.Now();
	std::map<std::tuple<std::string, std::string, Side>, std::vector<World::Order>> ladders;
	for (const auto &[id, order] : start.orders)
	{
		CHECK(order.ownerKind == Kind::Broker);
		ladders[{order.venueId, order.itemId, order.side}].push_back(order);
	}
	for (const auto &[key, ladder] : ladders)
		CHECK(ladder.size() <= kLevels);
	const auto limits = [&](Side side)
	{
		std::vector<std::pair<std::uint64_t, std::int64_t>> rungs;
		for (const World::Order &order : ladders[{std::string{kPhestos}, std::string{kFurs}, side}])
			rungs.emplace_back(order.totes, order.limit);
		std::ranges::sort(
		    rungs, {},
		    [&](const auto &rung) { return side == Side::Sell ? rung.second : -rung.second; });
		return rungs;
	};

	// Four rungs of the 21 totes it holds, climbing as they sell it down: the first at 19.5 totes,
	// 65.380169.
	CHECK(
	    limits(Side::Sell) == std::vector<std::pair<std::uint64_t, std::int64_t>>{
	                              {3, 65'380'169}, {3, 73'726'573}, {3, 84'515'828}, {3, 99'004'255}});

	// Four rungs of bids, falling as they buy it up: the first at 22.5 totes, 53.137876.
	CHECK(
	    limits(Side::Buy) == std::vector<std::pair<std::uint64_t, std::int64_t>>{
	                             {3, 53'137'876}, {3, 48'232'842}, {3, 44'156'827}, {3, 40'716'035}});
	CHECK(hosted.Held(Kind::Broker, kPhestos).reserved == 12);

	// Ada lifts six totes, walking two rungs: 18.75 furs a tote, 3,678 and 4,147 credits, 15 and 17 in
	// fees.
	REQUIRE(hosted.Place(kAda, Side::Buy, 6, Credits(80)) == Result::Succeeded);
	CHECK(hosted.Held(Kind::Company, "CompanyA").available == 6);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyA") == 25'000 - 3'678 - 15 - 4'147 - 17);

	// The turn's last step is 59: then each broker posts afresh the ladders its stock has moved,
	// Phestos's furs alone, four rungs a side from 15 totes, and keeps the rest as they were.
	while (hosted.world.Clock().Step() < 59)
		hosted.world.Step();
	const Business before = hosted.Now();
	hosted.world.Step();
	const Business after = hosted.Now();
	std::size_t furs = 0;
	for (const auto &[id, order] : after.orders)
	{
		const bool moved = order.venueId == kPhestos && order.itemId == kFurs;
		furs += moved ? 1 : 0;
		CHECK(before.orders.contains(id) != moved);
	}
	CHECK(furs == 2 * kLevels);
	CHECK(after.orders.size() == before.orders.size() + 2);
	CHECK(hosted.Held(Kind::Broker, kPhestos).reserved == 12);

	// Selling them back walks its bids from 16.5 totes, 66.704994 and 59.153485: 3,752 and 3,327
	// credits, 16 and 14 in fees. The round trip meets the same middles of the curve, and loses the
	// spread.
	REQUIRE(hosted.Place(kAda, Side::Sell, 6, 1) == Result::Succeeded);
	CHECK(hosted.Held(Kind::Company, "CompanyA").available == 0);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyA") == 24'192);
}


TEST_CASE("The dearest ask is under 52 times its good's base price, and 27.3 at the shipped spread")
{
	// Furs at the dearest base price content accepts, the largest price over 52, wanted at Phestos
	// alone and made nowhere: the market's scarcity cap, 5, and Phestos's want, 1.3, make Phestos's
	// native price 6.5 times the base. Its broker holds 1 tote of a target of 10,000, so its one ask is
	// on the curve at half a tote, 4 x 10,000 / (10,000 + 1.5) times the native price, then half the
	// spread over it.
	const auto dearest = [](int spreadBps)
	{
		Manifest::Content::ContentSet content = Trading();
		const auto furs =
		    std::ranges::find(content.gameMode.items, kFurs, &Manifest::Core::ItemNode::itemId);
		REQUIRE(furs != content.gameMode.items.end());
		furs->basePrice = "177372539170.28415";
		CHECK(Manifest::Core::BasePrice(furs->basePrice));
		CHECK_FALSE(Manifest::Core::BasePrice("177372539170.284151"));
		for (Manifest::Content::VenueDefinition &venue : content.scenarios.at(content.scenario).venues)
			for (Manifest::Content::MarketEntry &entry : venue.market)
				if (entry.itemId == kFurs)
				{
					entry.production = 0.0;
					entry.demand = venue.venueId == kPhestos ? 1.0 : 0.0;
					entry.stock = venue.venueId == kPhestos ? 10'000 : entry.stock;
				}
		content.tuning.brokers.spreadBps = spreadBps;
		Hosted hosted{false, content};
		for (World::Holding &holding :
		     hosted.world.Registry()
		         .get<World::Stock>(hosted.identities.Find(Kind::Broker, std::string{kPhestos}))
		         .holdings)
			if (holding.venueId == kPhestos && holding.itemId == kFurs)
				holding.available = 1;
		Quote(hosted.world, hosted.identities, content);
		std::vector<World::Order> asks;
		for (const auto &[id, order] : hosted.Now().orders)
			if (order.venueId == kPhestos && order.itemId == kFurs && order.side == Side::Sell)
				asks.push_back(order);
		REQUIRE(asks.size() == 1);
		CHECK(asks[0].totes == 1);
		return asks[0].limit;
	};

	// The widest spread content accepts, 19,999 basis points: 5 x 1.3 x 3.9994 x 1.99995, 51.991 times
	// the base, within 0.02% of the largest price a Decimal holds and not capped to it.
	const std::int64_t widest = dearest(19'999);
	CHECK(widest == 9'221'758'188'825'532'145);
	CHECK(widest < std::numeric_limits<std::int64_t>::max());

	// The shipped spread, 1,000: 5 x 1.3 x 3.9994 x 1.05, 27.296 times the base.
	CHECK(dearest(1'000) == 4'841'544'087'735'597'766);
}


TEST_CASE("The step runs the expiry sweep, the economy, then the brokers, ahead of the movement")
{
	Hosted hosted;
	std::vector<std::string> order =
	    hosted.world.Scheduler().Order(Jettison::Ecs::TickPhase::Simulation);
	REQUIRE(order.size() > 3);
	order.resize(4);
	CHECK(
	    order == std::vector<std::string>{
	                 std::string{kExpiry}, std::string{kEconomy}, std::string{kBrokers}, "spatial"});
}


TEST_CASE("An order life or a turn that is not whole steps refuses to start")
{
	const Manifest::Content::ContentSet &content = Trading();
	RegisterTypes();
	SimWorld world{0.7, 0};
	World::Identities &identities = World::RegisterWorld(world);
	Manifest::Command::Requests &requests = Manifest::Command::RegisterRequests(world, identities);
	CHECK_THROWS_WITH_AS(
	    Register(world, requests, identities, content), doctest::Contains("orderLifeSeconds"),
	    std::invalid_argument);
	Manifest::Content::MarketTuning market = content.tuning.market;
	market.orderLifeSeconds = 0.0;
	CHECK_THROWS_WITH_AS(
	    World::MarketStepsOf(world.FixedStep(), market), doctest::Contains("salesWindowSeconds"),
	    std::invalid_argument);
}


TEST_CASE("A far report delay that is not a whole number of report delays refuses to start")
{
	Manifest::Content::ContentSet content = Trading();
	content.tuning.market.farReportDelaySeconds = 1500.0;
	CHECK_THROWS_WITH_AS(
	    Hosted(false, content),
	    "market.farReportDelaySeconds, 1500, is not a whole number of market.reportDelaySeconds, 600",
	    std::invalid_argument);

	// Reports twice as often make it one.
	content.tuning.market.reportDelaySeconds = 300.0;
	CHECK_NOTHROW(Hosted(false, content));
}


TEST_CASE(
    "A whole fill near the ledger's limit costs no more than its escrow, and a buy short of escrow "
    "does not load")
{
	// Priced through a double, a whole fill of these totes cost more than their escrow and was refused;
	// exact, it is at most the totes' reservations, each a tote's cost rounded up.
	constexpr std::int64_t kLimit = 8'701'630'661'466'666'692;
	constexpr std::uint64_t kTotes = 33'072;
	Hosted hosted;
	hosted.Give("CompanyB", kTotes);
	hosted.world.Registry()
	    .get<World::Account>(hosted.identities.Find(Kind::CompanyAccount, "CompanyA"))
	    .balance = std::numeric_limits<std::int64_t>::max();
	REQUIRE(hosted.Place(kBea, Side::Sell, kTotes, kLimit) == Result::Succeeded);
	CHECK(hosted.Place(kAda, Side::Buy, kTotes, kLimit) == Result::Succeeded);
	CHECK(hosted.Held(Kind::Company, "CompanyA").available == kTotes);
	CHECK_FALSE(hosted.Placed("CompanyA", 1));

	Hosted resting;
	REQUIRE(resting.Place(kAda, Side::Buy, 1, Credits(100)) == Result::Succeeded);
	const auto placed = resting.Placed("CompanyA", 1);
	REQUIRE(placed);
	resting.world.Registry()
	    .get<World::Order>(resting.identities.Find(Kind::Order, placed->first))
	    .escrow = 0;
	Hosted loaded;
	CHECK_THROWS_WITH_AS(
	    loaded.world.Load(resting.world.Save()), doctest::Contains("holds escrow it cannot"),
	    Jettison::Serialise::FormatError);
}


TEST_CASE("A save with an open order loads and carries on as the world it came from")
{
	Hosted hosted{true};
	hosted.Give("CompanyB", 3);
	REQUIRE(hosted.Place(kBea, Side::Sell, 3, Credits(500)) == Result::Succeeded);
	const std::vector<std::byte> save = hosted.world.Save();
	Hosted loaded;
	loaded.world.Load(save);
	CHECK(loaded.Now() == hosted.Now());
	REQUIRE(loaded.Place(kAda, Side::Buy, 1, Credits(500)) == Result::Succeeded);
	REQUIRE(hosted.Place(kAda, Side::Buy, 1, Credits(500)) == Result::Succeeded);
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());

	// A holding that reserves more than its sell orders do is refused.
	hosted.world.Registry()
	    .get<World::Stock>(hosted.identities.Find(Kind::Company, "CompanyB"))
	    .holdings[0]
	    .reserved += 1;
	CHECK_THROWS_WITH_AS(
	    loaded.world.Load(hosted.world.Save()), doctest::Contains("for sell orders of"),
	    Jettison::Serialise::FormatError);
	hosted.world.Registry()
	    .get<World::Stock>(hosted.identities.Find(Kind::Company, "CompanyB"))
	    .holdings[0]
	    .reserved -= 1;

	// So is an order of an owner the world does not hold.
	for (const auto [entity, order] : hosted.world.Registry().view<World::Order>().each())
		if (order.ownerId == "CompanyB")
			order.ownerId = "CompanyZ";
	CHECK_THROWS_WITH_AS(
	    loaded.world.Load(hosted.world.Save()), doctest::Contains("names an owner or venue"),
	    Jettison::Serialise::FormatError);
	CHECK(loaded.Now() != Business{});
}


// ─── Observation (W07) ───

namespace
{
const Actor kHost{ActorKind::Administrator, "Host"};
constexpr std::string_view kBriseis = "VenueBreidablik";


const Manifest::Content::VenueDefinition &Venue(std::string_view venueId)
{
	const Manifest::Content::ScenarioDefinition &scenario = Trading().scenarios.at(Trading().scenario);
	const auto venue =
	    std::ranges::find(scenario.venues, venueId, &Manifest::Content::VenueDefinition::venueId);
	REQUIRE(venue != scenario.venues.end());
	return *venue;
}


// A new player, provisioned by the host in a step of its own: Company<n>, its Ship<n> docked at
// Phestos.
void Provision(Hosted &hosted, const std::string &principal)
{
	REQUIRE(
	    hosted
	        .Admit(
	            kHost, Manifest::Company::kProvision,
	            Manifest::Company::Provision{principal, principal, principal, "Kestrel"})
	        .status == Receipt::Status::Queued);
	hosted.world.Step();
}


// Where a ship's journey would leave it: docked at the venue, or at none.
void Dock(Hosted &hosted, std::string_view ship, std::string_view venue)
{
	hosted.world.Registry()
	    .get<World::Ship>(hosted.identities.Find(Kind::Ship, std::string{ship}))
	    .dockedAt = venue;
}


// What the player knows of the venue's market now: live where a ship of theirs is docked.
World::Report ReportOf(const Hosted &hosted, std::string_view principal, std::string_view venue)
{
	const World::Markets markets = World::MarketsFor(
	    hosted.world.Registry(), hosted.identities, principal, hosted.world.Clock().Step());
	const World::Report *pReport = markets.Find(venue);
	REQUIRE(pReport != nullptr);
	return *pReport;
}


World::Reports &Published(Hosted &hosted)
{
	entt::registry &registry = hosted.world.Registry();
	return registry.get<World::Reports>(*registry.view<World::Reports>().begin());
}


World::Line LineOf(const World::Report &report, std::string_view item)
{
	const auto line = std::ranges::find(report.lines, item, &World::Line::itemId);
	REQUIRE(line != report.lines.end());
	return *line;
}


// The venue's report as the world holds it now, observed at the step.
World::Report Current(const Hosted &hosted, std::string_view venue, std::uint64_t observed)
{
	return Capture(
	    hosted.world.Registry(), hosted.identities, Venue(venue), observed,
	    World::MarketStepsOf(hosted.world.FixedStep(), Trading().tuning.market).windowSteps);
}
} // namespace


TEST_CASE(
    "A player sees the market they are docked at live, one in a ship's system ten minutes late, and "
    "any "
    "other half an hour")
{
	Hosted hosted{true};
	Provision(hosted, "Cai");
	const auto delay = static_cast<std::uint64_t>(
	    std::llround(Trading().tuning.market.reportDelaySeconds / hosted.world.FixedStep()));
	const auto far = static_cast<std::uint64_t>(
	    std::llround(Trading().tuning.market.farReportDelaySeconds / hosted.world.FixedStep()));
	REQUIRE(delay == 600);
	REQUIRE(far == 1800);

	// Cai's ship is in Briseis's system, and Ada's in none.
	hosted.world.Registry().emplace_or_replace<Jettison::Sim::InFrame>(
	    hosted.identities.Find(Kind::Ship, "Ship1"), Jettison::Sim::FrameId(Venue(kBriseis).systemId));
	CHECK(ReportOf(hosted, "Cai", kPhestos) == Current(hosted, kPhestos, hosted.world.Clock().Step()));
	CHECK(Published(hosted).reports.size() == Trading().scenarios.at(Trading().scenario).venues.size());
	const World::Report start = ReportOf(hosted, "Cai", kBriseis);
	CHECK(start.source == World::Source::Published);
	CHECK(start.observed == 0);

	// A trade at Briseis is in no report published before one taken after it, a delay late.
	REQUIRE(
	    hosted.Place(kAda, Side::Buy, 1, LineOf(start, "ItemSalt").Ask(), "ItemSalt", kBriseis) ==
	    Result::Succeeded);
	const std::uint64_t traded = hosted.world.Clock().Step() - 1;
	World::Report seen = start;
	while (seen.observed <= traded && hosted.world.Clock().Step() < 3 * delay)
	{
		CHECK(LineOf(seen, "ItemSalt").lastPrice == 0);
		hosted.world.Step();
		seen = ReportOf(hosted, "Cai", kBriseis);
	}
	CHECK(seen.observed + delay == hosted.world.Clock().Step());
	CHECK(LineOf(seen, "ItemSalt").lastStep == traded);
	CHECK(LineOf(seen, "ItemSalt").bought == 1);

	// Out of the system that report comes as late again as the far delay is longer.
	CHECK(ReportOf(hosted, kAda.id, kBriseis).observed < seen.observed);
	while (hosted.world.Clock().Step() < seen.observed + far)
	{
		CHECK(LineOf(ReportOf(hosted, kAda.id, kBriseis), "ItemSalt").lastPrice == 0);
		hosted.world.Step();
	}
	CHECK(ReportOf(hosted, kAda.id, kBriseis) == seen);

	// Docked there, it is live; and the market left is the published one again.
	Dock(hosted, "Ship1", kBriseis);
	CHECK(ReportOf(hosted, "Cai", kBriseis) == Current(hosted, kBriseis, hosted.world.Clock().Step()));
	CHECK(ReportOf(hosted, "Cai", kPhestos).source == World::Source::Published);

	// No one the world does not have knows any.
	CHECK(
	    World::MarketsFor(hosted.world.Registry(), hosted.identities, "Nobody", 0).pPublished ==
	    nullptr);
}


TEST_CASE(
    "A report reads one market's orders, and the same from a world just loaded, its book not yet "
    "listed")
{
	Hosted hosted;
	hosted.Give("CompanyB", 3);
	REQUIRE(hosted.Place(kBea, Side::Sell, 2, Credits(500)) == Result::Succeeded);
	REQUIRE(hosted.Place(kAda, Side::Buy, 1, Credits(1)) == Result::Succeeded);
	Hosted loaded;
	loaded.world.Load(hosted.world.Save());
	REQUIRE(loaded.world.Registry().ctx().find<World::Books>() == nullptr);
	const std::uint64_t step = hosted.world.Clock().Step();
	const World::Report report = Current(hosted, kPhestos, step);
	CHECK(LineOf(report, kFurs).asks.front() == World::Level{Credits(500), 2});
	CHECK(LineOf(report, kFurs).bids.front() == World::Level{Credits(1), 1});
	CHECK(Current(loaded, kPhestos, step) == report);
	CHECK(Current(loaded, kBriseis, step) == Current(hosted, kBriseis, step));
}


TEST_CASE("The markets' reports are taken in turn, no two in one step")
{
	Hosted hosted{true};
	std::map<std::uint64_t, int> taken;
	for (int step = 0; step < 1800; ++step)
		hosted.world.Step();
	for (const World::Report &report : Published(hosted).pending)
		++taken[report.observed];
	CHECK(taken.size() == Published(hosted).pending.size());
}


TEST_CASE(
    "A report's volumes are what companies bought and sold over its window, and over a day of them")
{
	Hosted hosted{true};
	Provision(hosted, "Dee");
	const std::uint64_t window =
	    World::MarketStepsOf(hosted.world.FixedStep(), Trading().tuning.market).windowSteps;
	REQUIRE(window == 3600);

	const World::Report quoted = ReportOf(hosted, "Dee", kPhestos);
	const std::int64_t furs = LineOf(quoted, "ItemFurs").Ask();
	REQUIRE(hosted.Place(kAda, Side::Buy, 2, furs) == Result::Succeeded);
	const std::uint64_t first = hosted.world.Clock().Step() - 1;
	REQUIRE(hosted.Place(kAda, Side::Buy, 1, furs) == Result::Succeeded);
	REQUIRE(
	    hosted.Place(kAda, Side::Buy, 1, LineOf(quoted, "ItemCopper").Ask(), "ItemCopper") ==
	    Result::Succeeded);
	const std::uint64_t last = hosted.world.Clock().Step() - 1;

	// The broker's side of a fill is no ship's.
	World::Report dees = ReportOf(hosted, "Dee", kPhestos);
	CHECK(LineOf(dees, "ItemFurs").bought == 3);
	CHECK(LineOf(dees, "ItemFurs").sold == 0);
	CHECK(LineOf(dees, "ItemCopper").bought == 1);
	CHECK(LineOf(dees, "ItemLentils").bought == 0);
	CHECK(dees.since == 0);

	// The window moves past the first fill, then past every fill, the last sale kept.
	while (hosted.world.Clock().Step() < first + window + 1)
		hosted.world.Step();
	dees = ReportOf(hosted, "Dee", kPhestos);
	CHECK(dees.since == first + 1);
	CHECK(LineOf(dees, "ItemFurs").bought == 1);
	while (hosted.world.Clock().Step() < last + window + 1)
		hosted.world.Step();
	dees = ReportOf(hosted, "Dee", kPhestos);
	CHECK(LineOf(dees, "ItemFurs").bought == 0);
	CHECK(LineOf(dees, "ItemFurs").boughtDay == 3);
	CHECK(LineOf(dees, "ItemCopper").lastStep == last);

	// Sold back, they count as sold.
	REQUIRE(hosted.Place(kAda, Side::Sell, 2, LineOf(dees, "ItemFurs").Bid()) == Result::Succeeded);
	dees = ReportOf(hosted, "Dee", kPhestos);
	CHECK(LineOf(dees, "ItemFurs").sold == 2);
	CHECK(LineOf(dees, "ItemFurs").soldDay == 2);
	CHECK(LineOf(dees, "ItemFurs").bought == 0);

	// The households and employers trade on through the day, counted in neither.
	while (hosted.world.Clock().Step() < last + World::kDayWindows * window + 1)
		hosted.world.Step();
	dees = ReportOf(hosted, "Dee", kPhestos);
	for (const World::Line &line : dees.lines)
		CHECK(line.boughtDay == 0);
	CHECK(LineOf(dees, "ItemFurs").soldDay == 2);
}


TEST_CASE("A save keeps the published reports and each market's sales, and refuses a report of nowhere")
{
	Hosted hosted{true};
	Provision(hosted, "Cai");
	REQUIRE(
	    hosted.Place(kAda, Side::Buy, 1, LineOf(ReportOf(hosted, "Cai", kPhestos), "ItemFurs").Ask()) ==
	    Result::Succeeded);
	Hosted loaded;
	loaded.world.Load(hosted.world.Save());
	CHECK(Published(loaded) == Published(hosted));
	CHECK(Current(loaded, kPhestos, 0) == Current(hosted, kPhestos, 0));
	for (int step = 0; step < 1800; ++step)
	{
		loaded.world.Step();
		hosted.world.Step();
	}
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());

	// The last, so the reports stay in order.
	Published(hosted).reports.back().venueId = "VenueZNowhere";
	CHECK_THROWS_WITH_AS(
	    loaded.world.Load(hosted.world.Save()), doctest::Contains("a venue the world does not hold"),
	    Jettison::Serialise::FormatError);
}


// ─── Paid price reports (L20, D-182) ───

namespace
{
Result Buy(Hosted &hosted, const Actor &actor, std::string_view company, std::string_view venue)
{
	return Manifest::Test::RunNext(
	    hosted.world, hosted.requests, actor, kBuyReport, kVersion,
	    BuyReport{std::string{company}, std::string{venue}});
}


const World::BoughtReports *BoughtBy(const Hosted &hosted, std::string_view company)
{
	return hosted.world.Registry().try_get<const World::BoughtReports>(
	    hosted.identities.Find(Kind::Company, std::string{company}));
}


// Ada buys one salt at Briseis, so the market's last sale there moves.
void Trade(Hosted &hosted)
{
	REQUIRE(
	    hosted.Place(
	        kAda, Side::Buy, 1, LineOf(ReportOf(hosted, "Ada", kBriseis), "ItemSalt").Ask(), "ItemSalt",
	        kBriseis) == Result::Succeeded);
}
} // namespace


TEST_CASE(
    "A bought report replaces a stale one at its price, to the venue, and is dropped once a published "
    "one is as new")
{
	Hosted hosted{true};
	const std::int64_t price = Trading().tuning.market.reportPrice;
	REQUIRE(price == 500);
	Trade(hosted);
	CHECK(LineOf(ReportOf(hosted, "Ada", kBriseis), "ItemSalt").lastPrice == 0);

	// Paid from the company to the venue, and logged as the company's credits.
	(void)hosted.world.Events().Take();
	const std::int64_t funds = hosted.Balance(Kind::CompanyAccount, "CompanyA");
	const std::int64_t takings = hosted.Balance(Kind::VenueAccount, kBriseis);
	REQUIRE(Buy(hosted, kAda, "CompanyA", kBriseis) == Result::Succeeded);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyA") == funds - price);
	CHECK(hosted.Balance(Kind::VenueAccount, kBriseis) == takings + price);
	std::vector<World::Activity> logged;
	for (const Jettison::Sim::SimEvent &raised : hosted.world.Events().Take())
		if (const auto *pActivity = raised.event.try_cast<const World::Activity>())
			logged.push_back(*pActivity);
	REQUIRE(logged.size() == 1);
	CHECK(logged.front().what == "report");
	CHECK(logged.front().companyId == "CompanyA");
	CHECK(logged.front().placeId == kBriseis);
	CHECK(logged.front().credits == -price);

	// It is the market as it stood, in the step it was bought, in place of the older published one,
	// and no one else's.
	const World::Report bought = ReportOf(hosted, "Ada", kBriseis);
	CHECK(bought.source == World::Source::Bought);
	CHECK(bought.observed == hosted.world.Clock().Step() - 1);
	CHECK(LineOf(bought, "ItemSalt").lastPrice != 0);
	CHECK(ReportOf(hosted, "Bea", kBriseis).source == World::Source::Published);
	CHECK(BoughtBy(hosted, "CompanyB") == nullptr);

	// A later purchase replaces it, and one of another venue is held beside it in venue order.
	for (int step = 0; step < 5; ++step)
		hosted.world.Step();
	REQUIRE(Buy(hosted, kAda, "CompanyA", kBriseis) == Result::Succeeded);
	REQUIRE(Buy(hosted, kAda, "CompanyA", kPhestos) == Result::Succeeded);
	REQUIRE(BoughtBy(hosted, "CompanyA") != nullptr);
	const std::vector<World::Report> &held = BoughtBy(hosted, "CompanyA")->reports;
	REQUIRE(held.size() == 2);
	CHECK(held[0].venueId == kBriseis);
	CHECK(held[1].venueId == kPhestos);
	CHECK(held[0].observed > bought.observed);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyA") == funds - 3 * price);

	// A docked ship reads the market live, the report bought or not.
	Provision(hosted, "Cai");
	Dock(hosted, "Ship1", kBriseis);
	CHECK(ReportOf(hosted, "Cai", kBriseis).source == World::Source::Docked);

	// It is read until a published report is as new, and then dropped, each venue's as its own turn
	// comes.
	const std::uint64_t observed = held[0].observed;
	for (int step = 0; step < 3000 && BoughtBy(hosted, "CompanyA") != nullptr; ++step)
	{
		const bool holds = std::ranges::any_of(
		    BoughtBy(hosted, "CompanyA")->reports,
		    [](const World::Report &each) { return each.venueId == kBriseis; });
		CHECK((ReportOf(hosted, "Ada", kBriseis).source == World::Source::Bought) == holds);
		hosted.world.Step();
	}
	CHECK(BoughtBy(hosted, "CompanyA") == nullptr);
	const World::Report published = ReportOf(hosted, "Ada", kBriseis);
	CHECK(published.source == World::Source::Published);
	CHECK(published.observed >= observed);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyA") == funds - 3 * price);
}


TEST_CASE(
    "A report is bought by its company's principal, of a venue it has no ship docked at, with its "
    "credits")
{
	Hosted hosted{true};
	Provision(hosted, "Cai");
	const Business before = hosted.Now();

	// Not the sender's company (a principal the world does not hold is refused at admission).
	CHECK(Buy(hosted, kAda, "CompanyB", kBriseis) == Result::NotAuthorised);
	CHECK(Buy(hosted, kAda, "CompanyA", "VenueZNowhere") == Result::UnknownTarget);

	// Where a ship of the company is docked it reads the market live already.
	const Actor cai{ActorKind::Principal, "Cai"};
	CHECK(Buy(hosted, cai, "Company1", kPhestos) == Result::AlreadyThere);

	// Credits short of the price.
	hosted.world.Registry()
	    .get<World::Account>(hosted.identities.Find(Kind::CompanyAccount, "CompanyA"))
	    .balance = Trading().tuning.market.reportPrice - 1;
	CHECK(Buy(hosted, kAda, "CompanyA", kBriseis) == Result::InsufficientFunds);
	CHECK(BoughtBy(hosted, "CompanyA") == nullptr);
	CHECK(BoughtBy(hosted, "Company1") == nullptr);
	hosted.world.Registry()
	    .get<World::Account>(hosted.identities.Find(Kind::CompanyAccount, "CompanyA"))
	    .balance = 25'000;
	CHECK(hosted.Now().orders == before.orders);

	// Ship left, the market is read in the other venues.
	Dock(hosted, "Ship1", "");
	CHECK(Buy(hosted, cai, "Company1", kPhestos) == Result::Succeeded);
	CHECK(BoughtBy(hosted, "Company1") != nullptr);
}


TEST_CASE("Reports bought that steps in one fast-forward outdate are dropped in stepping's order")
{
	// Two companies' reports outdated at different steps of one fast-forward while two others' hold,
	// either way round: whose component goes first changes the order the rest are saved in. With
	// reports every 300 s, three times that far off, Vingolf's and Thingvellir's bought at step 300
	// are outdated at steps 1,225 and 1,250, one market turn's skip apart; Breidablik's and
	// Heidabaer's, bought 500 steps later, outlast the fast-forward.
	Manifest::Content::ContentSet content = Trading();
	content.tuning.market.reportDelaySeconds = 300.0;
	content.tuning.market.farReportDelaySeconds = 900.0;
	constexpr std::uint64_t kStart = 300;
	constexpr std::uint64_t kLater = 800;
	constexpr std::uint64_t kEnd = 1'300;
	const std::array<std::string_view, 2> venues{"VenueVingolf", "VenueThingvellir"};
	for (const bool swapped : {false, true})
	{
		CAPTURE(swapped);
		Hosted hosted{true, content};
		Provision(hosted, "Cai");
		Provision(hosted, "Dee");
		while (hosted.world.Clock().Step() < kStart)
			hosted.world.Step();
		REQUIRE(Buy(hosted, kAda, "CompanyA", venues.at(swapped ? 1 : 0)) == Result::Succeeded);
		REQUIRE(Buy(hosted, kBea, "CompanyB", venues.at(swapped ? 0 : 1)) == Result::Succeeded);
		while (hosted.world.Clock().Step() < kLater)
			hosted.world.Step();
		REQUIRE(
		    Buy(hosted, Actor{ActorKind::Principal, "Cai"}, "Company1", "VenueBreidablik") ==
		    Result::Succeeded);
		REQUIRE(
		    Buy(hosted, Actor{ActorKind::Principal, "Dee"}, "Company2", "VenueHeidabaer") ==
		    Result::Succeeded);

		Hosted forwarded{false, content};
		forwarded.world.Load(hosted.world.Save());
		while (hosted.world.Clock().Step() < kEnd)
			hosted.world.Step();
		Manifest::Host::ForwardTo(forwarded.world, kEnd);
		CHECK(BoughtBy(hosted, "CompanyA") == nullptr);
		CHECK(BoughtBy(hosted, "CompanyB") == nullptr);
		CHECK(BoughtBy(hosted, "Company1") != nullptr);
		CHECK(BoughtBy(hosted, "Company2") != nullptr);
		CHECK(forwarded.world.Save() == hosted.world.Save());
	}
}


TEST_CASE(
    "A save keeps the reports bought, which a fast-forward drops as steps do, and refuses a broken one")
{
	Hosted hosted{true};
	Trade(hosted);
	REQUIRE(Buy(hosted, kAda, "CompanyA", kPhestos) == Result::Succeeded);
	REQUIRE(Buy(hosted, kAda, "CompanyA", kBriseis) == Result::Succeeded);
	Hosted loaded;
	loaded.world.Load(hosted.world.Save());
	REQUIRE(BoughtBy(loaded, "CompanyA") != nullptr);
	CHECK(BoughtBy(loaded, "CompanyA")->reports == BoughtBy(hosted, "CompanyA")->reports);
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());

	// Stepped and passed over alike, to past the far delay, the reports are dropped.
	constexpr std::uint64_t kEnd = 4000;
	Hosted forwarded;
	forwarded.world.Load(hosted.world.Save());
	while (hosted.world.Clock().Step() < kEnd)
		hosted.world.Step();
	Manifest::Host::ForwardTo(forwarded.world, kEnd);
	CHECK(BoughtBy(hosted, "CompanyA") == nullptr);
	CHECK(forwarded.world.StateHash() == hosted.world.StateHash());

	// A venue the world does not hold, reports out of order, one of another source, and one seen after
	// the step the world was saved at, are refused.
	World::BoughtReports &kept = loaded.world.Registry().get<World::BoughtReports>(
	    loaded.identities.Find(Kind::Company, "CompanyA"));
	const std::vector<World::Report> good = kept.reports;
	const auto refused = [&](std::string_view why)
	{
		CHECK_THROWS_WITH_AS(
		    forwarded.world.Load(loaded.world.Save()), doctest::Contains(std::string{why}),
		    Jettison::Serialise::FormatError);
		kept.reports = good;
	};
	kept.reports.back().venueId = "VenueZNowhere";
	refused("a venue the world does not hold");
	std::swap(kept.reports.front(), kept.reports.back());
	refused("out of order");
	kept.reports.front().source = World::Source::Docked;
	refused("not of source Bought");
	kept.reports.front().observed = loaded.world.Clock().Step() + 1;
	refused("observed after the saved step");
	forwarded.world.Load(loaded.world.Save());
	CHECK(BoughtBy(forwarded, "CompanyA")->reports == good);
}


TEST_CASE("A tender's budget is its units at the price, times one and its urgency, rounded up")
{
	// 10 units at 1.5 credits are 15, and half again 22.5, so 23.
	CHECK(Budget(1'500'000, 10.0, 0.5) == 23);
	CHECK(Budget(1'500'000, 10.0, 0.0) == 15);

	// The cost is rounded up first: 10 units at 1.05 are 10.5, so 11, and twice that 22.
	CHECK(Budget(1'050'000, 10.0, 1.0) == 22);
	CHECK_FALSE(Budget(1'500'000, 10.0, -0.5));

	// A cost of 2^62 credits is held; twice it is not.
	CHECK(Budget(Credits(1), 0x1p62, 0.0) == std::int64_t{1} << 62);
	CHECK_FALSE(Budget(Credits(1), 0x1p62, 1.0));
}


TEST_CASE("A tender prices a good at the lowest ask on the venue's book, or its native price with none")
{
	Hosted hosted;
	const auto price = [&](std::string_view item)
	{
		return MakePricer(hosted.world, hosted.identities, Trading())
		    .tenderPrice(hosted.world, kPhestos, item);
	};

	// No broker has quoted: nothing is offered, so the native price.
	const std::optional<std::int64_t> native = price(kFurs);
	REQUIRE(native);
	CHECK(*native > 0);

	// Phestos's market does not price tin.
	CHECK_FALSE(price("ItemTin"));

	// A bid is not an offer; the lowest of the asks is the price.
	hosted.Give("CompanyB", 2);
	REQUIRE(hosted.Place(kAda, Side::Buy, 1, Credits(1)) == Result::Succeeded);
	CHECK(price(kFurs) == native);
	REQUIRE(hosted.Place(kBea, Side::Sell, 1, Credits(100)) == Result::Succeeded);
	CHECK(price(kFurs) == Credits(100));
	REQUIRE(hosted.Place(kBea, Side::Sell, 1, Credits(90)) == Result::Succeeded);
	CHECK(price(kFurs) == Credits(90));
}


TEST_CASE(
    "A world's rules are made once for its content and identities, and afresh for another content")
{
	// Phestos's market without its furs, which outlives the world it is asked of.
	Manifest::Content::ContentSet other = Trading();
	auto &market = std::ranges::find(
	                   other.scenarios.at(other.scenario).venues, kPhestos,
	                   &Manifest::Content::VenueDefinition::venueId)
	                   ->market;
	std::erase_if(
	    market, [](const Manifest::Content::MarketEntry &entry) { return entry.itemId == kFurs; });
	Hosted hosted;
	const auto price = [&](const Manifest::Content::ContentSet &content)
	{
		return MakePricer(hosted.world, hosted.identities, content)
		    .tenderPrice(hosted.world, kPhestos, kFurs);
	};
	CHECK(price(Trading()));
	CHECK_FALSE(price(other));
	CHECK(price(Trading()));
}


TEST_CASE(
    "A venue the world grows by has its report published, and no other's is taken at another step")
{
	Manifest::Content::ContentSet base = Trading();
	Manifest::Content::VenueDefinition &site = base.scenarios.at(base.scenario).venues.back();
	site.site = "RegionNowhere";
	site.market.clear();
	Hosted grown{true, base};
	Hosted same{true, base};
	grown.world.Step();
	same.world.Step();

	entt::registry &registry = grown.world.Registry();
	Manifest::Space::Body star;
	star.name = "StarFrontier1";
	star.kind = Manifest::Space::BodyKind::Star;
	Manifest::Space::Body planet;
	planet.name = "PlanetFrontier1B";
	planet.kind = Manifest::Space::BodyKind::Planet;
	planet.parent = star.name;
	Manifest::Space::Body station;
	station.name = "VenueFrontier1B";
	station.kind = Manifest::Space::BodyKind::Station;
	station.parent = planet.name;
	registry.emplace<Manifest::Space::GeneratedSystem>(
	    registry.create(), Manifest::Space::StarSystem{"SystemFrontier1", {star, planet, station}},
	    glm::dvec3{80.0});
	grown.identities.Grow(registry);
	const Manifest::Content::ContentSet &content = *grown.pContent;
	World::CreateVenue(
	    grown.world, grown.identities, content, *Manifest::Content::FindVenue(content, station.name));
	PublishNew(grown.world, grown.identities, content, station.name);

	const World::Reports &reports = Published(grown);
	const std::uint64_t made = grown.world.Clock().Step();
	const auto reportOf = [&]() -> const World::Report &
	{ return *std::ranges::find(reports.reports, station.name, &World::Report::venueId); };
	REQUIRE(reports.reports.size() == Published(same).reports.size() + 1);
	CHECK(std::ranges::is_sorted(reports.reports, {}, &World::Report::venueId));
	CHECK(std::ranges::is_sorted(reports.older, {}, &World::Report::venueId));
	CHECK(reportOf().observed == made);
	CHECK(reportOf().system == Jettison::Sim::FrameId("SystemFrontier1"));

	// Step by step over two delays every other report is the one a world that grew nothing holds.
	const std::uint64_t steps =
	    2 * World::MarketStepsOf(grown.world.FixedStep(), base.tuning.market).reportSteps;
	std::uint64_t differed = 0;
	for (std::uint64_t step = 0; step < steps; ++step)
	{
		grown.world.Step();
		same.world.Step();
		std::vector<World::Report> others = reports.reports;
		std::erase_if(others, [&](const World::Report &each) { return each.venueId == station.name; });
		differed += others == Published(same).reports ? 0 : 1;
	}
	CHECK(differed == 0);
	CHECK(reportOf().observed > made);
}
