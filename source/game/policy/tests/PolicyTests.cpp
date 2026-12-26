#include "Hosted.h"
#include "Scenario.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include <glm/geometric.hpp>

#include <jettison/dock/Docks.h>
#include <jettison/physics/Flight.h>
#include <jettison/sim/Controller.h>
#include <jettison/sim/SimWorld.h>
#include <jettison/sim/Snapshot.h>
#include <jettison/transit/Profile.h>
#include <manifest/space/Cruise.h>

#include <manifest/company/Company.h>
#include <manifest/host/Start.h>
#include <manifest/policy/Policy.h>
#include <manifest/procurement/Procurement.h>
#include <manifest/query/Query.h>
#include <manifest/trade/Trade.h>
#include <manifest/travel/Travel.h>
#include <manifest/world/Customs.h>
#include <manifest/world/Haulage.h>
#include <manifest/world/LifeSupport.h>
#include <manifest/world/Markets.h>
#include <manifest/world/World.h>

using namespace Manifest::Policy;
using Jettison::Sim::SimWorld;
using Manifest::Command::Actor;
using Manifest::Command::ActorKind;
using Manifest::Command::Receipt;
using Manifest::Command::Result;
using Manifest::World::Kind;
namespace World = Manifest::World;

namespace
{
const Manifest::Content::ContentSet &Scenario(const std::string &name)
{
	static std::map<std::string, Manifest::Content::ContentSet> loaded;
	auto found = loaded.find(name);
	if (found == loaded.end())
	{
		found = loaded.emplace(name, Manifest::Test::Scenario(name)).first;

		// Only the best trade, for what makes one the best to be seen, and no pauses and a full hold,
		// for what each decision does to be seen at once.
		Manifest::Content::AutopilotTuning &autopilot = found->second.tuning.autopilot;
		autopilot.goodTradeShare = 1.0;
		autopilot.players = {.lotShare = 1.0};
		autopilot.world = autopilot.players;

		// Nor the stations' reserves of pellets (L132), the best haul of all as a world starts.
		for (Manifest::Content::VenueDefinition &venue : found->second.scenarios.at(name).venues)
			std::erase_if(
			    venue.market, [](const Manifest::Content::MarketEntry &entry)
			    { return entry.itemId == "ItemFusionPellets" && entry.regionId.empty(); });
	}
	return found->second;
}


const Actor kHost{ActorKind::Administrator, "Host"};
const Actor kAda{ActorKind::Principal, "Ada"};
const Actor kBea{ActorKind::Principal, "Bea"};


void RegisterAllTypes()
{
	Manifest::Travel::RegisterTypes();
	Manifest::Company::RegisterTypes();
	Manifest::Trade::RegisterTypes();
	RegisterTypes();
	Manifest::Procurement::RegisterTypes();
}


// A world as the host makes one, in its scenario's initial state.
struct Hosted
{
	explicit Hosted(const Manifest::Content::ContentSet &set = Scenario("trading"))
	    : content{set}, identities{(RegisterAllTypes(), World::RegisterWorld(world))},
	      requests{Manifest::Command::RegisterRequests(world, identities)}
	{
		Manifest::Travel::Fleet &fleet =
		    Manifest::Travel::Register(world, requests, identities, content);
		Manifest::Company::RegisterCommands(world, requests, identities, fleet, content);
		Manifest::Trade::Register(world, requests, identities, content);
		Register(world, requests, identities, content);
		Manifest::Procurement::Register(world, requests, identities, content);
		World::CreateInitialState(world, identities, content);
		Manifest::Travel::OpenStations(world, fleet);
		Manifest::Trade::Quote(world, identities, content);
		ProvisionTraders(world, requests, identities, content);
	}


	// The request admitted as the actor's next, and run in the next step.
	template <typename T>
	Result Run(const Actor &actor, std::string_view command, std::uint32_t version, const T &payload)
	{
		return Manifest::Test::RunNext(world, requests, actor, command, version, payload);
	}


	Result Provision(const std::string &principalId)
	{
		return Run(
		    kHost, Manifest::Company::kProvision, Manifest::Company::kVersion,
		    Manifest::Company::Provision{principalId, principalId, "Co", "Kestrel"});
	}


	Result SetPolicy(const Actor &actor, const Set &set)
	{
		return Run(actor, kSet, kVersion, set);
	}


	entt::entity Ship(const std::string &shipId) const
	{
		return identities.Find(Kind::Ship, shipId);
	}


	entt::entity Find(Kind kind, const std::string &id) const
	{
		const entt::entity found = identities.Find(kind, id);
		REQUIRE_MESSAGE(found != entt::null, id);
		return found;
	}


	std::int64_t Balance(const std::string &companyId) const
	{
		return world.Registry().get<World::Account>(Find(Kind::CompanyAccount, companyId)).balance;
	}


	World::Job &Job(const std::string &shipId = "Ship1")
	{
		return world.Registry().get<World::Job>(Ship(shipId));
	}


	// The player's report of the venue's good, live where a ship of theirs is docked.
	World::Line Line(const std::string &principalId, std::string_view venueId, std::string_view itemId)
	{
		const World::Markets markets =
		    World::MarketsFor(world.Registry(), identities, principalId, world.Clock().Step());
		const World::Report *pReport = markets.Find(venueId);
		REQUIRE(pReport != nullptr);
		const auto line = std::ranges::find(pReport->lines, itemId, &World::Line::itemId);
		REQUIRE(line != pReport->lines.end());
		return *line;
	}


	// The venue's reports no longer published, so no one trades there.
	void Forget(std::string_view venueId)
	{
		for (auto [entity, reports] : world.Registry().view<World::Reports>().each())
			std::erase_if(
			    reports.reports,
			    [venueId](const World::Report &report) { return report.venueId == venueId; });
	}


	// The yards' reports too, whose stores bid for what a station's trades are about (W22b).
	void ForgetYards()
	{
		Forget("VenueVingolf");
		Forget("VenueHeidabaer");
	}


	// The company's resting orders.
	std::size_t Resting(const std::string &companyId)
	{
		std::size_t resting = 0;
		for (const auto [entity, order] : world.Registry().view<const World::Order>().each())
			resting += order.ownerKind == Kind::Company && order.ownerId == companyId ? 1 : 0;
		return resting;
	}


	double UnitsPerTote(std::string_view itemId) const
	{
		const auto item =
		    std::ranges::find(content.gameMode.items, itemId, &Manifest::Core::ItemNode::itemId);
		REQUIRE(item != content.gameMode.items.end());
		return item->unitsPerCubicMetre / static_cast<double>(Manifest::Core::kTotesPerIbc);
	}


	// What one tote sells for at the price, net of its fee.
	std::int64_t NetPerTote(std::int64_t price, std::string_view itemId) const
	{
		const std::int64_t gross = *Manifest::Trade::Cost(price, UnitsPerTote(itemId), false);
		return gross - *Manifest::Trade::Fee(gross, content.tuning.market.listingFeeBps);
	}


	// Ada's ship, docked at Phestos, holding a lot of furs that cost the credits, its job selling them
	// there, with Briseis unknown to her: the job's policy disabled until a test enables it.
	void Lot(std::uint64_t totes, std::int64_t cost)
	{
		REQUIRE(SetPolicy(kAda, {"Ship1", false, 0, 0}) == Result::Succeeded);
		world.Registry().get<World::Cargo>(Ship("Ship1")).lots = {{"ItemFurs", totes}};
		World::Job &job = Job();
		job.phase = World::Phase::Selling;
		job.itemId = "ItemFurs";
		job.destinationId = "VenueKaupangr";
		job.totes = totes;
		job.cost = cost;
		Forget("VenueBreidablik");
		ForgetYards();
	}


	void StepTo(std::uint64_t step)
	{
		while (world.Clock().Step() < step)
			world.Step();
	}


	// The steps to the one given, passed over where the systems allow.
	void PassTo(std::uint64_t step)
	{
		Manifest::Host::ForwardTo(world, step);
	}


	// Fixture bootstrap: the company's account holds the credits, as trading would have left it.
	void Fund(const std::string &companyId, std::int64_t credits)
	{
		world.Registry().get<World::Account>(Find(Kind::CompanyAccount, companyId)).balance = credits;
	}

	const Manifest::Content::ContentSet &content;
	SimWorld world{1.0 / 60.0, 0};
	World::Identities &identities;
	Manifest::Command::Requests &requests;
};
} // namespace


TEST_CASE("A ship's owner sets its policy, which gives it a job, and no one else may")
{
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	REQUIRE(hosted.Provision("Bea") == Result::Succeeded);
	const entt::entity ship = hosted.Ship("Ship1");
	REQUIRE(ship != entt::null);
	const entt::registry &registry = hosted.world.Registry();
	CHECK_FALSE(registry.all_of<World::Policy>(ship));
	CHECK_FALSE(registry.all_of<World::Job>(ship));

	CHECK(hosted.SetPolicy(kBea, {"Ship1", true, 0, 0}) == Result::NotAuthorised);
	CHECK(hosted.SetPolicy(kAda, {"Ship9", true, 0, 0}) == Result::UnknownTarget);
	CHECK(hosted.SetPolicy(kAda, {"Ship1", true, -1, 0}) == Result::InvalidQuantity);
	CHECK(hosted.SetPolicy(kAda, {"Ship1", true, 0, -1}) == Result::InvalidQuantity);
	CHECK(
	    hosted.SetPolicy(kAda, {"Ship1", true, 0, 0, World::kFullThrustBps + 1}) ==
	    Result::InvalidQuantity);
	CHECK_FALSE(registry.all_of<World::Policy>(ship));

	// A version-1 Set, before the thrust, is refused as one of no registered version is.
	const Receipt old =
	    hosted.requests.Submit(hosted.world, kAda, kSet, 1, Set{"Ship1", true, 0, 0}).receipt;
	CHECK(old.status == Receipt::Status::Refused);
	CHECK(old.result == Result::UnsupportedCommand);

	CHECK(hosted.SetPolicy(kAda, {"Ship1", false, 250, 100, 2500}) == Result::Succeeded);
	CHECK(registry.get<World::Policy>(ship) == World::Policy{false, 250, 100, 2500});
	CHECK(registry.get<World::Job>(ship) == World::Job{});

	// An edit keeps the job where it is, the allowance it has spent with it.
	World::Job held;
	held.phase = World::Phase::Selling;
	held.itemId = "ItemFurs";
	held.destinationId = "VenueBreidablik";
	held.totes = 10;
	held.cost = 900;
	held.allowanceSpent = 40;
	hosted.world.Registry().replace<World::Job>(ship, held);
	CHECK(hosted.SetPolicy(kAda, {"Ship1", false, 0, 50}) == Result::Succeeded);
	CHECK(registry.get<World::Policy>(ship) == World::Policy{false, 0, 50});
	CHECK(registry.get<World::Job>(ship) == held);
}


TEST_CASE("A saved policy and job load, and a broken one does not")
{
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	REQUIRE(hosted.SetPolicy(kAda, {"Ship1", true, 5, 7}) == Result::Succeeded);
	const entt::entity ship = hosted.Ship("Ship1");

	// A pause under way is the job's, saved with it.
	constexpr std::uint64_t kWaitUntil = 1'234'567;
	hosted.Job().waitUntil = kWaitUntil;
	const std::vector<std::byte> save = hosted.world.Save();

	Hosted loaded;
	loaded.world.Load(save);
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
	CHECK(loaded.world.Registry().get<World::Policy>(ship) == World::Policy{true, 5, 7});
	CHECK(loaded.Job().waitUntil == kWaitUntil);

	World::Job broken;
	broken.cost = 3;
	hosted.world.Registry().replace<World::Job>(ship, broken);
	Hosted refused;
	CHECK_THROWS(refused.world.Load(hosted.world.Save()));
	World::Job drawn;
	drawn.oxygenKilograms = 1.0;
	hosted.world.Registry().replace<World::Job>(ship, drawn);
	Hosted lotless;
	CHECK_THROWS(lotless.world.Load(hosted.world.Save()));

	// Fuel burned with no lot, and a thrust of none or past full.
	World::Job burned;
	burned.reactionMassKilograms = 1.0;
	World::Job stopped;
	stopped.thrustBps = 0;
	World::Job past;
	past.thrustBps = World::kFullThrustBps + 1;
	for (const World::Job &job : {burned, stopped, past})
	{
		hosted.world.Registry().replace<World::Job>(ship, job);
		Hosted refusedJob;
		CHECK_THROWS(refusedJob.world.Load(hosted.world.Save()));
	}
	hosted.world.Registry().replace<World::Job>(ship, World::Job{});
	hosted.world.Registry().replace<World::Policy>(
	    ship, World::Policy{true, 5, 7, World::kFullThrustBps + 1});
	Hosted pastFull;
	CHECK_THROWS(pastFull.world.Load(hosted.world.Save()));
	hosted.world.Registry().replace<World::Policy>(ship, World::Policy{true, 5, 7});

	// A company's last prices, each of one item in name order and above 0.
	const entt::entity company = hosted.Find(Kind::Company, "Company1");
	for (const std::vector<World::PaidPrice> &prices :
	     {std::vector<World::PaidPrice>{{"ItemOxygen", 0}},
	      std::vector<World::PaidPrice>{{"ItemOxygen", 1}, {"ItemCopper", 1}}})
	{
		hosted.world.Registry().emplace_or_replace<World::Paid>(company, prices);
		Hosted unpriced;
		CHECK_THROWS(unpriced.world.Load(hosted.world.Save()));
	}
	hosted.world.Registry().replace<World::Paid>(
	    company, std::vector<World::PaidPrice>{{"ItemCopper", 1}, {"ItemOxygen", 1}});
	Hosted priced;
	priced.world.Load(hosted.world.Save());
	CHECK(priced.world.StateHash() == hosted.world.StateHash());
}


TEST_CASE("A sale's limit nets the floor's share of any totes sold, however the book splits them")
{
	const double units = 0.5;
	for (const std::int64_t floor : {-50LL, 0LL, 1LL, 999LL, 12'345LL})
		for (const std::uint64_t totes : {1ULL, 7ULL, 64ULL, 100ULL})
		{
			const std::optional<std::int64_t> limit = SellLimit(floor, totes, units, 40);
			REQUIRE(limit);
			CHECK(*limit >= 1);

			// The worst split: a fill a tote, each at the limit.
			const std::int64_t gross = *Manifest::Trade::Cost(*limit, units, false);
			const std::int64_t perFill = gross - *Manifest::Trade::Fee(gross, 40);
			for (std::uint64_t sold = 1; sold <= totes; ++sold)
			{
				const std::uint64_t fills = std::min<std::uint64_t>(sold, Manifest::Trade::kMaxFills);

				// The rest of the totes in the last fill, at the limit.
				const std::int64_t last = [&]
				{
					const std::int64_t whole = *Manifest::Trade::Cost(
					    *limit, units * static_cast<double>(sold - fills + 1), false);
					return whole - *Manifest::Trade::Fee(whole, 40);
				}();
				const std::int64_t net = perFill * static_cast<std::int64_t>(fills - 1) + last;
				const __int128 product = static_cast<__int128>(floor) * sold;
				const std::int64_t share =
				    sold == totes
				        ? floor
				        : static_cast<std::int64_t>(
				              product / totes + (product > 0 && product % totes != 0 ? 1 : 0));
				CHECK(net >= share);
			}
		}
	CHECK_FALSE(SellLimit(100, 0, units, 40));
	CHECK_FALSE(SellLimit(100, 10, units, 10'000));
}


TEST_CASE(
    "A job takes any good enough trade, drawn by the step it chooses in, and at a share of 1 the best")
{
	const auto chosen = [](double share)
	{
		Manifest::Content::ContentSet content = Scenario("trading");
		content.tuning.autopilot.goodTradeShare = share;
		std::set<std::tuple<std::string, std::string, std::string>> trades;
		for (int wait = 0; wait < 8; ++wait)
		{
			Hosted hosted{content};
			REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
			hosted.ForgetYards();
			for (int step = 0; step < wait; ++step)
				hosted.world.Step();
			REQUIRE(hosted.SetPolicy(kAda, {"Ship1", true, 0, 0}) == Result::Succeeded);
			const auto &job = hosted.world.Registry().get<const World::Job>(hosted.Ship("Ship1"));
			CHECK(job.estimate > 0);
			trades.emplace(job.itemId, job.sourceId, job.destinationId);
		}
		return trades;
	};
	const auto best = chosen(1.0);
	REQUIRE(best.size() == 1);
	CHECK(*best.begin() == std::tuple{"ItemLentils", "VenueKaupangr", "VenueThingvellir"});
	CHECK(chosen(0.5).size() > 1);
}


TEST_CASE("A job leaves a good ships have lately bought plenty of, as far as it weighs volumes")
{
	// The good Ada's ship chooses once ships have bought that many totes of lentils at Highport.
	const auto chosen = [](double weight, std::uint64_t bought)
	{
		Manifest::Content::ContentSet content = Scenario("trading");
		content.tuning.autopilot.volumeWeight = weight;
		Hosted hosted{content};
		REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
		hosted.ForgetYards();
		entt::registry &registry = hosted.world.Registry();
		registry.get<World::Sales>(hosted.Find(Kind::Market, "VenueKaupangr"))
		    .recent.push_back({hosted.world.Clock().Step(), "ItemLentils", bought, 0});
		REQUIRE(hosted.SetPolicy(kAda, {"Ship1", true, 0, 0}) == Result::Succeeded);
		return hosted.Job().itemId;
	};
	CHECK(chosen(1.0, 1) == "ItemLentils");
	CHECK(chosen(1.0, 100'000) != "ItemLentils");
	CHECK(chosen(0.0, 100'000) == "ItemLentils");
}


TEST_CASE("A job takes a trade making a good margin of its cost over a thinner one, and that over none")
{
	// What Ada's ship chooses, taking only the best an hour, and what it is estimated to make of its
	// cost.
	const auto chosen = [](std::vector<double> margins)
	{
		Manifest::Content::ContentSet content = Scenario("trading");
		content.tuning.autopilot.goodTradeShare = 1.0;
		content.tuning.autopilot.margins = std::move(margins);
		Hosted hosted{content};
		REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
		hosted.ForgetYards();
		REQUIRE(hosted.SetPolicy(kAda, {"Ship1", true, 0, 0}) == Result::Succeeded);
		const World::Job &job = hosted.Job();
		REQUIRE(job.cost > 0);
		return std::pair{job.itemId, static_cast<double>(job.estimate) / static_cast<double>(job.cost)};
	};
	const auto [any, thin] = chosen({});
	const auto [better, good] = chosen({thin * 1.01});
	CHECK(better != any);
	CHECK(good > thin);

	// None making so much, it goes to the next margin, and past the last to any.
	CHECK(chosen({100.0, thin * 1.01}).first == better);
	CHECK(chosen({100.0}).first == any);
}


TEST_CASE("A ship makes no trade under its own least margin, and the bots' are spread")
{
	const auto chosen = [](std::uint32_t leastMarginBps)
	{
		Hosted hosted;
		REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
		REQUIRE(
		    hosted.SetPolicy(kAda, {"Ship1", true, 0, 0, 0, false, leastMarginBps}) ==
		    Result::Succeeded);
		return hosted.Job().itemId;
	};
	CHECK_FALSE(chosen(0).empty());
	CHECK_FALSE(chosen(500).empty());
	CHECK(chosen(1'000'000).empty());

	// Ten bots, one in each tenth of the range, or a neighbour's.
	std::vector<std::uint32_t> margins;
	for (std::uint64_t number = 1; number <= 10; ++number)
		margins.push_back(BotMarginBps(number));
	std::ranges::sort(margins);
	CHECK(margins.front() >= kBotLeastMarginBps);
	CHECK(margins.back() <= kBotMostMarginBps);
	for (std::size_t at = 1; at < margins.size(); ++at)
	{
		CHECK(margins[at] - margins[at - 1] > 0);
		CHECK(margins[at] - margins[at - 1] < 200);
	}
}


TEST_CASE("A lot's journey by stargate charges it the docking fee and the tolls")
{
	const Manifest::Content::ContentSet content = Scenario("stargates");
	Hosted hosted{content};
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	entt::registry &registry = hosted.world.Registry();
	const entt::entity ship = hosted.Ship("Ship1");

	// Ten totes of furs that cost what only the hub's highport pays, and no refuel to pay for.
	constexpr std::string_view kHub = "VenueMiklagardr";
	hosted.Lot(10, 7 * hosted.NetPerTote(hosted.Line("Ada", kHub, "ItemFurs").Bid(), "ItemFurs"));
	registry.emplace_or_replace<World::Refuel>(ship, false);
	for (const auto &venue : content.scenarios.at("stargates").venues)
		if (venue.venueId != kHub)
			hosted.Forget(venue.venueId);
	hosted.Job().phase = World::Phase::Choosing;
	const std::int64_t before = hosted.Balance("Company1");
	REQUIRE(hosted.SetPolicy(kAda, {"Ship1", true, 0, 0}) == Result::Succeeded);

	REQUIRE(hosted.Job().phase == World::Phase::ToDestination);
	REQUIRE(hosted.Job().destinationId == kHub);
	CHECK_FALSE(registry.get<const World::Journey>(ship).gate.empty());
	CHECK(hosted.Job().charges == before - hosted.Balance("Company1"));
	CHECK(hosted.Job().charges > 100);
}


TEST_CASE("A job leaves a good to the haulers already making for it, as many as its venue allows")
{
	constexpr std::string_view kVale = "VenueThingvellir";

	// What Ada's ship makes for, docked at Highport with Vale's goods all there is to fetch, while that
	// many other ships make for Vale's beans.
	const auto chosen = [&](const Manifest::Content::ContentSet &content, int others)
	{
		Hosted hosted{content};
		REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
		for (int other = 0; other < others; ++other)
			REQUIRE(hosted.Provision(std::format("Other{}", other)) == Result::Succeeded);
		entt::registry &registry = hosted.world.Registry();
		for (auto [entity, reports] : registry.view<World::Reports>().each())
		{
			std::erase_if(
			    reports.reports, [&](const World::Report &report)
			    { return report.venueId != kVale && report.venueId != "VenueKaupangr"; });
			for (World::Report &report : reports.reports)
				if (report.venueId == kVale)
					for (World::Line &line : report.lines)
						line.bids.clear();
		}
		for (int other = 0; other < others; ++other)
		{
			const entt::entity ship = hosted.Ship(std::format("Ship{}", other + 2));
			registry.emplace_or_replace<World::Policy>(ship).enabled = true;
			World::Job &job = registry.emplace_or_replace<World::Job>(ship);
			job.phase = World::Phase::ToSource;
			job.itemId = "ItemBeans";
			job.sourceId = kVale;
			job.destinationId = "VenueKaupangr";
		}
		REQUIRE(hosted.SetPolicy(kAda, {"Ship1", true, 0, 0}) == Result::Succeeded);
		return registry.get<const World::Job>(hosted.Ship("Ship1")).itemId;
	};
	Manifest::Content::ContentSet content = Scenario("trading");
	content.tuning.autopilot.haulersPerGood = 3;
	CHECK(chosen(content, 2) == "ItemBeans");
	CHECK(chosen(content, 3) != "ItemBeans");

	// Its own number at the venue.
	for (Manifest::Content::VenueDefinition &venue : content.scenarios.at("trading").venues)
		if (venue.venueId == kVale)
			venue.haulersPerGood = 4;
	CHECK(chosen(content, 3) == "ItemBeans");
	CHECK(chosen(content, 4) != "ItemBeans");
}


TEST_CASE(
    "A job plans its route from its owner's reports, a stale starting one included, and pays to go")
{
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	hosted.ForgetYards();
	const std::int64_t before = hosted.Balance("Company1");
	REQUIRE(hosted.SetPolicy(kAda, {"Ship1", true, 0, 0}) == Result::Succeeded);

	// Phestos Vale's report is a starting one, stale; the job's trade is to it, shown with its
	// estimate: lentils, which Vale bids over Highport's ask for, a hop round Phestos's orbit that
	// makes more an hour than a run to another planet (W21).
	const Manifest::Query::Snapshot seen =
	    Manifest::Query::Observe(hosted.world, hosted.identities, kAda);
	const auto vale = std::ranges::find_if(
	    seen.markets, [](const Manifest::Query::MarketView &market)
	    { return market.report.venueId == "VenueThingvellir"; });
	REQUIRE(vale != seen.markets.end());
	CHECK_FALSE(vale->live);
	const Manifest::Query::ShipView &ship = seen.companies.at(0).ships.at(0);
	REQUIRE(ship.policy);
	REQUIRE(ship.job);

	// Docked at Highport, its source, it buys there and pays Vale's docking fee to go.
	CHECK(ship.job->phase == World::Phase::ToDestination);
	CHECK(ship.job->itemId == "ItemLentils");
	CHECK(ship.job->sourceId == "VenueKaupangr");
	CHECK(ship.job->destinationId == "VenueThingvellir");
	CHECK(ship.job->estimate > 0);
	REQUIRE(ship.journey);
	CHECK(ship.journey->venueId == "VenueThingvellir");
	CHECK(ship.job->totes > 0);
	CHECK(ship.job->charges == 100);
	CHECK(hosted.Balance("Company1") == before - ship.job->cost - 100);
}


TEST_CASE("A live ask past the target is skipped, and the job replans from its reports alone")
{
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	REQUIRE(hosted.SetPolicy(kAda, {"Ship1", false, 0, 0}) == Result::Succeeded);

	// Arrived at Phestos, its source, for furs to Briseis, with a target no trade there reaches.
	World::Job &job = hosted.Job();
	job.phase = World::Phase::ToSource;
	job.itemId = "ItemFurs";
	job.sourceId = "VenueKaupangr";
	job.destinationId = "VenueBreidablik";
	const std::int64_t before = hosted.Balance("Company1");
	REQUIRE(hosted.SetPolicy(kAda, {"Ship1", true, 1'000'000'000, 0}) == Result::Succeeded);
	CHECK(hosted.Job().phase == World::Phase::Choosing);
	CHECK(hosted.Resting("Company1") == 0);
	CHECK(hosted.Balance("Company1") == before);
	hosted.world.Step();
	CHECK(hosted.Job().phase == World::Phase::Blocked);
	CHECK(hosted.Job().blockage == World::Blockage::NoTrade);
	CHECK(hosted.world.Registry().get<World::Cargo>(hosted.Ship("Ship1")).lots.empty());
}


TEST_CASE("An allowance past all a lot cost sells it, its floor below 0")
{
	Hosted hosted{Scenario("trading")};
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	REQUIRE(hosted.Line("Ada", "VenueKaupangr", "ItemFurs").Bid() > 0);
	hosted.Lot(10, 100);
	const std::int64_t before = hosted.Balance("Company1");
	REQUIRE(
	    hosted.SetPolicy(kAda, {"Ship1", true, 0, std::numeric_limits<std::int64_t>::max()}) ==
	    Result::Succeeded);
	hosted.world.Step();

	// The floor less the allowance once overflowed as the route's charges were added to it, which the
	// sanitised build stops on.
	CHECK(hosted.Balance("Company1") > before);
}


TEST_CASE("A lot no bid clears is kept, and the allowance is shared across its sales, never multiplied")
{
	// Furs made at every station that trades them and wanted at none, so no bid elsewhere is over
	// Phestos's.
	Manifest::Content::ContentSet content = Scenario("trading");
	for (Manifest::Content::VenueDefinition &venue : content.scenarios.at(content.scenario).venues)
		for (Manifest::Content::MarketEntry &entry : venue.market)
			if (entry.itemId == "ItemFurs")
			{
				entry.regionId = venue.regions.at(0).regionId;
				entry.production = 40.0;
				entry.demand = 0.0;
			}
	Hosted hosted{content};
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	REQUIRE(hosted.Provision("Bea") == Result::Succeeded);
	const World::Line furs = hosted.Line("Ada", "VenueKaupangr", "ItemFurs");
	REQUIRE(furs.Bid() > 0);

	// 4% a tote above what Phestos's bid nets: no bid there clears it at no allowance.
	constexpr std::uint64_t kTotes = 10;
	constexpr auto kCount = static_cast<std::int64_t>(kTotes);
	const std::int64_t cost = hosted.NetPerTote(furs.Bid(), "ItemFurs") * 104 / 100 * kCount;
	hosted.Lot(kTotes, cost);

	const std::int64_t before = hosted.Balance("Company1");
	REQUIRE(hosted.SetPolicy(kAda, {"Ship1", true, 0, 0}) == Result::Succeeded);
	CHECK(hosted.Balance("Company1") == before);
	CHECK(hosted.Resting("Company1") == 0);
	CHECK(
	    hosted.world.Registry().get<World::Cargo>(hosted.Ship("Ship1")).lots ==
	    std::vector<World::Lot>{{"ItemFurs", kTotes}});
	hosted.world.Step();
	REQUIRE(hosted.Job().phase == World::Phase::Blocked);
	CHECK(hosted.Job().blockage == World::Blockage::NoTrade);

	// Bea bids for two totes at 10% more, inside the spread: they sell, at no less than their share of
	// the cost, their handling paid (L49).
	REQUIRE(
	    hosted.Run(
	        kBea, Manifest::Trade::kPlace, Manifest::Trade::kVersion,
	        Manifest::Trade::Place{
	            "VenueKaupangr", "ItemFurs", World::Side::Buy, 2, furs.Bid() / 10 * 11}) ==
	    Result::Succeeded);
	const std::int64_t beforeSale = hosted.Balance("Company1");
	hosted.StepTo(hosted.Job().retry + 1);
	const std::int64_t share = (cost * 2 + kCount - 1) / kCount;
	CHECK(hosted.Balance("Company1") - beforeSale >= share);
	CHECK(hosted.Job().totes == kTotes - 2);
	CHECK(hosted.Job().cost == cost - share);
	CHECK(hosted.Job().allowanceSpent == 0);
	CHECK(hosted.Resting("Company1") == 0);

	// Blocked again for the rest, and still blocked from then at each retry: a bid at Briseis, a market
	// Ada does not know, changes nothing.
	if (hosted.Job().phase != World::Phase::Blocked)
		hosted.world.Step();
	REQUIRE(hosted.Job().phase == World::Phase::Blocked);
	const std::uint64_t since = hosted.Job().blockedSince;
	REQUIRE(
	    hosted.Run(
	        kBea, Manifest::Trade::kPlace, Manifest::Trade::kVersion,
	        Manifest::Trade::Place{
	            "VenueBreidablik", "ItemFurs", World::Side::Buy, 8, furs.Bid() * 3}) ==
	    Result::Succeeded);
	hosted.StepTo(hosted.Job().retry + 1);
	CHECK(hosted.Job().phase == World::Phase::Blocked);
	CHECK(hosted.Job().blockedSince == since);
	CHECK(hosted.Job().totes == kTotes - 2);

	// Its docked wait to the next retry passed over, to the bytes stepping leaves (L28).
	{
		const std::uint64_t retry = hosted.Job().retry + 1;
		const std::uint64_t waited = retry - hosted.world.Clock().Step();
		Hosted forwarded{content};
		Hosted stepped{content};
		forwarded.world.Load(hosted.world.Save());
		stepped.world.Load(hosted.world.Save());
		std::uint64_t calls = 0;
		for (; forwarded.world.Clock().Step() < retry; ++calls)
			forwarded.world.FastForward(retry);
		stepped.StepTo(retry);
		CHECK(forwarded.world.Save() == stepped.world.Save());
		MESSAGE(waited << " steps blocked and docked in " << calls << " calls");
		CHECK(calls * 100 < waited);
	}

	// Saved and loaded, then an allowance enough to walk down Phestos's bids, read at the next
	// decision: the rest sells, losing no more than the allowance.
	Hosted loaded{content};
	loaded.world.Load(hosted.world.Save());
	REQUIRE(loaded.world.StateHash() == hosted.world.StateHash());
	const std::int64_t remaining = loaded.Job().cost;
	const std::int64_t allowance = 120 * kCount;
	REQUIRE(loaded.SetPolicy(kAda, {"Ship1", true, 0, allowance}) == Result::Succeeded);
	CHECK(loaded.Job().phase == World::Phase::Blocked);
	const std::int64_t beforeRest = loaded.Balance("Company1");
	loaded.StepTo(loaded.Job().retry + 1);
	const std::int64_t net = loaded.Balance("Company1") - beforeRest;
	CHECK(net > 0);
	CHECK(net >= remaining - allowance);
	CHECK(net < remaining);
	CHECK(loaded.world.Registry().get<World::Cargo>(loaded.Ship("Ship1")).lots.empty());
	CHECK(loaded.Job().totes == 0);
	CHECK(loaded.Resting("Company1") == 0);

	// Left with no allowance, it keeps the rest for the two hours from when it blocked, then cuts its
	// losses (L76).
	const auto cutLoss = static_cast<std::uint64_t>(
	    content.tuning.autopilot.cutLossHours * 3600.0 / hosted.world.FixedStep());
	const std::int64_t beforeCut = hosted.Balance("Company1");
	hosted.PassTo(since + cutLoss);
	CHECK(hosted.Job().totes == kTotes - 2);
	CHECK_FALSE(hosted.Job().cutLosses);
	hosted.PassTo(hosted.Job().retry + 1);
	CHECK(hosted.Job() == World::Job{});
	CHECK(hosted.Balance("Company1") > beforeCut);
	CHECK(hosted.Balance("Company1") - beforeCut < remaining);
}


TEST_CASE("Docked at its source, a job walks the live asks, cancels the rest, loads it and leaves")
{
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	REQUIRE(hosted.SetPolicy(kAda, {"Ship1", false, 0, 0}) == Result::Succeeded);
	World::Job &job = hosted.Job();
	job.phase = World::Phase::ToSource;
	job.itemId = "ItemFurs";
	job.sourceId = "VenueKaupangr";
	job.destinationId = "VenueBreidablik";
	const std::int64_t before = hosted.Balance("Company1");
	const World::Line asks = hosted.Line("Ada", "VenueKaupangr", "ItemFurs");
	REQUIRE(hosted.SetPolicy(kAda, {"Ship1", true, 0, 0}) == Result::Succeeded);
	const World::Job &bought = hosted.Job();
	CHECK(bought.phase == World::Phase::ToDestination);
	REQUIRE(bought.totes > 0);

	// Up the asks to the level its last tote takes, past the first; the company keeps that price.
	std::uint64_t taken = 0;
	std::int64_t deepest = 0;
	for (const World::Level &level : asks.asks)
		if (taken < bought.totes)
		{
			taken += level.totes;
			deepest = level.price;
		}
	CHECK(taken >= bought.totes);
	CHECK(deepest > asks.Ask());
	const World::PaidPrice *pPaid = World::Find(
	    hosted.world.Registry().get<World::Paid>(hosted.Find(Kind::Company, "Company1")), "ItemFurs");
	REQUIRE(pPaid);
	CHECK(pPaid->price == deepest);

	// The lot's cost is what the account paid for it, its docking fee at Briseis a charge of the lot.
	CHECK(bought.charges == 100);
	CHECK(bought.cost == before - hosted.Balance("Company1") - 100);
	CHECK(
	    hosted.world.Registry().get<World::Cargo>(hosted.Ship("Ship1")).lots ==
	    std::vector<World::Lot>{{"ItemFurs", bought.totes}});
	CHECK(hosted.Resting("Company1") == 0);
	CHECK(
	    hosted.world.Registry().get<World::Journey>(hosted.Ship("Ship1")).venueId == "VenueBreidablik");
}


// The trading scenario with pauses a test can watch pass: 36 seconds after docking and 72 before
// choosing again, and half the totes that would make the most bought.
Manifest::Content::ContentSet Pausing()
{
	Manifest::Content::ContentSet content = Scenario("trading");
	content.tuning.autopilot.players = {.dockedHours = 0.01, .choosingHours = 0.02, .lotShare = 0.5};
	return content;
}


TEST_CASE(
    "A job waits after docking and after selling, as a player stops to think, and buys less than it "
    "could")
{
	constexpr std::uint64_t kDocked = 2'160;
	constexpr std::uint64_t kChoosing = 4'320;
	const Manifest::Content::ContentSet content = Pausing();
	const auto docked = [](const Manifest::Content::ContentSet &set, bool npc = false)
	{
		auto pHosted = std::make_unique<Hosted>(set);
		REQUIRE(pHosted->Provision("Ada") == Result::Succeeded);
		pHosted->world.Registry().get<World::Principal>(pHosted->Find(Kind::Principal, "Ada")).npc =
		    npc;
		REQUIRE(pHosted->SetPolicy(kAda, {"Ship1", false, 0, 0}) == Result::Succeeded);
		World::Job &job = pHosted->Job();
		job.phase = World::Phase::ToSource;
		job.itemId = "ItemLentils";
		job.sourceId = "VenueKaupangr";
		job.destinationId = "VenueThingvellir";
		REQUIRE(pHosted->SetPolicy(kAda, {"Ship1", true, 0, 0}) == Result::Succeeded);
		return pHosted;
	};

	// Arrived at its source, it buys only once the pause after docking is over, the world passing over
	// the steps between.
	const std::unique_ptr<Hosted> pHosted = docked(content);
	const World::Job &job = pHosted->Job();
	const std::uint64_t until = job.waitUntil;
	CHECK(job.phase == World::Phase::Buying);
	CHECK(until >= pHosted->world.Clock().Step() + kDocked - 1);
	CHECK(until <= pHosted->world.Clock().Step() + kDocked);
	pHosted->PassTo(until);
	CHECK(job.phase == World::Phase::Buying);
	CHECK(job.totes == 0);
	pHosted->StepTo(until + 1);
	CHECK(job.phase == World::Phase::ToDestination);

	// About half the lot it would buy.
	const std::unique_ptr<Hosted> pFull = docked(Scenario("trading"));
	CHECK(job.totes > 0);
	CHECK(job.totes < pFull->Job().totes);

	// The world's own trader, on autopilot.world's handicap, none here, buys the whole lot at once.
	const std::unique_ptr<Hosted> pWorld = docked(content, true);
	CHECK(pWorld->world.Registry().get<World::Policy>(pWorld->Ship("Ship1")).worldTrader);
	CHECK(pWorld->Job().phase == World::Phase::ToDestination);
	CHECK(pWorld->Job().totes == pFull->Job().totes);

	// Sold, it waits again before it chooses its next trade.
	Hosted selling{content};
	REQUIRE(selling.Provision("Ada") == Result::Succeeded);
	selling.Lot(10, 100);
	REQUIRE(
	    selling.SetPolicy(kAda, {"Ship1", true, 0, std::numeric_limits<std::int64_t>::max()}) ==
	    Result::Succeeded);
	const World::Job &sold = selling.Job();
	REQUIRE(sold.totes == 0);
	CHECK(sold.phase == World::Phase::Choosing);
	CHECK(sold.waitUntil >= selling.world.Clock().Step() + kChoosing - 1);
	selling.PassTo(sold.waitUntil);
	CHECK(sold.phase == World::Phase::Choosing);
	selling.StepTo(sold.waitUntil + 1);
	CHECK(sold.phase != World::Phase::Choosing);
}


TEST_CASE("A departure the docks let go of, stalled short of its way out, is the standing policy's")
{
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	REQUIRE(hosted.SetPolicy(kAda, {"Ship1", false, 0, 0}) == Result::Succeeded);
	World::Job &job = hosted.Job();
	job.phase = World::Phase::ToSource;
	job.itemId = "ItemFurs";
	job.sourceId = "VenueKaupangr";
	job.destinationId = "VenueBreidablik";
	REQUIRE(hosted.SetPolicy(kAda, {"Ship1", true, 0, 0}) == Result::Succeeded);
	entt::registry &registry = hosted.world.Registry();
	const entt::entity ship = hosted.Ship("Ship1");
	REQUIRE(registry.get<World::Journey>(ship).leg == World::Leg::Departing);

	// Fixture bootstrap: thrusters too weak to lift the ship a metre off its pad in half a minute.
	Jettison::Physics::Handling &handling = registry.get<Jettison::Physics::Handling>(ship);
	handling.forward = handling.reverse = handling.lateral = handling.vertical = 1.0e-4f;
	const std::uint64_t left = hosted.world.Clock().Step();
	const auto stallSteps = static_cast<std::uint64_t>((Jettison::Dock::kStallSeconds + 2.0) * 60.0);
	while (hosted.world.Clock().Step() < left + stallSteps &&
	       !registry.get<World::Journey>(ship).Ended())
		hosted.world.Step();

	// Let go where it is: the journey over, and the job blocked by it, for the policy to take on.
	const World::Journey &journey = registry.get<World::Journey>(ship);
	CHECK(journey.leg == World::Leg::Failed);
	CHECK(journey.failure == World::Failure::DepartureStalled);
	CHECK_FALSE(registry.all_of<Jettison::Dock::Docking>(ship));
	CHECK(registry.get<World::Ship>(ship).dockedAt.empty());
	hosted.world.Step();
	CHECK(hosted.Job().phase == World::Phase::Blocked);
	CHECK(hosted.Job().blockage == World::Blockage::JourneyFailed);
}


TEST_CASE("A ship at its player's helm is its standing policy's again once the helm's lease runs out")
{
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	entt::registry &registry = hosted.world.Registry();
	const entt::entity ship = hosted.Ship("Ship1");
	REQUIRE(
	    hosted.Run(
	        kAda, Manifest::Travel::kHelm, Manifest::Travel::kHelmVersion,
	        Manifest::Travel::Helm{"Ship1", true}) == Result::Succeeded);
	REQUIRE(hosted.SetPolicy(kAda, {"Ship1", false, 0, 0}) == Result::Succeeded);
	World::Job &job = hosted.Job();
	job.phase = World::Phase::ToSource;
	job.itemId = "ItemFurs";
	job.sourceId = "VenueKaupangr";
	job.destinationId = "VenueBreidablik";

	// Fixture bootstrap: the world's own traders stood down, so that only Ada's ship could wake it.
	for (auto [each, policy] : registry.view<World::Policy>().each())
		policy.enabled = each == ship;
	hosted.world.Step();

	// Passed over at the helm: nothing bought, no journey, and the world's quiet not held by it.
	const std::uint64_t ends = registry.get<World::HelmLease>(ship).endsAt;
	CHECK(hosted.world.FastForward(ends) > 1);
	CHECK(hosted.Job().phase == World::Phase::ToSource);
	CHECK_FALSE(registry.all_of<World::Journey>(ship));
	CHECK(registry.all_of<Jettison::Sim::Helm>(ship));

	// Its pilot gone, the lease leaves the helm, and the policy buys and sets off.
	hosted.StepTo(ends + 2);
	CHECK_FALSE(registry.all_of<Jettison::Sim::Helm>(ship));
	CHECK(hosted.Job().phase == World::Phase::ToDestination);
	REQUIRE(registry.all_of<World::Journey>(ship));
	CHECK(registry.get<World::Journey>(ship).venueId == "VenueBreidablik");
}


TEST_CASE(
    "Life support drawn in transit is charged to the lot at the company's last prices, as estimated")
{
	// No raiders, who would take of the lot in transit by the step the cruise ends in.
	Manifest::Content::ContentSet content = Scenario("trading");
	content.tuning.raids.mostChanceBps = 0;
	Hosted hosted{content};
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	hosted.Lot(4, 400);
	entt::registry &registry = hosted.world.Registry();
	const entt::entity ship = hosted.Ship("Ship1");
	const World::Ship &record = registry.get<const World::Ship>(ship);
	const std::string briseis = "VenueBreidablik";
	const Manifest::Content::LifeSupportTuning &tuning = hosted.content.tuning.lifeSupport;

	// Refuelling off and no fuel ever bought, so the fuel's estimate is nothing (W21).
	registry.emplace_or_replace<World::Refuel>(ship, false);
	const auto charges = [&]
	{
		return EstimateRoute(
		           registry, hosted.identities, hosted.content, ship, hosted.world.Clock().Now(), {},
		           briseis, World::kFullThrustBps, 0.0)
		    .charges;
	};
	const auto worth = [&](double kilograms, double occupantDays)
	{
		return static_cast<std::int64_t>(std::ceil(
		    (kilograms * 260'000.0 + occupantDays / tuning.cartridgeOccupantDays * 800'000'000.0) /
		    1e6));
	};

	// Estimated as Briseis's docking fee alone while the company has bought no life support, and with
	// its last prices, 0.26 a kilogram of oxygen and 800 a cartridge, the cruise's occupant-days of
	// both too.
	const std::int64_t docking = charges();
	CHECK(docking == 100);
	registry.emplace<World::Paid>(
	    hosted.Find(Kind::Company, "Company1"),
	    std::vector<World::PaidPrice>{
	        {"ItemCarbonScrubberCartridge", 800'000'000}, {"ItemOxygen", 260'000}});
	const auto hull = std::ranges::find(
	    hosted.content.hulls, record.hullId, &Manifest::Content::ShipClassSpec::hullId);
	REQUIRE(hull != hosted.content.hulls.end());
	const auto at = [&](const std::string &venueId)
	{
		return registry
		    .get<const Jettison::Sim::Transform>(
		        Manifest::Travel::StationOf(registry, hosted.content, venueId))
		    .position;
	};
	const double days =
	    hull->occupants.value_or(0) *
	    Manifest::Space::CruiseSeconds(
	        hosted.content.drives.at(Manifest::Content::RegistryName(record.hullId)),
	        glm::distance(registry.get<const Jettison::Sim::Transform>(ship).position, at(briseis))) /
	    86'400.0;
	REQUIRE(days > 0.0);
	const std::int64_t estimated = worth(days * tuning.oxygenKilogramsPerOccupantDay, days);
	CHECK(estimated > 0);
	CHECK(charges() == docking + estimated);

	// With a recycler's first tier, a quarter less of both is estimated, so bought.
	registry.emplace<World::Systems>(ship, std::vector<World::Fitting>{{"SkillShipAlgaeRecycler", 1}});
	CHECK(
	    charges() == docking + worth(days * 0.75 * tuning.oxygenKilogramsPerOccupantDay, days * 0.75));
	registry.remove<World::Systems>(ship);

	// Flown to Briseis with its lot aboard, its policy off on the way: what the ship draws of its own
	// tanks and cartridges is the job's.
	World::Job &job = hosted.Job();
	job.phase = World::Phase::ToDestination;
	job.destinationId = briseis;
	const auto total = [](const std::vector<double> &reserve)
	{ return std::accumulate(reserve.begin(), reserve.end(), 0.0); };
	const World::LifeSupport full = registry.get<const World::LifeSupport>(ship);
	REQUIRE(
	    hosted.Run(
	        kAda, Manifest::Travel::kTravel, Manifest::Travel::kVersion,
	        Manifest::Travel::Travel{"Ship1", briseis}) == Result::Succeeded);

	// Passed over where it may be, as the server's loop steps it, its draws with it.
	const auto ended = [&] { return registry.get<const World::Journey>(ship).Ended(); };
	const std::uint64_t limit = hosted.world.Clock().Step() + std::uint64_t{60} * 86'400 * 8;
	while (!ended() && hosted.world.Clock().Step() < limit)
		hosted.world.FastForward(limit);
	REQUIRE(ended());
	REQUIRE(record.dockedAt == briseis);
	const World::LifeSupport &left = registry.get<const World::LifeSupport>(ship);
	const double kilograms = job.oxygenKilograms;
	const double occupantDays = job.cartridgeDays;
	CHECK(kilograms == doctest::Approx(total(full.tanks) - total(left.tanks)));
	CHECK(occupantDays == doctest::Approx(total(full.cartridges) - total(left.cartridges)));
	CHECK(occupantDays > 0.0);

	// Charged as its job next decides docked, at those prices rounded up, so the floor recovers it;
	// with a target no bid meets the job keeps the lot. The flight out of Phestos's reach and down to
	// Briseis's pad draws more than the cruise alone the estimate counts.
	const std::int64_t before = job.charges;
	REQUIRE(
	    hosted.SetPolicy(kAda, {"Ship1", true, std::numeric_limits<std::int64_t>::max() / 2, 0}) ==
	    Result::Succeeded);
	CHECK(job.charges == before + worth(kilograms, occupantDays));
	CHECK(job.oxygenKilograms == 0.0);
	CHECK(job.cartridgeDays == 0.0);
	CHECK(job.totes == 4);
	CHECK(worth(kilograms, occupantDays) >= estimated);
}


// What the ship would burn at full thrust and 1 g from its berth to a station of its system, with what
// it has aboard, as a journey there is estimated.
World::Fuel FuelTo(Hosted &hosted, entt::entity ship, const std::string &to)
{
	const entt::registry &registry = hosted.world.Registry();
	const World::Ship &record = registry.get<const World::Ship>(ship);
	Manifest::Space::CruiseDrive drive =
	    hosted.content.drives.at(Manifest::Content::RegistryName(record.hullId));
	drive.profile =
	    Manifest::Travel::Profile(*drive.profile, World::kFullThrustBps, Manifest::Travel::kMilliGPerG);
	const auto cruise = Manifest::Travel::Estimated(
	    registry,
	    {&hosted.content.systems.front(), record.dockedAt, to, 0.0,
	     registry.get<const Jettison::Sim::Transform>(ship).position},
	    drive, hosted.world.Clock().Now());
	REQUIRE(cruise);
	return Manifest::Travel::Burned(
	    *Manifest::Content::DriveOf(hosted.content, record.hullId), cruise->pushes,
	    Manifest::Travel::TonnesAboard(registry, hosted.identities, hosted.content, ship));
}


TEST_CASE("Fuel burned with a lot aboard is charged to it at the company's last prices, as estimated")
{
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	hosted.Lot(4, 400);
	entt::registry &registry = hosted.world.Registry();
	const entt::entity ship = hosted.Ship("Ship1");
	const World::Ship &record = registry.get<const World::Ship>(ship);
	const std::string briseis = "VenueBreidablik";
	registry.emplace_or_replace<World::Refuel>(ship, false);
	const auto route = [&](std::uint32_t thrustBps)
	{
		return EstimateRoute(
		    registry, hosted.identities, hosted.content, ship, hosted.world.Clock().Now(), {}, briseis,
		    thrustBps, 0.0);
	};

	// With no fuel ever bought the fuel is estimated at nothing, at any thrust; a slower burn takes
	// longer.
	CHECK(route(World::kFullThrustBps).charges == 100);
	CHECK(route(2500).charges == 100);
	CHECK(route(2500).seconds > route(World::kFullThrustBps).seconds);
	CHECK(route(World::kFullThrustBps).fuelled);

	// At the company's last prices, 0.25 a kilogram of reaction mass and 1,200 of pellets, the burn
	// at everything aboard for the cruise to Briseis, rounded up; less at a quarter's thrust.
	constexpr std::int64_t kMassPrice = 250'000;
	constexpr std::int64_t kPelletPrice = 1'200'000'000;
	registry.emplace<World::Paid>(
	    hosted.Find(Kind::Company, "Company1"),
	    std::vector<World::PaidPrice>{
	        {Manifest::Content::DriveOf(hosted.content, record.hullId)->pelletItemId, kPelletPrice},
	        {hosted.content.tuning.fuel.reactionMassItemId, kMassPrice}});
	const auto worth = [&](const World::Fuel &fuel)
	{
		return static_cast<std::int64_t>(std::ceil(
		    (fuel.reactionMass * static_cast<double>(kMassPrice) +
		     fuel.pellets * static_cast<double>(kPelletPrice)) /
		    1e6));
	};
	const World::Fuel full = FuelTo(hosted, ship, briseis);
	REQUIRE(full.reactionMass > 0.0);
	CHECK(route(World::kFullThrustBps).charges == 100 + worth(full));
	CHECK(route(2500).charges < route(World::kFullThrustBps).charges);

	// Flown to Briseis at full thrust with its lot aboard, its policy off: what its tanks gave is the
	// job's, and charged as its job next decides docked.
	World::Job &job = hosted.Job();
	job.phase = World::Phase::ToDestination;
	job.destinationId = briseis;
	const World::Fuel before = registry.get<const World::Fuel>(ship);
	REQUIRE(
	    hosted.Run(
	        kAda, Manifest::Travel::kTravel, Manifest::Travel::kVersion,
	        Manifest::Travel::Travel{"Ship1", briseis}) == Result::Succeeded);
	const World::Fuel &after = registry.get<const World::Fuel>(ship);
	CHECK(job.reactionMassKilograms == doctest::Approx(before.reactionMass - after.reactionMass));
	CHECK(job.pelletKilograms == doctest::Approx(before.pellets - after.pellets));
	CHECK(job.reactionMassKilograms == doctest::Approx(full.reactionMass).epsilon(0.01));
	const auto ended = [&] { return registry.get<const World::Journey>(ship).Ended(); };
	const std::uint64_t limit = hosted.world.Clock().Step() + std::uint64_t{60} * 86'400 * 8;
	while (!ended() && hosted.world.Clock().Step() < limit)
		hosted.world.FastForward(limit);
	REQUIRE(ended());
	REQUIRE(record.dockedAt == briseis);
	const std::int64_t charged = job.charges;

	// Settled as it cleared, the job's with it.
	const World::Fuel tallied{job.reactionMassKilograms, job.pelletKilograms};
	const World::Fuel &paid = registry.get<const World::Journey>(ship).paid;
	CHECK(tallied.reactionMass == doctest::Approx(paid.reactionMass));
	CHECK(tallied.pellets == doctest::Approx(paid.pellets));
	REQUIRE(
	    hosted.SetPolicy(kAda, {"Ship1", true, std::numeric_limits<std::int64_t>::max() / 2, 0}) ==
	    Result::Succeeded);

	// No life support was ever bought, so the fuel is all that is charged.
	CHECK(job.charges == charged + worth(tallied));
	CHECK(job.reactionMassKilograms == 0.0);
	CHECK(job.pelletKilograms == 0.0);
}


TEST_CASE("Pellets bought by the unit are charged to the lot by the unit, not the kilogram")
{
	constexpr std::int64_t kUnitPrice = 1'200;
	constexpr int kBurntUnits = 3;
	Manifest::Content::ContentSet content = Scenario("trading");
	Manifest::Content::DriveDefinition &torch = content.driveClasses.at("DriveTorch");
	torch.pelletItemId = "ItemPulseUnits";
	Hosted hosted{content};
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	hosted.Lot(4, 400);
	entt::registry &registry = hosted.world.Registry();
	registry.emplace<World::Paid>(
	    hosted.Find(Kind::Company, "Company1"),
	    std::vector<World::PaidPrice>{{torch.pelletItemId, kUnitPrice * 1'000'000}});

	// Fixture bootstrap: the lot just arrived, its flight's burn still to be charged to it.
	World::Job &job = hosted.Job();
	job.phase = World::Phase::ToDestination;
	job.destinationId = registry.get<World::Ship>(hosted.Ship("Ship1")).dockedAt;
	job.pelletKilograms = kBurntUnits * Manifest::Content::KilogramsPerUnit(
	                                        Manifest::Content::PelletItem(content, torch));
	const std::int64_t before = job.charges;
	REQUIRE(
	    hosted.SetPolicy(kAda, {"Ship1", true, std::numeric_limits<std::int64_t>::max() / 2, 0}) ==
	    Result::Succeeded);
	CHECK(hosted.Job().charges == before + kBurntUnits * kUnitPrice);
	CHECK(hosted.Job().pelletKilograms == 0.0);
}


TEST_CASE("A job held to a thrust buys the most its tanks can fly, where they cannot fly them all")
{
	constexpr double kReactionMass = 32.0;
	const auto provisioned = [](const Manifest::Content::ContentSet &content)
	{
		auto hosted = std::make_unique<Hosted>(content);
		REQUIRE(hosted->Provision("Ada") == Result::Succeeded);
		const entt::entity ship = hosted->Ship("Ship1");
		hosted->world.Registry().emplace_or_replace<World::Refuel>(ship, false);
		hosted->world.Registry().get<World::Fuel>(ship).reactionMass = kReactionMass;
		return hosted;
	};
	const auto chosen = [&](const Manifest::Content::ContentSet &content)
	{
		const auto hosted = provisioned(content);
		REQUIRE(
		    hosted->SetPolicy(kAda, {"Ship1", true, 0, 0, World::kFullThrustBps}) == Result::Succeeded);
		return hosted->Job();
	};
	Manifest::Content::ContentSet content = Scenario("trading");
	const World::Job job = chosen(content);
	REQUIRE(job.phase == World::Phase::ToDestination);

	// A tote more and the tanks could not fly them.
	const auto hosted = provisioned(content);
	const double tonnesPerTote = Manifest::Content::PackedKilogramsPerCubicMetre(
	                                 *Manifest::Content::FindItem(content, job.itemId)) /
	                             static_cast<double>(Manifest::Core::kTotesPerIbc) / 1'000.0;
	const auto fuelled = [&](std::uint64_t totes)
	{
		return EstimateRoute(
		           hosted->world.Registry(), hosted->identities, content, hosted->Ship("Ship1"),
		           hosted->world.Clock().Now(), {}, job.destinationId, World::kFullThrustBps,
		           static_cast<double>(totes) * tonnesPerTote)
		    .fuelled;
	};
	CHECK(fuelled(job.totes));
	CHECK_FALSE(fuelled(job.totes + 1));

	// A trader that buys half of what would make the most buys half of those.
	content.tuning.autopilot.players.lotShare = 0.5;
	CHECK(chosen(content).totes == (job.totes + 1) / 2);
}


TEST_CASE("Choosing, a policy takes the thrust that makes the most an hour, or its owner's own")
{
	const auto chosen =
	    [](const std::function<void(Hosted &, entt::entity)> &setUp, std::uint32_t thrustBps)
	{
		auto hosted = std::make_unique<Hosted>();
		REQUIRE(hosted->Provision("Ada") == Result::Succeeded);
		const entt::entity ship = hosted->Ship("Ship1");
		hosted->world.Registry().emplace_or_replace<World::Refuel>(ship, false);
		setUp(*hosted, ship);
		REQUIRE(hosted->SetPolicy(kAda, {"Ship1", true, 0, 0, thrustBps}) == Result::Succeeded);
		return hosted;
	};
	const auto nothing = [](Hosted &, entt::entity) {};

	// With its fuel at no price, every thrust's trade estimates alike and the fastest makes the most.
	{
		const auto hosted = chosen(nothing, 0);
		CHECK(hosted->Job().phase == World::Phase::ToDestination);
		CHECK(hosted->Job().thrustBps == World::kFullThrustBps);
	}

	// Its owner's thrust, which its journey flies.
	{
		const auto hosted = chosen(nothing, 2500);
		const World::Job &job = hosted->Job();
		CHECK(job.phase == World::Phase::ToDestination);
		CHECK(job.thrustBps == 2500);
		const auto &drive =
		    hosted->world.Registry().get<const Manifest::Space::CruiseDrive>(hosted->Ship("Ship1"));
		REQUIRE(drive.profile);
		REQUIRE(drive.profile->thrustShare);
		CHECK(*drive.profile->thrustShare == doctest::Approx(0.25));
	}

	// Reaction mass dear, at 12 credits a kilogram, slower is worth more an hour, still a trade.
	{
		const auto hosted = chosen(
		    [](Hosted &on, entt::entity)
		    {
			    on.world.Registry().emplace<World::Paid>(
			        on.Find(Kind::Company, "Company1"),
			        std::vector<World::PaidPrice>{
			            {on.content.tuning.fuel.reactionMassItemId, 12'000'000}});
		    },
		    0);
		CHECK(hosted->Job().phase == World::Phase::ToDestination);
		CHECK(hosted->Job().thrustBps < World::kFullThrustBps);
		CHECK(hosted->Job().estimate > 0);
	}

	// Its tanks nearly dry and not refuelled, no thrust listed reaches, so it flies at the most they
	// allow, and its journey is accepted; held to full thrust, it has no trade.
	const auto dry = [](Hosted &on, entt::entity ship)
	{ on.world.Registry().get<World::Fuel>(ship).reactionMass = 15.0; };
	{
		const auto hosted = chosen(dry, 0);
		const World::Job &job = hosted->Job();
		CHECK(job.phase == World::Phase::ToDestination);
		CHECK(job.thrustBps < 1000);
		CHECK(hosted->world.Registry().all_of<World::Journey>(hosted->Ship("Ship1")));
		CHECK(
		    hosted->world.Registry().get<const World::Fuel>(hosted->Ship("Ship1")).reactionMass >= 0.0);
	}
	{
		const auto hosted = chosen(dry, World::kFullThrustBps);
		CHECK(hosted->Job().phase == World::Phase::Blocked);
		CHECK(hosted->Job().blockage == World::Blockage::NoTrade);
	}
}


TEST_CASE("A policy overrides where the hours saved are worth more than the fine, and it can pay it")
{
	// The starter's torch kept 100,000 km from stations and people, as the pulse drive is.
	struct Flown
	{
		World::Journey journey;
		World::Job job;
		std::int64_t balance{0};
	};
	const auto flown = [](std::int64_t fine, std::int64_t credits)
	{
		Manifest::Content::ContentSet content = Scenario("trading");
		Manifest::Content::DriveDefinition &torch = content.driveClasses.at("DriveTorch");
		torch.exclusionRadius = 1.0e8;
		torch.bodyExclusionRadius = 1.0e8;
		torch.override = {fine, 0.0, 0.0};
		Hosted hosted{content};
		REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
		hosted.Fund("Company1", credits);
		REQUIRE(hosted.SetPolicy(kAda, {"Ship1", true, 0, 0}) == Result::Succeeded);
		REQUIRE(hosted.Job().phase == World::Phase::ToDestination);
		CHECK_FALSE(
		    hosted.world.Registry().all_of<World::Debts>(hosted.Find(Kind::Company, "Company1")));
		return Flown{
		    hosted.world.Registry().get<const World::Journey>(hosted.Ship("Ship1")), hosted.Job(),
		    hosted.Balance("Company1")};
	};

	// Two totes of copper making 2,424 less 63 a tote to load and to unload them (L49): the fine
	// charged to the lot, its hours worth more than 300 credits and less than 1,000.
	const Flown overriding = flown(300, 25'000);
	CHECK(overriding.job.estimate == 2424 - 252);
	CHECK(overriding.journey.override);
	CHECK(overriding.journey.fine == 300);
	CHECK(overriding.job.charges == 100 + 300);
	const Flown crossing = flown(1000, 25'000);
	CHECK(crossing.job.estimate == 2424 - 252);
	CHECK_FALSE(crossing.journey.override);
	CHECK(crossing.job.charges == 100);

	// The same lot and the 300, with too little left once it is bought to pay them.
	const Flown poor = flown(300, 17'650);
	CHECK(poor.job.totes == overriding.job.totes);
	CHECK(poor.job.itemId == overriding.job.itemId);
	CHECK(poor.job.destinationId == overriding.job.destinationId);
	CHECK(poor.balance < 300);
	CHECK_FALSE(poor.journey.override);
}


TEST_CASE("Past the grace, a ship's cargo is sold tote by tote at the live bids for its arrears")
{
	// Phestos's broker with little to bid with, for a few totes of furs and soap, and arrears that
	// stand a day.
	Manifest::Content::ContentSet content = Scenario("trading");
	content.tuning.brokers.treasury = 70'000;
	content.tuning.charges.seizureGraceDays = 1;
	const std::string phestos = "VenueKaupangr";
	const std::uint64_t day = std::uint64_t{60} * 86'400;

	// Ada's ship docked at Phestos with the totes of furs, ten for her job, and of soap, her account
	// empty and owing what is given since now; Bea directs Phestos's operator, whose fees are 0.
	const auto owing = [&](Hosted &hosted, std::int64_t owed, std::vector<World::Lot> lots)
	{
		REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
		hosted.Lot(10, 1000);
		entt::registry &registry = hosted.world.Registry();
		registry.get<World::Cargo>(hosted.Ship("Ship1")).lots = std::move(lots);
		registry.get<World::Account>(hosted.Find(Kind::CompanyAccount, "Company1")).balance = 0;
		registry
		    .get<World::Organisation>(hosted.Find(Kind::Organisation, "OrganisationAlbaPortAuthority"))
		    .principalId = "Bea";
		World::Fees &fees = registry.get<World::Fees>(hosted.Find(Kind::Market, phestos));
		for (World::ClassFees &fee : fees.classes)
			fee.berthPerHour = 0;
		fees.berthPerOccupantHour = 0;
		fees.arrearsRateBps = 0;
		registry.emplace<World::Arrears>(hosted.Ship("Ship1"), owed, 0, hosted.world.Clock().Step());
	};
	const auto lots = [](Hosted &hosted)
	{ return hosted.world.Registry().get<const World::Cargo>(hosted.Ship("Ship1")).lots; };

	// The live bids at Phestos as the seizure's step begins, a tote's net at each and its totes, once
	// Phestos's employer has sold its broker two days of furs.
	const auto bids = [&](Hosted &hosted, std::string_view item)
	{
		std::vector<std::pair<std::int64_t, std::uint64_t>> nets;
		for (const World::Level &level : hosted.Line("Ada", phestos, item).bids)
			nets.emplace_back(hosted.NetPerTote(level.price, item), level.totes);
		return nets;
	};
	const auto owe = [](Hosted &hosted, std::int64_t owed)
	{ hosted.world.Registry().get<World::Arrears>(hosted.Ship("Ship1")).owed = owed; };

	// Not as the first day ends, less than a day after they began; as the second does, furs a tote at
	// a time until their proceeds cover what is owed, which they pay, the job's lot sharing it: three
	// totes, all from the bids' first level, for a little over two.
	const std::vector<World::Lot> held{{"ItemFurs", 10}, {"ItemSoap", 2}};
	Hosted forwarded{content};
	owing(forwarded, 1, held);
	forwarded.PassTo(day);
	CHECK(lots(forwarded) == held);
	CHECK(forwarded.world.Registry().all_of<World::Arrears>(forwarded.Ship("Ship1")));
	forwarded.PassTo(2 * day - 1);
	const auto [furs, first] = bids(forwarded, "ItemFurs").front();
	REQUIRE(first >= 3);
	owe(forwarded, 2 * furs + 1);
	forwarded.PassTo(2 * day);
	CHECK(lots(forwarded) == std::vector<World::Lot>{{"ItemFurs", 7}, {"ItemSoap", 2}});
	CHECK_FALSE(forwarded.world.Registry().all_of<World::Arrears>(forwarded.Ship("Ship1")));
	CHECK(forwarded.Balance("Company1") == 3 * furs - (2 * furs + 1));
	CHECK(forwarded.Resting("Company1") == 0);
	const World::Job &job = forwarded.Job();
	CHECK(job.totes == 7);
	CHECK(job.cost == 700);
	CHECK(job.phase == World::Phase::Selling);

	// To the same bytes as stepping the hour before the seizure and its step.
	Hosted stepped{content};
	owing(stepped, 1, held);
	stepped.PassTo(2 * day - 3600);
	while (stepped.world.Clock().Step() < 2 * day - 1)
		stepped.world.Step();
	owe(stepped, 2 * furs + 1);
	stepped.world.Step();
	CHECK(stepped.world.Save() == forwarded.world.Save());

	// Owing more than the bids take: every level of the furs, then of the soap, and the proceeds paid;
	// then as many furs to auction as cover the rest at the least bid, what is over loaded back. The
	// job's three totes of the furs go, and with no lot it chooses again.
	Hosted unpaid{content};
	owing(unpaid, 80'000, {{"ItemFurs", 150}, {"ItemSoap", 10}});
	unpaid.Job().totes = 3;
	unpaid.Job().cost = 300;
	unpaid.PassTo(2 * day - 1);
	std::int64_t proceeds = 0;
	std::map<std::string, std::uint64_t> taken;
	for (const std::string item : {"ItemFurs", "ItemSoap"})
		for (const auto &[net, totes] : bids(unpaid, item))
		{
			proceeds += net * static_cast<std::int64_t>(totes);
			taken[item] += totes;
		}
	unpaid.PassTo(2 * day);
	const std::vector<World::Lot> left = lots(unpaid);
	REQUIRE(left.size() == 2);
	const entt::entity sale = unpaid.Find(Kind::Auction, "Auction1");
	const World::Auction auction = unpaid.world.Registry().get<const World::Auction>(sale);
	CHECK(auction.debtorId == "Company1");
	CHECK(auction.shipId == "Ship1");
	CHECK(auction.itemId == "ItemFurs");
	CHECK(left[0] == World::Lot{"ItemFurs", 150 - taken["ItemFurs"] - auction.totes});
	CHECK(left[1] == World::Lot{"ItemSoap", 10 - taken["ItemSoap"]});
	CHECK(taken["ItemSoap"] > 0);
	for (const auto [entity, order] : unpaid.world.Registry().view<const World::Order>().each())
		CHECK_FALSE(
		    (order.venueId == phestos && order.side == World::Side::Buy &&
		     (order.itemId == "ItemFurs" || order.itemId == "ItemSoap")));
	const World::Arrears *pArrears =
	    unpaid.world.Registry().try_get<const World::Arrears>(unpaid.Ship("Ship1"));
	REQUIRE(pArrears);
	const std::int64_t owed = pArrears->owed;
	CHECK(owed == 80'000 - proceeds);
	CHECK(auction.least >= owed);
	CHECK(auction.least - auction.least / static_cast<std::int64_t>(auction.totes) - 1 < owed);
	CHECK(unpaid.Balance("Company1") == 0);
	CHECK(unpaid.Resting("Company1") == 0);
	CHECK(unpaid.Job() == World::Job{});

	// Promised in full, no more is seized the next day; bought, the auction pays the arrears as it
	// closes, and the company what is over.
	unpaid.PassTo(3 * day);
	CHECK(lots(unpaid) == left);
	CHECK(unpaid.identities.Find(Kind::Auction, "Auction2") == entt::null);
	REQUIRE(unpaid.Provision("Bea") == Result::Succeeded);
	unpaid.world.Registry().get<World::Account>(unpaid.Find(Kind::CompanyAccount, "Company2")).balance =
	    auction.least;
	REQUIRE(
	    unpaid.Run(
	        {Manifest::Command::ActorKind::Principal, "Bea"}, Manifest::Trade::kBidAuction,
	        Manifest::Trade::kVersion,
	        Manifest::Trade::BidAuction{"Auction1", auction.least}) == Result::Succeeded);
	unpaid.PassTo(5 * day);
	CHECK_FALSE(unpaid.world.Registry().all_of<World::Arrears>(unpaid.Ship("Ship1")));
	CHECK(unpaid.Balance("Company1") == auction.least - owed);
	CHECK(unpaid.Balance("Company2") == 0);
}


TEST_CASE("A scenario's NPC traders start provisioned, the world's own, their jobs trading")
{
	Manifest::Content::ContentSet content = Scenario("trading");
	content.scenarios.at(content.scenario).traders = {{"Nia", "Nia", "Nia Freight"}};
	Hosted hosted{content};
	const entt::registry &registry = hosted.world.Registry();
	const entt::entity nia = hosted.Find(Kind::Principal, "Nia");
	CHECK(registry.get<World::Principal>(nia).npc);
	CHECK(registry.get<World::Ship>(hosted.Ship("Ship1")).displayName == "Nia Freight 1");
	CHECK(
	    registry.get<World::Policy>(hosted.Ship("Ship1")) ==
	    World::Policy{true, 0, 0, 0, true, BotMarginBps(1), 0, true});
	CHECK(hosted.Job().phase == World::Phase::Choosing);

	// A player provisioned beside it is not the world's.
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	const entt::entity ada = hosted.Find(Kind::Principal, "Ada");
	CHECK_FALSE(registry.get<World::Principal>(ada).npc);

	// Docked, it sees Kaupangr's market live from the first step, and sets off with a lot from there.
	hosted.StepTo(3600);
	const World::Job &job = hosted.Job();
	CHECK(job.phase == World::Phase::ToDestination);
	CHECK(job.sourceId == "VenueKaupangr");
	CHECK(job.estimate > 0);
	CHECK(registry.get<World::Journey>(hosted.Ship("Ship1")).venueId == job.destinationId);

	// Traders the starter cannot take, which the content's check refuses, refuse the world too.
	content.scenarios.at(content.scenario).venues[0].lifeSupportCapacity = 4;
	content.scenarios.at(content.scenario).traders = {
	    {"Nia", "Nia", "Co"},
	    {"Oto", "Oto", "Co"},
	    {"Pim", "Pim", "Co"},
	    {"Quy", "Quy", "Co"},
	    {"Rua", "Rua", "Co"}};
	CHECK_THROWS_AS(Hosted{content}, std::runtime_error);

	// And a trader's company the provisioning's name checks refuse.
	content.scenarios.at(content.scenario).traders = {{"Nia", "Nia", ""}};
	CHECK_THROWS_AS(Hosted{content}, std::runtime_error);
}

TEST_CASE(
    "A deleted player's company passes to the AI: theirs the world's own, ships on autopilot, polity "
    "AI-run")
{
	Hosted hosted{Scenario("governance")};
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	entt::registry &registry = hosted.world.Registry();
	World::Organisation &council = registry.get<World::Organisation>(
	    hosted.Find(Kind::Organisation, "OrganisationGlaukosEastCouncil"));
	council.principalId = "Ada";
	CHECK(hosted.Run(kHost, kRetire, kVersion, Retire{"Nobody"}) == Result::UnknownTarget);
	CHECK(hosted.Run(kHost, kRetire, kVersion, Retire{"Ada"}) == Result::Succeeded);
	CHECK(registry.get<World::Principal>(hosted.Find(Kind::Principal, "Ada")).npc);
	const World::Policy &policy = registry.get<World::Policy>(hosted.Ship("Ship1"));
	CHECK(policy == World::Policy{true, 0, 0, 0, true, BotMarginBps(1), 0, true});
	CHECK(council.principalId.empty());

	// Again, nothing changes.
	CHECK(hosted.Run(kHost, kRetire, kVersion, Retire{"Ada"}) == Result::Succeeded);
	CHECK(registry.get<World::Policy>(hosted.Ship("Ship1")) == policy);
}


TEST_CASE(
    "In a scenario with lending each NPC company lends one region, the poorest no other NPC lends")
{
	const std::string poorest = "RegionPhestosVale";
	const std::string poorer = "RegionBriseisCoast";
	Manifest::Content::ContentSet content = Scenario("trading");
	const auto lines = [&](Hosted &hosted)
	{
		// Provisioned as players and made the world's own, but Ada, their ships idle; every region's
		// households rich but two.
		entt::registry &registry = hosted.world.Registry();
		for (const std::string principal : {"Nia", "Ada", "Oto"})
		{
			REQUIRE(hosted.Provision(principal) == Result::Succeeded);
			registry.get<World::Principal>(hosted.Find(Kind::Principal, principal)).npc =
			    principal != "Ada";
		}
		const auto day = static_cast<std::uint64_t>(std::round(86'400.0 / hosted.world.FixedStep()));
		hosted.PassTo(day - 1);
		for (const auto [entity, identity, region] :
		     registry.view<const World::Identity, const World::Region>().each())
			registry.get<World::Account>(hosted.Find(Kind::HouseholdAccount, identity.id)).balance =
			    identity.id == poorest  ? 0
			    : identity.id == poorer ? 100'000'000
			                            : 10'000'000'000;
		hosted.PassTo(3 * day);
		std::map<std::string, std::vector<World::CreditLine>> found;
		for (const auto [entity, identity, borrowing] :
		     registry.view<const World::Identity, const World::Borrowing>().each())
			found.emplace(identity.id, borrowing.lines);
		return found;
	};

	// One each, by the company's order, and no second region the days after; a tenth of what each
	// holds.
	Hosted hosted{content};
	const auto lent = lines(hosted);
	REQUIRE(lent.size() == 2);
	for (const auto &[regionId, companyId] :
	     {std::pair{poorest, std::string{"Company1"}}, std::pair{poorer, std::string{"Company3"}}})
	{
		CAPTURE(regionId);
		REQUIRE(lent.contains(regionId));
		REQUIRE(lent.at(regionId).size() == 1);
		const World::CreditLine &line = lent.at(regionId).front();
		CHECK(line.companyId == companyId);
		CHECK(line.limit == line.owed + hosted.Balance(companyId) / 10);
		CHECK(line.rateBps == content.tuning.charges.arrearsRateBps);
	}

	content.scenarios.at(content.scenario).lending = false;
	Hosted without{content};
	CHECK(lines(without).empty());
}


TEST_CASE("An NPC company buys the cheapest region the AI runs at three times its price, and one alone")
{
	// Provisioned as a player and made the world's own, her ship idle, so the days pass over.
	Hosted hosted{Scenario("governance")};
	REQUIRE(hosted.Provision("Nia") == Result::Succeeded);
	entt::registry &registry = hosted.world.Registry();
	registry.get<World::Principal>(hosted.Find(Kind::Principal, "Nia")).npc = true;
	const Actor nia{ActorKind::Principal, "Nia"};
	const auto credits = [&]() -> std::int64_t &
	{ return registry.get<World::Account>(hosted.Find(Kind::CompanyAccount, "Company1")).balance; };
	// The cheapest region to her now, by ID of equals.
	const auto cheapest = [&]
	{
		std::optional<std::pair<std::int64_t, std::string>> least;
		for (const Manifest::Query::RegionView &view :
		     Manifest::Query::Observe(hosted.world, hosted.identities, nia).regions)
			if (view.price)
				least = std::min(
				    least.value_or(std::pair{*view.price, view.regionId}),
				    std::pair{*view.price, view.regionId});
		REQUIRE(least);
		return *least;
	};
	const auto governed = [&] { return World::GovernedBy(registry, hosted.identities, "Nia"); };
	const auto day = static_cast<std::uint64_t>(std::round(86'400.0 / hosted.world.FixedStep()));

	// Short of three times it, she waits.
	hosted.PassTo(day - 1);
	credits() = 2 * cheapest().first;
	hosted.PassTo(day);
	CHECK(governed() == 0);

	// Holding it, she buys it as the day ends, its price into its treasury.
	hosted.PassTo(2 * day - 1);
	const auto [price, regionId] = cheapest();
	credits() = 4 * price;
	const std::int64_t held =
	    registry.get<World::Account>(hosted.Find(Kind::PublicAccount, regionId)).balance;
	hosted.PassTo(2 * day);
	REQUIRE(governed() == 1);
	const std::string &governor =
	    registry.get<World::Region>(hosted.Find(Kind::Region, regionId)).governorId;
	CHECK(
	    registry.get<World::Organisation>(hosted.Find(Kind::Organisation, governor)).principalId ==
	    "Nia");
	// Its wage tax and the day's happiness move the treasury and the price by a few credits too.
	CHECK(
	    std::abs(
	        registry.get<World::Account>(hosted.Find(Kind::PublicAccount, regionId)).balance - held -
	        price) <= price / 100);

	// One region each: rich enough for them all, she buys no more.
	credits() = 100'000'000;
	hosted.PassTo(3 * day);
	CHECK(governed() == 1);
}


namespace
{
constexpr std::string_view kGlaukos = "VenueJorvik";
constexpr std::string_view kCassiopea = "VenueDyflinn";
const std::string kCopper = "RegionGlaukosEast:ProjectBronzeMetallurgy:ItemCopper:1";


// The governance scenario with an NPC trader, Nia, its policy's target 1,000 credits, and Ada
// provisioned beside it, her policy's contracts on and her target 0, both docked at Jorvik
// knowing it alone, so the copper tender, bought and delivered there, is the one either can source,
// and both funded to buy its nine totes. Ada bids in the second step, Nia in the first.
void Contracting(Hosted &hosted, std::int64_t influence = 0)
{
	hosted.Fund("Company1", 200'000);
	hosted.world.Registry().get<World::Policy>(hosted.Ship("Ship1")).targetProfit = 1'000;
	hosted.Forget(kCassiopea);
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	hosted.Fund("Company2", 200'000);
	hosted.Forget(kCassiopea);
	REQUIRE(hosted.SetPolicy(kAda, {"Ship2", true, 0, 0, 0, true, 0, influence}) == Result::Succeeded);
}


// What the copper tender's nine totes cost at Glaukos's asks as Ada knows them, and what the order for
// them holds in escrow, every tote at the deepest.
// What a contract's nine totes cost bought at Glaukos and their most in escrow, each with what the
// warehouses take to load them and to receive them (L49).
struct Copper
{
	std::int64_t cost{0};
	std::int64_t escrow{0};
};


Copper CopperFor(Hosted &hosted)
{
	constexpr std::uint64_t kTotes = 9;
	const int feeBps = hosted.content.tuning.market.listingFeeBps;
	const double units = hosted.UnitsPerTote("ItemCopper");
	Copper copper;
	std::uint64_t owed = kTotes;
	for (const World::Level &level : hosted.Line("Ada", kGlaukos, "ItemCopper").asks)
	{
		const std::uint64_t taken = std::min(owed, level.totes);
		if (taken == 0)
			break;
		const std::int64_t gross =
		    *Manifest::Trade::Cost(level.price, units * static_cast<double>(taken), false);
		copper.cost += gross + *Manifest::Trade::Fee(gross, feeBps);
		copper.escrow =
		    static_cast<std::int64_t>(kTotes) * *Manifest::Trade::PerTote(level.price, units, feeBps);
		owed -= taken;
	}
	REQUIRE(owed == 0);
	const std::int64_t handled = 2 * World::ChargeOf(
	                                     World::BaseWorth(hosted.content, "ItemCopper", kTotes),
	                                     hosted.content.tuning.haulage.handlingBps);
	copper.cost += handled;
	copper.escrow += handled;
	return copper;
}


const Manifest::Content::ContentSet &Governed()
{
	static const Manifest::Content::ContentSet content = []
	{
		Manifest::Content::ContentSet set = Scenario("governance");
		set.scenarios.at(set.scenario).traders = {{"Nia", "Nia", "Nia Freight"}};
		return set;
	}();
	return content;
}
} // namespace


TEST_CASE(
    "A job bids on the tender it can estimate, wins against an NPC's, and delivers what it bought")
{
	Hosted hosted{Governed()};
	Contracting(hosted);
	const entt::registry &registry = hosted.world.Registry();
	const entt::entity tender = hosted.Find(Kind::Tender, kCopper);
	const std::uint64_t close = registry.get<World::Tender>(tender).bidClose;

	// Each bids its cost at Glaukos's asks and its target, Nia's the higher, its job free to trade on.
	CHECK(hosted.Job("Ship2").tenderId.empty());
	CHECK(hosted.Job("Ship1").tenderId.empty());
	const std::int64_t adasTotal =
	    registry.get<World::Bid>(hosted.Find(Kind::Bid, World::BidId(kCopper, "Company2"))).total;
	CHECK(
	    registry.get<World::Bid>(hosted.Find(Kind::Bid, World::BidId(kCopper, "Company1"))).total ==
	    adasTotal + 1'000);
	CHECK(adasTotal <= registry.get<World::Tender>(tender).budget);

	// At the close the award is Ada's; her job, blocked with no trade, takes the contract as it next
	// looks, buys the nine totes at Glaukos, loads them and delivers them there.
	hosted.PassTo(close + 7'200);
	const World::Tender &fulfilled = registry.get<World::Tender>(tender);
	CHECK(fulfilled.state == World::TenderState::Fulfilled);
	CHECK(fulfilled.companyId == "Company2");
	CHECK(fulfilled.price == adasTotal);
	CHECK(fulfilled.delivered == 9);
	CHECK(
	    registry
	        .get<World::Stock>(hosted.Find(Kind::Project, "RegionGlaukosEast:ProjectBronzeMetallurgy"))
	        .holdings == std::vector<World::Holding>{{std::string{kGlaukos}, "ItemCopper", 9, 0}});
	CHECK(registry.get<World::Cargo>(hosted.Ship("Ship2")).lots.empty());
	CHECK(hosted.Job("Ship2").tenderId != kCopper);
	CHECK(hosted.Job("Ship2").totes == 0);
	CHECK(hosted.Job("Ship1").tenderId != kCopper);
}


TEST_CASE("A contract won by a company whose ship is sold is worked by its next ship")
{
	Hosted hosted{Governed()};
	Contracting(hosted);
	hosted.world.Registry()
	    .get<World::Systems>(hosted.Find(Kind::Market, std::string{kGlaukos}))
	    .fitted.push_back({"SkillYardDrydock", 1});
	hosted.Fund("Company2", 260'000);
	namespace Company = Manifest::Company;
	REQUIRE(
	    hosted.Run(
	        kAda, Company::kBuyShip, Company::kVersion,
	        Company::BuyShip{std::string{kGlaukos}, "HullLoneTraderStarter", 60'000}) ==
	    Result::Succeeded);
	const World::Tender &tender =
	    hosted.world.Registry().get<World::Tender>(hosted.Find(Kind::Tender, kCopper));
	hosted.PassTo(tender.bidClose + 1);
	REQUIRE(tender.companyId == "Company2");
	REQUIRE(hosted.Job("Ship2").totes == 0);
	REQUIRE(
	    hosted.Run(kAda, Company::kSellShip, Company::kVersion, Company::SellShip{"Ship2"}) ==
	    Result::Succeeded);
	CHECK(tender.state == World::TenderState::Awarded);
	REQUIRE(hosted.SetPolicy(kAda, {"Ship3", true, 0, 0, 0, true}) == Result::Succeeded);
	hosted.PassTo(hosted.world.Clock().Step() + std::uint64_t{60} * 86'400);
	CHECK(tender.state == World::TenderState::Fulfilled);
	CHECK(tender.companyId == "Company2");
}


TEST_CASE("A job bids on a tender whose order and bond its account just covers, and not a credit short")
{
	constexpr std::int64_t kBondPercent = 7;
	Manifest::Content::ContentSet content = Governed();
	content.tuning.procurement.performanceSecurityRate = static_cast<double>(kBondPercent) / 100.0;
	const auto bidding = [](Hosted &hosted, std::int64_t target, std::int64_t credits)
	{
		hosted.Forget(kCassiopea);
		REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
		hosted.Forget(kCassiopea);
		hosted.Fund("Company2", credits);
		REQUIRE(hosted.SetPolicy(kAda, {"Ship2", true, target, 0, 0, true}) == Result::Succeeded);
		const entt::entity bid = hosted.identities.Find(Kind::Bid, World::BidId(kCopper, "Company2"));
		return bid == entt::null ? 0 : hosted.world.Registry().get<World::Bid>(bid).total;
	};
	Hosted rich{content};
	const std::int64_t spent = bidding(rich, 0, 200'000);
	const Copper copper = CopperFor(rich);
	REQUIRE(spent == copper.cost);
	REQUIRE(copper.escrow > copper.cost);

	// A whole number of hundreds, so that its bond is whole, whose floating-point bond is over it.
	std::int64_t hundreds = (spent + 99) / 100;
	const double rate = content.tuning.procurement.performanceSecurityRate;
	while (std::ceil(static_cast<double>(hundreds * 100) * rate) ==
	       static_cast<double>(hundreds * kBondPercent))
		++hundreds;
	const std::int64_t total = hundreds * 100;
	const std::int64_t bond = hundreds * kBondPercent;
	Hosted exact{content};
	CHECK(bidding(exact, total - spent, copper.escrow + bond) == total);
	Hosted shy{content};
	CHECK(bidding(shy, total - spent, copper.escrow + bond - 1) == 0);

	exact.PassTo(
	    exact.world.Registry().get<World::Tender>(exact.Find(Kind::Tender, kCopper)).bidClose + 1);
	const World::Tender &tender =
	    exact.world.Registry().get<World::Tender>(exact.Find(Kind::Tender, kCopper));
	CHECK(tender.companyId == "Company2");
	CHECK(tender.bond == bond);
}


TEST_CASE(
    "A job short of its contract's whole order buys what it can, and the rest once that is paid for")
{
	Hosted hosted{Governed()};
	Contracting(hosted);
	const auto tender = [&]() -> const World::Tender &
	{ return hosted.world.Registry().get<World::Tender>(hosted.Find(Kind::Tender, kCopper)); };
	hosted.PassTo(tender().bidClose + 1);
	REQUIRE(tender().companyId == "Company2");
	REQUIRE(tender().delivered == 0);

	// A credit short of the escrow of all nine, though not of what they cost.
	const Copper copper = CopperFor(hosted);
	REQUIRE(copper.escrow > copper.cost);
	hosted.Fund("Company2", copper.escrow - 1);
	hosted.PassTo(hosted.world.Clock().Step() + std::uint64_t{60} * 86'400);
	CHECK(tender().state == World::TenderState::Fulfilled);
	CHECK(hosted.Resting("Company2") == 0);
}


TEST_CASE("A job flies unladen to a tender's own market, and bids what that flight costs")
{
	Manifest::Content::ContentSet content = Governed();
	content.scenarios.at(content.scenario).starterVenue = kCassiopea;
	Hosted hosted{content};
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	hosted.Forget(kCassiopea);
	hosted.Fund("Company2", 200'000);
	entt::registry &registry = hosted.world.Registry();
	const entt::entity ship = hosted.Ship("Ship2");
	REQUIRE(registry.get<World::Ship>(ship).dockedAt == kCassiopea);
	registry.emplace_or_replace<World::Refuel>(ship, false);
	registry.emplace<World::Paid>(
	    hosted.Find(Kind::Company, "Company2"),
	    std::vector<World::PaidPrice>{{content.tuning.fuel.reactionMassItemId, 1'000'000}});
	REQUIRE(
	    hosted.SetPolicy(kAda, {"Ship2", true, 0, 0, World::kFullThrustBps, true}) ==
	    Result::Succeeded);
	const entt::entity bid = hosted.identities.Find(Kind::Bid, World::BidId(kCopper, "Company2"));
	const Route flown = EstimateRoute(
	    registry, hosted.identities, content, ship, hosted.world.Clock().Now(), {},
	    std::string{kGlaukos}, World::kFullThrustBps, 0.0);
	REQUIRE(bid != entt::null);
	CHECK(registry.get<World::Bid>(bid).total == CopperFor(hosted).cost + flown.charges);
}


TEST_CASE("A job pays influence on a bid only from its policy's allowance, and only where it can sway")
{
	const auto bidOf = [](Hosted &hosted, const std::string &companyId)
	{
		return hosted.world.Registry().get<World::Bid>(
		    hosted.Find(Kind::Bid, World::BidId(kCopper, companyId)));
	};
	const auto credits = [](Hosted &hosted)
	{
		return hosted.world.Registry()
		    .get<World::Account>(hosted.Find(Kind::CompanyAccount, "Company2"))
		    .balance;
	};

	// No allowance, the default, pays nothing, though Glaukos East's government can be swayed.
	Hosted clean{Governed()};
	Contracting(clean);
	CHECK(bidOf(clean, "Company2").influence == 0);
	CHECK(bidOf(clean, "Company1").influence == 0);

	Hosted paying{Governed()};
	Contracting(paying, 500);
	CHECK(bidOf(paying, "Company2").influence == 500);
	CHECK(bidOf(paying, "Company2").total == bidOf(clean, "Company2").total);
	CHECK(credits(paying) == credits(clean) - 500);

	// A government with no corruption is not paid.
	Hosted honest{Governed()};
	honest.world.Registry()
	    .get<World::Region>(honest.Find(Kind::Region, "RegionGlaukosEast"))
	    .corruption = 0.0;
	Contracting(honest, 500);
	CHECK(bidOf(honest, "Company2").influence == 0);
	CHECK(honest.SetPolicy(kAda, {"Ship2", true, 0, 0, 0, true, 0, -1}) == Result::InvalidQuantity);
}


TEST_CASE("A contract's award, buying and delivery passed over leave the bytes stepping does")
{
	Hosted stepped{Governed()};
	Hosted passed{Governed()};
	Contracting(stepped);
	Contracting(passed);
	const std::uint64_t close =
	    stepped.world.Registry().get<World::Tender>(stepped.Find(Kind::Tender, kCopper)).bidClose;
	stepped.PassTo(close - 50);
	stepped.StepTo(close + 7'200);
	passed.PassTo(close + 7'200);
	CHECK(
	    stepped.world.Registry().get<World::Tender>(stepped.Find(Kind::Tender, kCopper)).state ==
	    World::TenderState::Fulfilled);
	CHECK(passed.world.StateHash() == stepped.world.StateHash());
}


TEST_CASE("A company bids on no more tenders at once than it has ships, and trades meanwhile")
{
	Hosted hosted{Governed()};
	Contracting(hosted);
	const auto bids = [&hosted]
	{
		std::size_t count = 0;
		for (const auto [entity, bid] : hosted.world.Registry().view<const World::Bid>().each())
			count += bid.companyId == "Company2" ? 1 : 0;
		return count;
	};
	REQUIRE(bids() == 1);

	// The tender's twin, which the job could as well supply, looked at again at each economic turn.
	World::Tender twin = hosted.world.Registry().get<World::Tender>(hosted.Find(Kind::Tender, kCopper));
	const entt::entity second =
	    hosted.identities.Create(hosted.world.Registry(), Kind::Tender, kCopper + "1");
	hosted.world.Registry().emplace<World::Tender>(second, twin);
	hosted.StepTo(hosted.world.Clock().Step() + 7'200);
	CHECK(bids() == 1);
}


TEST_CASE("A contract the job could not deliver within its window is not bid on")
{
	// Every AI tender a day to deliver in, and the cheapest source a week's flight from the tender.
	Manifest::Content::ContentSet content = Governed();
	content.tuning.procurement.aiDeliveryDays = 1;
	Hosted hosted{content};
	REQUIRE(
	    hosted.SetPolicy(Actor{ActorKind::Principal, "Nia"}, {"Ship1", false, 0, 0, 0, false}) ==
	    Result::Succeeded);
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	hosted.Forget(kGlaukos);
	hosted.Fund("Company2", 200'000);
	REQUIRE(hosted.SetPolicy(kAda, {"Ship2", true, 0, 0, 0, true}) == Result::Succeeded);

	// Once it bid, won and defaulted, forfeiting its bond.
	CHECK(hosted.identities.Find(Kind::Bid, World::BidId(kCopper, "Company2")) == entt::null);
}


TEST_CASE("A job bids on a tender only once the pause before a bid has passed since it was published")
{
	constexpr std::uint64_t kBidding = 2'160;
	constexpr std::uint64_t kTurn = 3'600;
	Manifest::Content::ContentSet content = Governed();
	content.tuning.autopilot.players.biddingHours = 0.01;
	Hosted hosted{content};
	Contracting(hosted);
	const auto bid = [&hosted]
	{ return hosted.identities.Find(Kind::Bid, World::BidId(kCopper, "Company2")) != entt::null; };
	CHECK_FALSE(bid());
	const std::uint64_t published =
	    hosted.world.Registry().get<World::Tender>(hosted.Find(Kind::Tender, kCopper)).published;
	hosted.StepTo(published + kBidding - 1);
	CHECK_FALSE(bid());

	// Its job, blocked with no trade, looks again at the next turn's last step.
	hosted.StepTo(published + kBidding + kTurn + 1);
	CHECK(bid());
}


TEST_CASE("Pellets of a job's lot opened for its magazine leave the lot, which then sells whole")
{
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	REQUIRE(hosted.SetPolicy(kAda, {"Ship1", false, 0, 0}) == Result::Succeeded);
	entt::registry &registry = hosted.world.Registry();
	const entt::entity ship = hosted.Ship("Ship1");
	const std::string destination = "VenueThingvellir";

	// Fixture bootstrap: a magazine part spent, and a job carrying two totes of pellets to sell.
	registry.get<World::Fuel>(ship).pellets = 2.5;
	registry.get<World::Cargo>(ship).lots = {{"ItemFusionPellets", 2}};
	World::Job &job = hosted.Job();
	job.phase = World::Phase::ToDestination;
	job.itemId = "ItemFusionPellets";
	job.sourceId = "VenueKaupangr";
	job.destinationId = destination;
	job.totes = 2;
	job.cost = 20'000;
	REQUIRE(
	    hosted.Run(
	        kAda, Manifest::Travel::kTravel, Manifest::Travel::kVersion,
	        Manifest::Travel::Travel{"Ship1", destination, 10'000, 1'000}) == Result::Succeeded);

	// Refuelled as it left: a tote opened for the magazine, the lot and its cost one tote less.
	const World::Cargo &cargo = registry.get<World::Cargo>(ship);
	REQUIRE(cargo.lots.size() == 1);
	CHECK(cargo.lots[0].totes == 1);
	CHECK(hosted.Job().totes == 1);
	CHECK(hosted.Job().cost == 10'000);
	for (int calls = 0; calls < 100'000 && !registry.get<World::Journey>(ship).Ended(); ++calls)
		hosted.world.FastForward(hosted.world.Clock().Step() + 3'600);
	REQUIRE(registry.get<World::Journey>(ship).leg == World::Leg::Arrived);

	// Once it tried to unload the two totes it no longer held, refused at every retry.
	REQUIRE(hosted.SetPolicy(kAda, {"Ship1", true, 0, 100'000}) == Result::Succeeded);
	const bool refused = hosted.Job().phase == World::Phase::Blocked &&
	                     hosted.Job().blockage == World::Blockage::Refused;
	CHECK_FALSE(refused);
}


TEST_CASE(
    "A policy whose departure opens its lot's last tote for the magazine chooses after the journey")
{
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	REQUIRE(hosted.SetPolicy(kAda, {"Ship1", false, 0, 0}) == Result::Succeeded);
	entt::registry &registry = hosted.world.Registry();
	const entt::entity ship = hosted.Ship("Ship1");

	// Fixture bootstrap: a magazine part spent, and a job choosing where to sell its one tote of
	// pellets.
	registry.get<World::Fuel>(ship).pellets = 2.5;
	registry.get<World::Cargo>(ship).lots = {{"ItemFusionPellets", 1}};
	World::Job &job = hosted.Job();
	job.itemId = "ItemFusionPellets";
	job.sourceId = "VenueKaupangr";
	job.totes = 1;
	job.cost = 1;
	REQUIRE(hosted.SetPolicy(kAda, {"Ship1", true, 0, 0}) == Result::Succeeded);
	hosted.world.Step();

	// Refuelled as it left, the tote opened: the job has no lot, and waits out the journey it started.
	const auto *pJourney = registry.try_get<const World::Journey>(ship);
	REQUIRE(pJourney != nullptr);
	REQUIRE_FALSE(pJourney->Ended());
	CHECK(registry.get<const World::Cargo>(ship).lots.empty());
	CHECK(hosted.Job() == World::Job{});
	CHECK_FALSE(World::Broken(hosted.Job()));
	hosted.world.Step();
	CHECK(hosted.Job() == World::Job{});

	// Saved and loaded under way.
	Hosted loaded;
	loaded.world.Load(hosted.world.Save());
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
}


TEST_CASE("A lot unloaded by hand while its policy is off leaves the job, all of it or part")
{
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	REQUIRE(hosted.SetPolicy(kAda, {"Ship1", false, 0, 0}) == Result::Succeeded);
	entt::registry &registry = hosted.world.Registry();
	const entt::entity ship = hosted.Ship("Ship1");
	const std::string venueId = registry.get<const World::Ship>(ship).dockedAt;
	REQUIRE_FALSE(venueId.empty());

	// Fixture bootstrap: a job blocked a long while with three totes of tin aboard, and a target no
	// trade makes, so a job left without its lot blocks rather than buys.
	registry.get<World::Cargo>(ship).lots = {{"ItemTin", 3}};
	World::Job &job = hosted.Job();
	job.phase = World::Phase::Blocked;
	job.blockage = World::Blockage::NoTrade;
	job.itemId = "ItemTin";
	job.sourceId = venueId;
	job.totes = 3;
	job.cost = 300;
	job.charges = 30;
	job.blockedSince = hosted.world.Clock().Step();
	job.retry = hosted.world.Clock().Step() + 1'000'000;
	const std::int64_t target = 1'000'000'000;
	const auto unload = [&](std::uint64_t totes)
	{
		REQUIRE(hosted.SetPolicy(kAda, {"Ship1", false, target, 0}) == Result::Succeeded);
		REQUIRE(
		    hosted.Run(
		        kAda, Manifest::Company::kUnload, Manifest::Company::kVersion,
		        Manifest::Company::Move{"Ship1", venueId, "ItemTin", totes}) == Result::Succeeded);
		REQUIRE(hosted.SetPolicy(kAda, {"Ship1", true, target, 0}) == Result::Succeeded);
		hosted.world.Step();
	};

	// A tote unloaded leaves with its share; the job is otherwise as it was.
	unload(1);
	CHECK(hosted.Job().phase == World::Phase::Blocked);
	CHECK(hosted.Job().totes == 2);
	CHECK(hosted.Job().cost == 200);
	CHECK(hosted.Job().charges == 20);

	// The rest unloaded leaves no lot, and the job chooses again.
	unload(2);
	CHECK(hosted.Job().totes == 0);
	CHECK(hosted.Job().cost == 0);
	CHECK(hosted.Job().blockage == World::Blockage::NoTrade);
	CHECK_FALSE(World::Broken(hosted.Job()));
}


// Ada's ship flown to Deeps, which refines pellets, its policy off and its magazine part spent on the
// way; her company funded for tin, Deeps' and Briseis's her only reports.
void ToDeeps(Hosted &hosted)
{
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	REQUIRE(hosted.SetPolicy(kAda, {"Ship1", false, 0, 0}) == Result::Succeeded);
	const entt::registry &registry = hosted.world.Registry();
	const entt::entity ship = hosted.Ship("Ship1");
	REQUIRE(
	    hosted.Run(
	        kAda, Manifest::Travel::kTravel, Manifest::Travel::kVersion,
	        Manifest::Travel::Travel{"Ship1", "VenueHiminbjorg"}) == Result::Succeeded);
	const auto ended = [&] { return registry.get<const World::Journey>(ship).Ended(); };
	const std::uint64_t limit = hosted.world.Clock().Step() + std::uint64_t{60} * 86'400 * 8;
	while (!ended() && hosted.world.Clock().Step() < limit)
		hosted.world.FastForward(limit);
	REQUIRE(registry.get<const World::Ship>(ship).dockedAt == "VenueHiminbjorg");
	hosted.Fund("Company1", 1'000'000);
	for (const char *venueId :
	     {"VenueKaupangr", "VenueThingvellir", "VenueHlidskjalf", "VenueNoatun", "VenueAndvari",
	      "VenueFensalir", "VenueGrimsey", "VenueGimle"})
		hosted.Forget(venueId);
}


TEST_CASE("A policy keeps the hold's room for its magazine's refuel, which tops one under half full up")
{
	Hosted hosted;
	ToDeeps(hosted);
	entt::registry &registry = hosted.world.Registry();
	const entt::entity ship = hosted.Ship("Ship1");
	REQUIRE(registry.get<const World::Fuel>(ship).pellets < 12.5);

	// A magazine hardly spent takes no tote, so a hold with a tote free has it for a trade.
	CHECK(Manifest::Company::PelletTotes(hosted.content.tuning.fuel, 12.5, 12.4, 0.0, 12.5) == 0);
	CHECK(Manifest::Company::PelletTotes(hosted.content.tuning.fuel, 100.0, 60.0, 0.0, 12.5) == 3);
	CHECK(Manifest::Company::PelletTotes(hosted.content.tuning.fuel, 100.0, 45.0, 0.0, 12.5) == 5);
	constexpr double spent = 2.5;
	registry.get<World::Fuel>(ship).pellets = spent;

	// Fixture bootstrap: the hold all but full of water of Ada's own, a tote free. That tote is kept
	// for the pellets the magazine's refuel needs, so no trade fits.
	registry.get<World::Cargo>(ship).lots = {{"ItemDrinkingWater", 159}};
	REQUIRE(hosted.SetPolicy(kAda, {"Ship1", true, 0, 0}) == Result::Succeeded);
	const World::Job &job = hosted.Job();
	CHECK(job.phase == World::Phase::Blocked);
	CHECK(job.blockage == World::Blockage::NoTrade);

	// Two totes free, its trade, a tote of Deeps' tin to Briseis, takes one.
	registry.get<World::Cargo>(ship).lots = {{"ItemDrinkingWater", 158}};
	registry.replace<World::Job>(ship);
	hosted.world.Step();
	CHECK(job.itemId == "ItemTin");
	CHECK(job.sourceId == "VenueHiminbjorg");
	CHECK(job.destinationId == "VenueBreidablik");
	CHECK(job.phase == World::Phase::ToDestination);
	CHECK(job.totes == 1);

	// Refuelled as it left: the other tote bought and opened, the magazine topped up to the brim
	// before the leg's burn, and what it had no room for left in the opened tote.
	const World::Cargo &cargo = registry.get<const World::Cargo>(ship);
	CHECK(cargo.lots == std::vector<World::Lot>{{"ItemDrinkingWater", 158}, {"ItemTin", 1}});
	REQUIRE(cargo.opened.size() == 1);
	CHECK(cargo.opened[0].itemId == "ItemFusionPellets");
	CHECK(cargo.opened[0].quantity == doctest::Approx(spent));
	CHECK(job.pelletKilograms > 0.0);
	CHECK(registry.get<const World::Fuel>(ship).pellets + job.pelletKilograms == doctest::Approx(12.5));
}


TEST_CASE("Its hold full of a lot, a policy estimates a refuel at the pellets the hold can take")
{
	Hosted hosted;
	ToDeeps(hosted);
	entt::registry &registry = hosted.world.Registry();
	const entt::entity ship = hosted.Ship("Ship1");
	const auto fuelled = [&]
	{
		return EstimateRoute(
		           registry, hosted.identities, hosted.content, ship, hosted.world.Clock().Now(), {},
		           "VenueBreidablik", 2500, 0.0)
		    .fuelled;
	};

	// Fixture bootstrap: the magazine all but dry, and the hold as a partial sale leaves it, the lot's
	// unsold totes loaded back to fill it.
	registry.get<World::Fuel>(ship).pellets = 0.01;
	hosted.Lot(160, 16'000);
	REQUIRE(hosted.Line("Ada", "VenueHiminbjorg", "ItemFusionPellets").asks.size() > 0);

	// Deeps sells pellets, but with no room for a tote of them the leg to Briseis is estimated on what
	// the magazine holds; a tote's room, and it is estimated refuelled.
	CHECK_FALSE(fuelled());
	registry.get<World::Cargo>(ship).lots = {{"ItemFurs", 159}};
	CHECK(fuelled());
}


TEST_CASE("A job fills its ship's tanks and changes its cartridges where it is docked, once half spent")
{
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	auto &lifeSupport = hosted.world.Registry().get<World::LifeSupport>(hosted.Ship("Ship1"));
	const World::LifeSupport full = lifeSupport;

	// Over half of each left, it buys none.
	lifeSupport.tanks.front() = 0.0;
	lifeSupport.cartridges.front() *= 0.6;
	const double scrubbing = lifeSupport.cartridges.front();
	const std::int64_t before = hosted.Balance("Company1");
	REQUIRE(hosted.SetPolicy(kAda, {"Ship1", true, 0, 0}) == Result::Succeeded);
	hosted.world.Step();
	CHECK(lifeSupport.tanks.front() == 0.0);
	CHECK(lifeSupport.cartridges.front() == doctest::Approx(scrubbing));
	REQUIRE(hosted.SetPolicy(kAda, {"Ship1", false, 0, 0}) == Result::Succeeded);

	Hosted low;
	REQUIRE(low.Provision("Ada") == Result::Succeeded);
	auto &spent = low.world.Registry().get<World::LifeSupport>(low.Ship("Ship1"));
	std::ranges::fill(spent.tanks, 1.0);
	spent.cartridges.front() = 2.0;
	REQUIRE(low.SetPolicy(kAda, {"Ship1", true, 0, 0}) == Result::Succeeded);
	low.world.Step();
	CHECK(spent.cartridges.front() == doctest::Approx(full.cartridges.front()).epsilon(1.0e-3));
	double oxygen = 0.0;
	double most = 0.0;
	for (std::size_t at = 0; at < full.tanks.size(); ++at)
	{
		oxygen += spent.tanks[at];
		most += full.tanks[at];
	}
	CHECK(oxygen == doctest::Approx(most).epsilon(1.0e-3));
	CHECK(low.Balance("Company1") < before);
}


TEST_CASE("A route's air lasts with a margin where both its goods are on sale, and a reserve where not")
{
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	const entt::entity ship = hosted.Ship("Ship1");
	auto &lifeSupport = hosted.world.Registry().get<World::LifeSupport>(ship);
	const auto route = [&]
	{
		return EstimateRoute(
		    hosted.world.Registry(), hosted.identities, hosted.content, ship,
		    hosted.world.Clock().Now(), "", "VenueBreidablik", World::kFullThrustBps, 0.0);
	};
	const double needed = route().seconds / 86'400.0;
	CHECK(route().airLasts);

	// The starter's one occupant breathes a kilogram a day.
	const auto holding = [&](double days)
	{
		std::ranges::fill(lifeSupport.tanks, 0.0);
		for (double &tank : lifeSupport.tanks)
		{
			tank = std::min(days, 10.0);
			days -= tank;
		}
		return route().airLasts;
	};
	CHECK_FALSE(holding(needed + 0.9));
	CHECK(holding(needed + 1.1));
	hosted.Forget("VenueBreidablik");
	CHECK_FALSE(holding(needed + 5.9));
	CHECK(holding(needed + 6.1));

	// Its scrubbing alike.
	lifeSupport.cartridges.front() = needed + 5.9;
	CHECK_FALSE(route().airLasts);
}


TEST_CASE("A job whose ship's air would not last any trip stays where it is docked, and is not rescued")
{
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	auto &lifeSupport = hosted.world.Registry().get<World::LifeSupport>(hosted.Ship("Ship1"));
	std::ranges::fill(lifeSupport.tanks, 0.0);

	// Without the credits for a tote of oxygen it buys none, so it stays.
	hosted.Fund("Company1", 5);
	REQUIRE(hosted.SetPolicy(kAda, {"Ship1", true, 0, 0}) == Result::Succeeded);
	for (int step = 0; step < 600; ++step)
		hosted.world.Step();
	CHECK_FALSE(hosted.world.Registry().get<World::Ship>(hosted.Ship("Ship1")).dockedAt.empty());

	// With them it breathes again.
	hosted.Fund("Company1", 25'000);
	const std::uint64_t day = hosted.world.Clock().Step() + 24 * 60 * 60 * 60;
	hosted.PassTo(day);
	CHECK(lifeSupport.tanks.back() > 0.0);
}


TEST_CASE("A job with no pellets and none it can buy has fuel brought, and trades on")
{
	Manifest::Content::ContentSet content = Scenario("trading");
	std::int64_t credits = 25'000;
	bool calls = true;
	SUBCASE("None sold where it is docked")
	{
	}
	SUBCASE("Sold there, for more than its company has to spare")
	{
		content = Manifest::Test::Scenario("trading");
		credits = 12'000;
	}
	SUBCASE("Sold there, and bought")
	{
		content = Manifest::Test::Scenario("trading");
		calls = false;
	}
	Hosted hosted{content};
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	const entt::entity ship = hosted.Ship("Ship1");
	entt::registry &registry = hosted.world.Registry();
	registry.get<World::Account>(hosted.Find(Kind::CompanyAccount, "Company1")).balance = credits;
	registry.get<World::Fuel>(ship).pellets = 0.0;
	int called = 0;
	const auto count = [&]
	{
		for (const Jettison::Sim::SimEvent &raised : hosted.world.Events().Take())
			if (const auto *pActivity = raised.event.try_cast<World::Activity>())
				called += pActivity->what == "fuel-call" ? 1 : 0;
	};
	REQUIRE(hosted.SetPolicy(kAda, {"Ship1", true, 0, 0}) == Result::Succeeded);
	count();
	const std::uint64_t until = hosted.world.Clock().Step() + std::uint64_t{2} * 60 * 60 * 60;
	while (!registry.all_of<World::Journey>(ship) && hosted.world.Clock().Step() < until)
	{
		hosted.world.Step();
		count();
	}
	CHECK(registry.all_of<World::Journey>(ship));
	CHECK(called == (calls ? 1 : 0));
}


TEST_CASE("A ship its tanks hold at its pad looks for a trade each turn without pricing every route")
{
	// Of no fuel call to speak of, which would let it go.
	Manifest::Content::ContentSet content = Scenario("trading");
	content.tuning.rescue.fuelShare = 1e-9;
	Hosted hosted{content};
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	entt::registry &registry = hosted.world.Registry();
	const entt::entity ship = hosted.Ship("Ship1");
	const std::string docked = registry.get<const World::Ship>(ship).dockedAt;
	const std::vector<Manifest::Content::VenueDefinition> &venues =
	    Manifest::Content::SelectedScenario(hosted.content).venues;
	const std::vector<std::uint32_t> &thrusts = hosted.content.tuning.fuel.thrustSharesBps;

	// The pellets left, in kilograms, and the most cruises a look may estimate: none on tanks that
	// cover no burn at all, else one to each other venue at each thrust listed and at the least.
	double pellets = 0.0;
	std::uint64_t most = 0;
	SUBCASE("Dry")
	{
	}
	SUBCASE("With the two grams a burn of the most its tanks could leaves")
	{
		pellets = 0.002;
	}
	SUBCASE("Short of anywhere")
	{
		pellets = 0.004;
		most = (venues.size() - 1) * (thrusts.size() + 1);
	}
	registry.emplace_or_replace<World::Refuel>(ship, false);
	registry.get<World::Fuel>(ship).pellets = pellets;

	// What is not estimated is what the estimate refuses.
	for (const Manifest::Content::VenueDefinition &venue : venues)
		if (venue.venueId != docked)
			for (const std::uint32_t thrustBps : {1U, thrusts.back(), thrusts.front()})
				CHECK_FALSE(EstimateRoute(
				                registry, hosted.identities, hosted.content, ship,
				                hosted.world.Clock().Now(), {}, venue.venueId, thrustBps, 0.0)
				                .fuelled);

	constexpr std::uint64_t kTurns = 5;
	REQUIRE(hosted.SetPolicy(kAda, {"Ship1", true, 0, 0}) == Result::Succeeded);
	const std::uint64_t before = Manifest::Space::CruisesEstimated();
	hosted.PassTo(hosted.world.Clock().Step() + kTurns * 3'600);
	CHECK(hosted.Job().blockage == World::Blockage::NoTrade);
	CHECK(Manifest::Space::CruisesEstimated() - before <= kTurns * most);

	// Its magazine full, it has a trade to make, and weighs it.
	const std::uint64_t fed = Manifest::Space::CruisesEstimated();
	registry.get<World::Fuel>(ship).pellets =
	    hosted.identities.FuelTanks(registry.get<const World::Ship>(ship), nullptr)->pellets;
	hosted.PassTo(hosted.world.Clock().Step() + 2 * 3'600);
	CHECK(Manifest::Space::CruisesEstimated() > fed);
	CHECK_FALSE(hosted.Job().itemId.empty());
}


TEST_CASE("A job whose ship is rescued trades on from where the tug leaves it")
{
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	REQUIRE(hosted.SetPolicy(kAda, {"Ship1", true, 0, 0}) == Result::Succeeded);
	const entt::registry &registry = hosted.world.Registry();
	const entt::entity ship = hosted.Ship("Ship1");
	const auto pass = [&](auto done, std::uint64_t days)
	{
		const std::uint64_t until = hosted.world.Clock().Step() + days * 24 * 60 * 60 * 60;
		while (!done() && hosted.world.Clock().Step() < until)
			if (hosted.world.FastForward(hosted.world.Clock().Step() + 36'000) == 0)
				hosted.world.Step();
		return done();
	};
	const auto cruising = [&] { return registry.all_of<Manifest::Space::Cruising>(ship); };
	REQUIRE(pass(cruising, 20));
	std::ranges::fill(hosted.world.Registry().get<World::LifeSupport>(ship).tanks, 0.0);
	hosted.world.Step();
	REQUIRE(registry.get<const World::Journey>(ship).Towed());
	const auto docked = [&]
	{ return registry.get<const World::Journey>(ship).leg == World::Leg::Arrived; };
	REQUIRE(pass(docked, 20));

	// Its next journey is its job's, on its own drive.
	const auto on = [&]
	{
		const auto &journey = registry.get<const World::Journey>(ship);
		return journey.rescueFee == 0 && !journey.Ended();
	};
	CHECK(pass(on, 10));
}


TEST_CASE("Forty days on, no trader in the scenario has been rescued")
{
	Hosted hosted;
	const std::uint64_t until = std::uint64_t{40} * 24 * 60 * 60 * 60;
	std::uint64_t rescued = 0;
	while (hosted.world.Clock().Step() < until)
	{
		if (hosted.world.FastForward(until) == 0)
			hosted.world.Step();
		for (const Jettison::Sim::SimEvent &raised : hosted.world.Events().Take())
			if (const auto *pActivity = raised.event.try_cast<World::Activity>())
				rescued += pActivity->what == "tow" ? 1 : 0;
	}
	CHECK(rescued == 0);

	// Past the thirty days they started with, each has bought more.
	for (const auto [ship, job] : hosted.world.Registry().view<const World::Job>().each())
		CHECK(World::AirOf(hosted.world.Registry(), hosted.content, ship).Days() > 5.0);
}


TEST_CASE("Nothing reads a social score: a world of other scores steps the same but for them")
{
	constexpr std::uint64_t kDays = 4;
	const auto run = [](bool scored)
	{
		Hosted hosted;
		REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
		REQUIRE(hosted.SetPolicy(kAda, {"Ship1", true, 0, 0}) == Result::Succeeded);
		entt::registry &registry = hosted.world.Registry();
		if (scored)
		{
			// The worst and the best in turn, each held there by a mark of the same step.
			int score = 0;
			for (const entt::entity company : registry.view<const World::Company>())
			{
				registry.emplace<World::SocialScore>(
				    company, score, std::uint64_t{0},
				    std::vector<World::Mark>{
				        {World::Conduct::Smuggling, -1, hosted.world.Clock().Step(), "VenueKaupangr"}});
				score = score == 0 ? 1000 : 0;
			}
		}
		const std::uint64_t until = kDays * 24 * 60 * 60 * 60;
		while (hosted.world.Clock().Step() < until)
			if (hosted.world.FastForward(until) == 0)
				hosted.world.Step();
		registry.clear<World::SocialScore>();
		return hosted.world.StateHash();
	};
	CHECK(run(false) == run(true));
}


TEST_CASE("No policy trades a good where it is banned, or docks with one that is contraband there")
{
	constexpr std::uint64_t kDay = std::uint64_t{24} * 60 * 60 * 60;
	Hosted hosted;
	int ships = 0;
	for (const Actor &actor : {kAda, kBea})
	{
		REQUIRE(hosted.Provision(actor.id) == Result::Succeeded);
		REQUIRE(
		    hosted.SetPolicy(actor, {std::format("Ship{}", ++ships), true, 0, 0}) == Result::Succeeded);
	}
	entt::registry &registry = hosted.world.Registry();

	// The goods taken to each venue, and whether customs had any ship to look into.
	std::set<std::pair<std::string, std::string>> taken;
	bool caught = false;
	const auto passTo = [&](std::uint64_t until)
	{
		while (hosted.world.Clock().Step() < until)
		{
			if (hosted.world.FastForward(until) == 0)
				hosted.world.Step();
			for (const auto [ship, journey] : registry.view<const World::Journey>().each())
				caught |= journey.customs.has_value();
			for (const auto [ship, job] : registry.view<const World::Job>().each())
				if (job.totes > 0 && !job.destinationId.empty())
					taken.emplace(job.destinationId, job.itemId);
		}
	};
	passTo(3 * kDay);
	const auto traded = std::ranges::find_if(
	    taken,
	    [&](const auto &sale) { return Manifest::Content::Bannable(hosted.content, sale.second); });
	REQUIRE(traded != taken.end());
	const std::pair<std::string, std::string> banned = *traded;
	const Manifest::Content::VenueDefinition *pVenue =
	    Manifest::Content::FindVenue(hosted.content, banned.first);
	REQUIRE(pVenue != nullptr);
	const std::vector<std::string> laws = World::LawsAt(registry, hosted.identities, *pVenue);
	REQUIRE_FALSE(laws.empty());
	registry.emplace_or_replace<World::Bans>(
	    hosted.Find(Kind::Organisation, laws.front()),
	    std::vector<World::Ban>{{banned.second, hosted.world.Clock().Step() + 1}});

	// A ship on its way with one arrives lawfully; past those no job takes one there.
	passTo(5 * kDay);
	taken.clear();
	passTo(8 * kDay);
	CHECK_FALSE(caught);
	CHECK_FALSE(taken.empty());
	CHECK_FALSE(taken.contains(banned));
}


namespace
{
constexpr std::uint64_t kStepsPerHour = std::uint64_t{60} * 60 * 60;
constexpr std::uint64_t kStepsPerDay = 24 * kStepsPerHour;

// Prices no ask is over and no bid under, a million credits and a microcredit.
constexpr std::int64_t kAnyAsk = 1'000'000'000'000;
constexpr std::int64_t kAnyBid = 1;

// Lentils from Phestos Highport to Phestos Vale and back for beans, the trades the suite's jobs make
// there.
const std::vector<World::RouteStop> kLentilsAndBeans{
    {"VenueKaupangr", "ItemLentils", World::Side::Buy, 10, kAnyAsk},
    {"VenueThingvellir", "ItemLentils", World::Side::Sell, 0, kAnyBid},
    {"VenueThingvellir", "ItemBeans", World::Side::Buy, 5, kAnyAsk},
    {"VenueKaupangr", "ItemBeans", World::Side::Sell, 0, kAnyBid}};


// Ada's ship on a standing route, docked at Phestos Highport, where a player starts.
struct Routed : Hosted
{
	explicit Routed(
	    std::vector<World::RouteStop> stops = kLentilsAndBeans,
	    const Manifest::Content::ContentSet &set = Scenario("trading"))
	    : Hosted{set}
	{
		REQUIRE(Provision("Ada") == Result::Succeeded);
		REQUIRE(Route(std::move(stops)) == Result::Succeeded);
	}


	Result Route(std::vector<World::RouteStop> stops, const Actor &actor = kAda)
	{
		return Run(actor, kSetRoute, kRouteVersion, SetRoute{"Ship1", std::move(stops)});
	}


	void Start()
	{
		REQUIRE(SetPolicy(kAda, {"Ship1", true, 0, 0}) == Result::Succeeded);
	}


	World::StandingRoute &Flown()
	{
		return world.Registry().get<World::StandingRoute>(Ship("Ship1"));
	}


	std::string DockedAt()
	{
		return world.Registry().get<const World::Ship>(Ship("Ship1")).dockedAt;
	}


	std::uint64_t Aboard(std::string_view itemId)
	{
		const std::vector<World::Lot> &lots =
		    world.Registry().get<const World::Cargo>(Ship("Ship1")).lots;
		const auto lot = std::ranges::find(lots, itemId, &World::Lot::itemId);
		return lot == lots.end() ? 0 : lot->totes;
	}


	// Passes steps until it is so, at most so many days. Whether it came to be.
	bool Pass(const std::function<bool()> &done, std::uint64_t days)
	{
		const std::uint64_t until = world.Clock().Step() + days * kStepsPerDay;
		while (!done() && world.Clock().Step() < until)
			if (world.FastForward(until) == 0)
				world.Step();
		return done();
	}


	// The next so many journeys its ship sets out on within the days, by their stations in order.
	std::vector<std::string> Journeys(std::size_t count, std::uint64_t days)
	{
		std::vector<std::string> venues;
		std::uint64_t started = 0;
		(void)Pass(
		    [&]
		    {
			    const auto *pJourney = world.Registry().try_get<const World::Journey>(Ship("Ship1"));
			    if (pJourney && pJourney->started != started)
			    {
				    started = pJourney->started;
				    venues.push_back(pJourney->venueId);
			    }
			    return venues.size() == count;
		    },
		    days);
		return venues;
	}
};
} // namespace


TEST_CASE("An owner fixes their ship's route, of two stops or more at two stations or more")
{
	Routed hosted;
	REQUIRE(hosted.Provision("Bea") == Result::Succeeded);
	const std::vector<World::RouteStop> &route = kLentilsAndBeans;
	CHECK(hosted.Flown().stops == route);
	CHECK(hosted.Route(route, kBea) == Result::NotAuthorised);
	CHECK(
	    hosted.Run(kAda, kSetRoute, kRouteVersion, SetRoute{"Ship9", route}) == Result::UnknownTarget);
	const auto refused = [&](const std::function<void(std::vector<World::RouteStop> &)> &change)
	{
		std::vector<World::RouteStop> stops = route;
		change(stops);
		const Result result = hosted.Route(stops);
		CHECK(hosted.Flown().stops == route);
		return result;
	};
	CHECK(
	    refused([](auto &stops) { stops.front().venueId = "VenueNowhere"; }) == Result::UnknownTarget);
	CHECK(refused([](auto &stops) { stops.front().itemId = "ItemNothing"; }) == Result::UnknownTarget);
	CHECK(refused([](auto &stops) { stops.front().price = 0; }) == Result::InvalidPrice);
	CHECK(refused([](auto &stops) { stops.front().totes = 0; }) == Result::InvalidQuantity);
	CHECK(refused([](auto &stops) { stops[1].totes = 1; }) == Result::InvalidQuantity);
	CHECK(refused([](auto &stops) { stops.resize(1); }) == Result::InvalidQuantity);
	CHECK(refused([](auto &stops) { stops = {stops[1], stops[2]}; }) == Result::InvalidQuantity);
	CHECK(
	    refused([](auto &stops) { stops.resize(World::kMostRouteStops + 1, stops.front()); }) ==
	    Result::InvalidQuantity);

	// Set again at the same stations it goes on where it was, and at others starts afresh.
	hosted.Flown().next = 2;
	std::vector<World::RouteStop> dearer = route;
	dearer.front().price /= 2;
	CHECK(hosted.Route(dearer) == Result::Succeeded);
	CHECK(hosted.Flown() == World::StandingRoute{dearer, 2});
	CHECK(hosted.Route({route[0], route[1]}) == Result::Succeeded);
	CHECK(hosted.Flown().next == 0);
	CHECK(hosted.Route({}) == Result::Succeeded);
	CHECK_FALSE(hosted.world.Registry().all_of<World::StandingRoute>(hosted.Ship("Ship1")));
}


TEST_CASE("A ship flies its owner's route round and round, trading at each stop and bidding on nothing")
{
	Routed hosted;
	REQUIRE(hosted.SetPolicy(kAda, {"Ship1", true, 0, 0, 0, true}) == Result::Succeeded);

	// Its first purchase as the policy starts, no more than the totes asked for, then off.
	CHECK(hosted.Aboard("ItemLentils") == 10);
	CHECK(hosted.Job().phase == World::Phase::ToStop);
	CHECK(hosted.Job().destinationId == "VenueThingvellir");
	CHECK(hosted.Job().estimate == 0);
	CHECK(hosted.Resting("Company1") == 0);

	REQUIRE(hosted.Pass([&] { return hosted.Aboard("ItemBeans") > 0; }, 10));
	CHECK(hosted.Job().destinationId == "VenueKaupangr");
	CHECK(hosted.Aboard("ItemLentils") == 0);
	CHECK(hosted.Aboard("ItemBeans") <= 5);
	const std::vector<std::string> flown = hosted.Journeys(5, 20);
	REQUIRE(flown.size() == 5);
	for (std::size_t at = 1; at < flown.size(); ++at)
		CHECK(flown[at] == (flown[at - 1] == "VenueKaupangr" ? "VenueThingvellir" : "VenueKaupangr"));
	for (const auto [entity, bid] : hosted.world.Registry().view<const World::Bid>().each())
		CHECK(bid.companyId != "Company1");

	// Taken away, its ship trades as it chooses again.
	REQUIRE(hosted.Route({}) == Result::Succeeded);
	CHECK(hosted.Pass([&] { return hosted.Job().totes > 0; }, 10));
}


TEST_CASE("A route set over a trade drops it, its lot left aboard, and waits for the journey under way")
{
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	REQUIRE(hosted.SetPolicy(kAda, {"Ship1", true, 0, 0}) == Result::Succeeded);
	const World::Job before = hosted.Job();
	REQUIRE(before.phase == World::Phase::ToDestination);
	REQUIRE(before.totes > 0);
	hosted.Job().waitUntil = 7;
	REQUIRE(
	    hosted.Run(kAda, kSetRoute, kRouteVersion, SetRoute{"Ship1", kLentilsAndBeans}) ==
	    Result::Succeeded);
	World::Job routed;
	routed.phase = World::Phase::ToStop;
	routed.destinationId = before.destinationId;
	routed.waitUntil = 7;
	CHECK(hosted.Job() == routed);
	const std::vector<World::Lot> &lots =
	    hosted.world.Registry().get<const World::Cargo>(hosted.Ship("Ship1")).lots;
	CHECK(std::ranges::find(lots, before.itemId, &World::Lot::itemId)->totes == before.totes);
}


TEST_CASE(
    "A stop at no price of its owner's is passed, and after a round of those the ship waits a day")
{
	// Lentils wanted for next to nothing, so none are bought and there are none to sell.
	std::vector<World::RouteStop> stops{kLentilsAndBeans[0], kLentilsAndBeans[1]};
	stops.front().price = 1;
	Routed hosted{stops};
	const std::int64_t before = hosted.Balance("Company1");
	hosted.Start();
	CHECK(hosted.Job().phase == World::Phase::ToStop);
	REQUIRE(hosted.Pass([&] { return hosted.Job().phase == World::Phase::Blocked; }, 5));

	// At its pad, saying why, with nothing bought: one leg's fees and fuel spent.
	CHECK(hosted.Job().blockage == World::Blockage::NoTrade);
	CHECK(hosted.DockedAt() == "VenueThingvellir");
	CHECK(hosted.Aboard("ItemLentils") == 0);
	const std::uint64_t now = hosted.world.Clock().Step();
	CHECK(hosted.Job().retry >= now + kStepsPerDay - 1);
	CHECK(hosted.Job().retry <= now + kStepsPerDay + 3600);
	CHECK(before - hosted.Balance("Company1") < 1'000);

	// A price its owner mends sets it off at once.
	stops.front().price = kAnyAsk;
	REQUIRE(hosted.Route(stops) == Result::Succeeded);
	CHECK(hosted.Job().phase == World::Phase::ToStop);
	REQUIRE(hosted.Pass([&] { return hosted.Aboard("ItemLentils") > 0; }, 5));

	// Goods at a price no one bids stay aboard, and no more are bought past what the stop wants.
	stops.back().price = kAnyAsk;
	REQUIRE(hosted.Route(stops) == Result::Succeeded);
	REQUIRE(hosted.Pass([&] { return hosted.Job().phase == World::Phase::Blocked; }, 10));
	CHECK(hosted.Job().blockage == World::Blockage::NoTrade);
	CHECK(hosted.Aboard("ItemLentils") == 10);
}


TEST_CASE("A route buys no dearer than its price, and its handicap's share of what is asked")
{
	Manifest::Content::ContentSet content = Scenario("trading");
	content.tuning.autopilot.players.lotShare = 0.5;
	content.tuning.autopilot.players.dockedHours = 5.0;
	Routed hosted{
	    {{"VenueKaupangr", "ItemLentils", World::Side::Buy, 400, kAnyAsk},
	     {"VenueThingvellir", "ItemLentils", World::Side::Sell, 0, kAnyBid}},
	    content};
	const World::Line line = hosted.Line("Ada", "VenueKaupangr", "ItemLentils");
	REQUIRE(line.asks.size() > 1);
	std::vector<World::RouteStop> stops = hosted.Flown().stops;
	stops.front().price = line.Ask();
	REQUIRE(hosted.Route(stops) == Result::Succeeded);
	const std::int64_t before = hosted.Balance("Company1");
	hosted.Start();
	const std::uint64_t bought = hosted.Aboard("ItemLentils");
	CHECK(bought == (line.asks.front().totes + 1) / 2);
	const World::Fees &fees =
	    hosted.world.Registry().get<const World::Fees>(hosted.Find(Kind::Market, "VenueThingvellir"));
	const std::int64_t fuel =
	    hosted.world.Registry().all_of<World::Paid>(hosted.Find(Kind::Company, "Company1")) ? 5'000 : 0;
	CHECK(
	    before - hosted.Balance("Company1") <=
	    hosted.NetPerTote(line.Ask(), "ItemLentils") * static_cast<std::int64_t>(bought) * 11 / 10 +
	        fees.classes.front().docking + fuel);

	// Docked, it waits as long as any ship trading on its own does before it sells.
	REQUIRE(hosted.Pass([&] { return hosted.DockedAt() == "VenueThingvellir"; }, 5));
	hosted.world.Step();
	const std::uint64_t docked = hosted.world.Clock().Step();
	CHECK(hosted.Job().waitUntil >= docked + 5 * kStepsPerHour - 2);
	hosted.PassTo(hosted.Job().waitUntil);
	CHECK(hosted.Aboard("ItemLentils") == bought);
	hosted.StepTo(hosted.world.Clock().Step() + 1);
	CHECK(hosted.Aboard("ItemLentils") < bought);
}


TEST_CASE("A route's ship stays at its pad, saying why, while it cannot fly its next leg")
{
	// Of no fuel call to speak of, which would let it go.
	Manifest::Content::ContentSet content = Scenario("trading");
	content.tuning.rescue.fuelShare = 1e-9;
	Routed hosted{{kLentilsAndBeans[1], kLentilsAndBeans[0]}, content};
	entt::registry &registry = hosted.world.Registry();
	const entt::entity ship = hosted.Ship("Ship1");
	const auto held = [&](World::Blockage why)
	{
		CHECK(hosted.Job().phase == World::Phase::Blocked);
		CHECK(hosted.Job().blockage == why);
		CHECK(hosted.DockedAt() == "VenueKaupangr");
		CHECK_FALSE(registry.all_of<World::Journey>(ship));

		// It looks again as each turn ends, and never flies while it is so.
		const std::uint64_t since = hosted.Job().blockedSince;
		hosted.PassTo(hosted.world.Clock().Step() + kStepsPerHour);
		CHECK(hosted.Job().blockage == why);
		CHECK(hosted.Job().blockedSince == since);
		CHECK(hosted.DockedAt() == "VenueKaupangr");
	};

	SUBCASE("No credits for the way")
	{
		hosted.Fund("Company1", 5);
		hosted.Start();
		held(World::Blockage::NoFunds);
		hosted.Fund("Company1", 25'000);
	}
	SUBCASE("Too little fuel to go and come on again")
	{
		registry.emplace_or_replace<World::Refuel>(ship, false);
		const World::Fuel full = registry.get<const World::Fuel>(ship);
		registry.get<World::Fuel>(ship) = {};
		hosted.Start();
		held(World::Blockage::NoFuel);
		registry.get<World::Fuel>(ship) = full;
	}
	SUBCASE("Too little air")
	{
		hosted.Fund("Company1", 5);
		std::ranges::fill(registry.get<World::LifeSupport>(ship).tanks, 0.0);
		hosted.Start();
		held(World::Blockage::NoAir);
		hosted.Fund("Company1", 25'000);
	}

	// What it lacked made good, it goes on.
	hosted.PassTo(hosted.world.Clock().Step() + 7'200);
	CHECK(hosted.Job().phase == World::Phase::ToStop);
}


TEST_CASE("Tanks that would reach a stop with no fuel, and not get on from it, do not set out for it")
{
	Routed hosted{{kLentilsAndBeans[1], kLentilsAndBeans[0]}};
	entt::registry &registry = hosted.world.Registry();
	const entt::entity ship = hosted.Ship("Ship1");
	registry.emplace_or_replace<World::Refuel>(ship, false);
	const World::Fuel full = registry.get<const World::Fuel>(ship);
	const auto fuelled = [&](std::string_view sourceId, std::string_view destinationId)
	{
		return EstimateRoute(
		           registry, hosted.identities, hosted.content, ship, hosted.world.Clock().Now(),
		           sourceId, destinationId, 500, 0.0)
		    .fuelled;
	};

	// The least that flies the one leg at a twentieth of the thrust, which is not enough for two.
	double share = 1.0;
	while (fuelled({}, "VenueThingvellir"))
	{
		share *= 0.9;
		registry.get<World::Fuel>(ship) = {full.reactionMass * share, full.pellets * share};
	}
	registry.get<World::Fuel>(ship) = {full.reactionMass * share / 0.9, full.pellets * share / 0.9};
	REQUIRE(fuelled({}, "VenueThingvellir"));
	REQUIRE_FALSE(fuelled("VenueThingvellir", "VenueKaupangr"));
	REQUIRE(hosted.SetPolicy(kAda, {"Ship1", true, 0, 0, 500}) == Result::Succeeded);
	CHECK(hosted.Job().blockage == World::Blockage::NoFuel);
	CHECK(hosted.DockedAt() == "VenueKaupangr");
}


TEST_CASE("A station that is gone or refuses the ship, or bans its goods, is passed, the rest flown")
{
	const World::RouteStop third{"VenueBreidablik", "ItemFurs", World::Side::Buy, 5, kAnyAsk};
	Manifest::Content::ContentSet content = Scenario("trading");
	for (Manifest::Content::VenueDefinition &venue : content.scenarios.at("trading").venues)
		if (venue.venueId == third.venueId)
			venue.isPublic = false;
	Routed hosted{{third, kLentilsAndBeans[0], kLentilsAndBeans[1]}, content};
	entt::registry &registry = hosted.world.Registry();

	// The route it flies without its third station.
	const auto passes = [&]
	{
		for (const std::string &venueId : hosted.Journeys(3, 10))
			CHECK(venueId != third.venueId);
		CHECK(hosted.Flown().stops.size() == 3);
	};
	SUBCASE("Gone, as in a save of other content")
	{
		hosted.Flown().stops.front().venueId = "VenueNowhere";
		hosted.Start();
		CHECK(hosted.Aboard("ItemLentils") == 10);
		passes();
	}
	SUBCASE("Denied")
	{
		registry.emplace_or_replace<World::Terms>(
		    hosted.Find(Kind::Market, third.venueId),
		    World::Terms{1, 0, std::vector<std::string>{"Company1"}});
		hosted.Start();
		CHECK(hosted.Aboard("ItemLentils") == 10);
		passes();
	}
	SUBCASE("Contraband there")
	{
		const Manifest::Content::VenueDefinition *pVenue =
		    Manifest::Content::FindVenue(content, kLentilsAndBeans[1].venueId);
		const std::vector<std::string> laws = World::LawsAt(registry, hosted.identities, *pVenue);
		REQUIRE_FALSE(laws.empty());
		registry.emplace_or_replace<World::Bans>(
		    hosted.Find(Kind::Organisation, laws.front()), std::vector<World::Ban>{{"ItemLentils", 0}});
		hosted.Flown().next = 1;

		// It buys none, as it sells them only where they are banned, and goes there with none.
		SUBCASE("None aboard")
		{
			hosted.Start();
			CHECK(hosted.Aboard("ItemLentils") == 0);
			CHECK(hosted.Job().destinationId == kLentilsAndBeans[1].venueId);
		}

		// With some aboard it does not, and once it has gone round without a trade says why.
		SUBCASE("Some aboard")
		{
			registry.get<World::Cargo>(hosted.Ship("Ship1")).lots = {{"ItemLentils", 4}};
			hosted.Flown().stops.front().price = 1;
			hosted.Start();
			std::set<std::string> flown;
			const auto stopped = [&]
			{
				if (const auto *pJourney = registry.try_get<const World::Journey>(hosted.Ship("Ship1")))
					flown.insert(pJourney->venueId);
				return hosted.Job().blockage == World::Blockage::Contraband;
			};
			REQUIRE(hosted.Pass(stopped, 40));
			CHECK_FALSE(flown.contains(kLentilsAndBeans[1].venueId));
			CHECK(hosted.Aboard("ItemLentils") == 4);
		}
	}
}


TEST_CASE("A route saved on its way goes on from the load as it would have")
{
	Routed hosted;
	hosted.Start();
	REQUIRE(hosted.Pass([&] { return hosted.Flown().next == 3; }, 10));
	REQUIRE(hosted.Job().phase == World::Phase::ToStop);
	hosted.world.Step();
	Hosted loaded;
	loaded.world.Load(hosted.world.Save());
	const entt::entity ship = loaded.Ship("Ship1");
	CHECK(loaded.world.Registry().get<const World::StandingRoute>(ship) == hosted.Flown());
	const std::uint64_t until = hosted.world.Clock().Step() + 10 * kStepsPerHour;
	hosted.PassTo(until);
	loaded.PassTo(until);
	CHECK(hosted.Flown().next != 3);
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());

	// One no command could have set is refused.
	hosted.Flown().next = 4;
	Hosted refused;
	CHECK_THROWS(refused.world.Load(hosted.world.Save()));
}


TEST_CASE("A route's ship passed over the steps it has nothing to do in is as one stepped through them")
{
	Routed stepped;
	Routed passed;
	stepped.Start();
	passed.Start();
	const std::uint64_t until = stepped.world.Clock().Step() + 2 * kStepsPerHour;
	stepped.StepTo(until);
	passed.PassTo(until);
	CHECK(stepped.world.StateHash() == passed.world.StateHash());
}


TEST_CASE("Retired, a player's ship leaves its route for the world's own trading")
{
	Routed hosted;
	REQUIRE(hosted.Run(kHost, kRetire, kVersion, Retire{"Ada"}) == Result::Succeeded);
	CHECK_FALSE(hosted.world.Registry().all_of<World::StandingRoute>(hosted.Ship("Ship1")));
}


TEST_CASE("With its owner's leave a job that has long found no trade scouts a market with no report")
{
	const std::string unknown = "VenueBreidablik";
	const auto hosting = [&](bool scouting, int ships = 1)
	{
		auto pHosted = std::make_unique<Hosted>();
		REQUIRE(pHosted->Provision("Ada") == Result::Succeeded);
		entt::registry &registry = pHosted->world.Registry();
		REQUIRE(
		    pHosted->SetPolicy(
		        kAda, {.shipId = "Ship1",
		               .enabled = true,
		               .targetProfit = Manifest::Core::kMaxCredits,
		               .scouting = scouting}) == Result::Succeeded);
		for (int more = 1; more < ships; ++more)
		{
			// Fixture bootstrap: Bea's ship made Ada's company's.
			REQUIRE(pHosted->Provision("Bea") == Result::Succeeded);
			registry.get<World::Ship>(pHosted->Ship("Ship2")).companyId = "Company1";
			REQUIRE(
			    pHosted->SetPolicy(
			        kAda, {.shipId = "Ship2",
			               .enabled = true,
			               .targetProfit = Manifest::Core::kMaxCredits,
			               .scouting = scouting}) == Result::Succeeded);
		}
		return pHosted;
	};

	// One market unknown, and no trade that makes what its owner wants.
	const auto pass = [&](Hosted &hosted, std::uint64_t hours)
	{
		const std::uint64_t until = hosted.world.Clock().Step() + hours * kStepsPerHour;
		while (hosted.world.Clock().Step() < until)
		{
			hosted.Forget(unknown);
			if (hosted.world.FastForward(until) == 0)
				hosted.world.Step();
		}
	};
	const auto pIdle = hosting(false);
	pass(*pIdle, 12);
	CHECK(pIdle->Job().phase == World::Phase::Blocked);

	const auto pHosted = hosting(true, 2);
	pass(*pHosted, 5);
	CHECK(pHosted->Job().phase == World::Phase::Blocked);
	const std::int64_t before = pHosted->Balance("Company1");
	pass(*pHosted, 2);

	// One of its company's two goes, with no estimate made up of what it will find, at a small cost.
	const World::Job &job = pHosted->Job();
	CHECK(job.phase == World::Phase::Scouting);
	CHECK(job.destinationId == unknown);
	CHECK(job.estimate == 0);
	CHECK(job.itemId.empty());
	CHECK(pHosted->Job("Ship2").phase == World::Phase::Blocked);
	const double most = pHosted->content.tuning.autopilot.scouting.costShare;
	CHECK(
	    static_cast<double>(before - pHosted->Balance("Company1")) <=
	    most * static_cast<double>(before));

	// Saved on its way, it goes on as it would have.
	Hosted loaded;
	loaded.world.Load(pHosted->world.Save());
	CHECK(loaded.world.StateHash() == pHosted->world.StateHash());

	// There, once the market is published at all, its owner reads it live; and it is not scouted again
	// for days, nor given up for the next while the ship finds its trade there.
	pass(*pHosted, 24 * 8);
	const auto &ship = pHosted->world.Registry().get<const World::Ship>(pHosted->Ship("Ship1"));
	CHECK(ship.dockedAt == unknown);
	Manifest::Trade::PublishNew(pHosted->world, pHosted->identities, pHosted->content, unknown);
	const World::Markets markets = World::MarketsFor(
	    pHosted->world.Registry(), pHosted->identities, "Ada", pHosted->world.Clock().Step());
	REQUIRE(markets.Find(unknown) != nullptr);
	CHECK(pHosted->Job().phase == World::Phase::Blocked);
	CHECK(pHosted->Job("Ship2").phase == World::Phase::Blocked);
	const auto &scouted =
	    pHosted->world.Registry().get<const World::Scouted>(pHosted->Find(Kind::Company, "Company1"));
	REQUIRE(scouted.venues.size() == 1);
	CHECK(scouted.venues.front().venueId == unknown);
}


TEST_CASE("A job scouts a market of another star system, whose reports are old, and none of its own")
{
	Hosted hosted{Scenario("stargates")};
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	const auto system = [&](std::string_view venueId)
	{ return Manifest::Content::FindVenue(hosted.content, venueId)->systemId; };
	const std::string home =
	    hosted.world.Registry().get<const World::Ship>(hosted.Ship("Ship1")).dockedAt;
	REQUIRE(
	    hosted.SetPolicy(
	        kAda, {.shipId = "Ship1",
	               .enabled = true,
	               .targetProfit = Manifest::Core::kMaxCredits,
	               .scouting = true}) == Result::Succeeded);

	// The way through a stargate and back is more than a small account is let spend on looking.
	hosted.Fund("Company1", 25'000);
	hosted.PassTo(hosted.world.Clock().Step() + 8 * kStepsPerHour);
	CHECK(hosted.Job().phase == World::Phase::Blocked);
	hosted.Fund("Company1", 1'000'000);
	hosted.PassTo(hosted.world.Clock().Step() + 2 * kStepsPerHour);
	REQUIRE(hosted.world.Registry().all_of<World::Scouted>(hosted.Find(Kind::Company, "Company1")));
	const auto &scouted =
	    hosted.world.Registry().get<const World::Scouted>(hosted.Find(Kind::Company, "Company1"));
	REQUIRE(scouted.venues.size() == 1);
	CHECK(system(scouted.venues.front().venueId) != system(home));
}


TEST_CASE("A scout goes only where its fuel, air and company's account would bring it back")
{
	const std::string unknown = "VenueBreidablik";
	Manifest::Content::ContentSet content = Scenario("trading");
	Manifest::Content::ScoutingTuning &tuning = content.tuning.autopilot.scouting;
	bool goes = false;
	SUBCASE("It would")
	{
		goes = true;
	}
	SUBCASE("Too dear")
	{
		tuning.costShare = 1.0e-6;
	}
	SUBCASE("Too far")
	{
		tuning.mostDays = 0.01;
	}
	Hosted hosted{content};
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	entt::registry &registry = hosted.world.Registry();
	const entt::entity ship = hosted.Ship("Ship1");
	SUBCASE("Too little fuel")
	{
		goes = false;
		registry.emplace_or_replace<World::Refuel>(ship, false);
		registry.get<World::Fuel>(ship) = {};
	}
	SUBCASE("Too little air to come back on")
	{
		goes = false;
		for (auto [entity, reports] : registry.view<World::Reports>().each())
			for (World::Report &report : reports.reports)
				for (World::Line &line : report.lines)
					if (line.itemId == content.tuning.lifeSupport.oxygenItemId)
						line.asks.clear();
		std::ranges::fill(registry.get<World::LifeSupport>(ship).tanks, 0.0);
		hosted.Fund("Company1", 5);
	}
	REQUIRE(
	    hosted.SetPolicy(
	        kAda, {.shipId = "Ship1",
	               .enabled = true,
	               .targetProfit = Manifest::Core::kMaxCredits,
	               .scouting = true}) == Result::Succeeded);
	const std::uint64_t until = hosted.world.Clock().Step() + 8 * kStepsPerHour;
	while (hosted.world.Clock().Step() < until)
	{
		hosted.Forget(unknown);
		if (hosted.world.FastForward(until) == 0)
			hosted.world.Step();
	}
	CHECK((hosted.Job().phase == World::Phase::Scouting) == goes);
}


TEST_CASE("The trading world's systems side by side reach the state they do in order, to the hash")
{
	// Every system the host registers, with the bots' traffic: stepped one after another, then side by
	// side on several workers, and passed over six hours where the systems allow.
	constexpr std::uint64_t kSteps = 600;
	constexpr std::uint64_t kEvery = 50;
	constexpr std::uint64_t kHours = 6 * 3600 * 60;
	const auto run = [&](std::optional<std::size_t> workers)
	{
		Hosted hosted;
		if (workers)
		{
			hosted.world.SetWorkerThreads(*workers);
			hosted.world.SetParallelSystems(true);
		}
		std::vector<std::uint64_t> hashes;
		while (hosted.world.Clock().Step() < kSteps)
		{
			hosted.world.Step();
			if (hosted.world.Clock().Step() % kEvery == 0)
				hashes.push_back(hosted.world.StateHash());
		}
		const std::uint64_t until = hosted.world.Clock().Step() + kHours;
		while (hosted.world.Clock().Step() < until)
		{
			hosted.world.FastForward(until);
			hashes.push_back(hosted.world.StateHash());
		}
		return hashes;
	};

	const std::vector<std::uint64_t> inOrder = run(std::nullopt);
	for (const std::size_t workers : {std::size_t{1}, std::size_t{3}, std::size_t{7}})
	{
		CAPTURE(workers);
		const std::vector<std::uint64_t> sideBySide = run(workers);
		REQUIRE(sideBySide.size() == inOrder.size());
		for (std::size_t at = 0; at < inOrder.size(); ++at)
		{
			CAPTURE(at);
			CHECK(sideBySide[at] == inOrder[at]);
		}
	}
}
