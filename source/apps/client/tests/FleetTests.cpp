#include "RemoteFixture.h"
#include "TestHelpers.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include <jettison/host/Session.h>
#include <jettison/sim/Controller.h>
#include <jettison/sim/SimWorld.h>
#include <jettison/sim/Stepper.h>

#include <manifest/client/ClientModel.h>
#include <manifest/client/Fleet.h>
#include <manifest/client/GalaxyMap.h>
#include <manifest/host/Start.h>
#include <manifest/world/State.h>

using Manifest::Client::ChosenShip;
using Manifest::Client::ClientModel;
using Manifest::Client::FleetRow;
using Manifest::Command::Receipt;
using Manifest::Command::Result;
using Manifest::Test::Served;
using Manifest::World::Kind;

namespace
{
constexpr const char *kHome = "VenueKaupangr";
constexpr const char *kStarter = "HullLoneTraderStarter";
using Needs = std::vector<std::string>;

// Fixture state: a dry dock at home, and credits for a fleet.
void Outfit(
    entt::registry &registry, const Manifest::World::Identities &identities, const ClientModel &model)
{
	registry.get<Manifest::World::Systems>(identities.Require(Kind::Market, kHome)).fitted = {
	    {"SkillYardDrydock", 1}, {"SkillYardOutfitting", 1}};
	registry
	    .get<Manifest::World::Account>(identities.Require(Kind::CompanyAccount, model.View().companyId))
	    .balance = 1'000'000;
}


// The trading world played alone by a company of three ships docked at home.
struct Fleet
{
	explicit Fleet(std::vector<std::filesystem::path> overlays = {})
	    : pSession{Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, std::move(overlays), "trading"})}
	{
		REQUIRE(Answer(model.Provision("Ada", "Ada Co", "Kestrel")) == Result::Succeeded);
		Outfit(world.Registry(), services.identities, model);
		model.Refresh();
		model.ShowTreesOf(std::string{Manifest::Client::kStationTrees});
		for (int bought = 0; bought < 2; ++bought)
			REQUIRE(Answer(model.BuyShip(kStarter)) == Result::Succeeded);
		for (const Manifest::Client::ShipRow &ship : model.View().ships)
			ids.push_back(ship.shipId);
		REQUIRE(ids.size() == 3);
	}


	Result Answer(const Receipt &receipt)
	{
		REQUIRE(receipt.status == Receipt::Status::Queued);
		world.Step();
		model.Refresh();
		REQUIRE(model.LastResult());
		return *model.LastResult();
	}


	entt::entity Entity(const std::string &shipId) const
	{
		return services.identities.Require(Kind::Ship, shipId);
	}


	bool Helmed(const std::string &shipId) const
	{
		return world.Registry().all_of<Jettison::Sim::Helm>(Entity(shipId));
	}


	FleetRow Row(std::size_t at)
	{
		model.Refresh();
		return model.Ships().ships.at(at);
	}


	std::unique_ptr<Jettison::Host::Session> pSession;
	Jettison::Sim::SimWorld &world{pSession->World()};
	const Manifest::Host::Services services{Manifest::Host::HostedServices(*pSession)};
	ClientModel model{world, services};
	std::vector<std::string> ids;
};
} // namespace


TEST_CASE(
    "Every action and view is of the ship chosen, the first until one is and once it is gone (L66)")
{
	Fleet fleet;
	ClientModel &model = fleet.model;
	const auto chosen = [&model]
	{
		const Manifest::Client::ShipRow *pShip = ChosenShip(model.View());
		return pShip != nullptr ? pShip->shipId : std::string{};
	};
	CHECK(chosen() == fleet.ids[0]);

	// The first sent away, the market is still there for the second, and the journeys quoted are its.
	model.WatchRoutes(true);
	REQUIRE(fleet.Answer(model.Travel("VenueBreidablik")) == Result::Succeeded);
	CHECK(model.UnderWay());
	CHECK(model.View().goods.empty());
	model.ChooseShip(fleet.ids[1]);
	CHECK(chosen() == fleet.ids[1]);
	CHECK_FALSE(model.UnderWay());
	CHECK(model.View().venueId == kHome);
	CHECK_FALSE(model.View().goods.empty());

	// The old ship's quotes are not shown as this one's.
	CHECK(model.View().routes.empty());
	model.Refresh();
	CHECK(model.Snapshot().tripsOf == fleet.ids[1]);
	CHECK_FALSE(model.View().routes.empty());

	// Loaded, travelled and serviced by the second alone.
	const std::string item = model.View().goods.front().itemId;
	auto &stock = fleet.world.Registry().get<Manifest::World::Stock>(
	    fleet.services.identities.Require(Kind::Company, model.View().companyId));
	stock.holdings = {{kHome, item, 2, 0}};
	model.Refresh();
	REQUIRE(fleet.Answer(model.Load(item)) == Result::Succeeded);
	CHECK(model.Snapshot().companies.front().ships[0].cargo.empty());
	CHECK(model.Snapshot().companies.front().ships[1].cargo.size() == 1);
	REQUIRE(fleet.Answer(model.SetRefuel(true)) == Result::Succeeded);

	// The skill trees' ship is the same choice.
	model.WatchTrees(true);
	model.ShowTreesOf(std::string{Manifest::Client::kShipTrees});
	model.Refresh();
	CHECK(model.Trees().subjectId == fleet.ids[1]);
	model.ChooseTree(fleet.ids[2]);
	CHECK(chosen() == fleet.ids[2]);
	CHECK(model.Trees().subjectId == fleet.ids[2]);

	// Every ship is on the galaxy's map, this one apart.
	const Manifest::Client::GalaxyMap map = model.Map();
	CHECK(map.ship);
	REQUIRE(map.others.size() == 2);
	REQUIRE(map.others[0].voyage);
	CHECK(map.others[0].voyage->venueId == "VenueBreidablik");
	CHECK(map.others[0].voyage->originId == kHome);
	CHECK(map.others[1].at == map.ship);

	// One the company has not is not chosen; and with the one chosen sold, it is the first again.
	model.ChooseShip("ShipNone");
	CHECK(chosen() == fleet.ids[2]);
	REQUIRE(fleet.Answer(model.SellShip(fleet.ids[2])) == Result::Succeeded);
	CHECK(chosen() == fleet.ids[0]);
	CHECK(model.Map().others.size() == 1);

	// A model made again, as a client started again is, is told before it knows its ships.
	ClientModel next{fleet.world, fleet.services};
	next.ChooseShip(fleet.ids[1]);
	CHECK(next.ShipId() == fleet.ids[1]);
	next.SetPrincipal("Ada");
	REQUIRE(ChosenShip(next.View()) != nullptr);
	CHECK(ChosenShip(next.View())->shipId == fleet.ids[1]);
}


TEST_CASE("Another ship chosen at the helm, the helm is left first and the ship goes on alone (L66)")
{
	Fleet fleet;
	ClientModel &model = fleet.model;
	REQUIRE(fleet.Answer(model.Helm(true)) == Result::Succeeded);
	CHECK(model.AtHelm());
	REQUIRE(fleet.Helmed(fleet.ids[0]));
	REQUIRE(fleet.Answer(model.Undock()) == Result::Succeeded);

	// The same ship again is no change.
	model.ChooseShip(fleet.ids[0]);
	fleet.world.Step();
	model.Refresh();
	CHECK(model.AtHelm());

	model.ChooseShip(fleet.ids[1]);
	CHECK_FALSE(model.AtHelm());
	fleet.world.Step();
	model.Refresh();
	CHECK_FALSE(fleet.Helmed(fleet.ids[0]));
	CHECK_FALSE(fleet.Helmed(fleet.ids[1]));
	CHECK_FALSE(model.Readout().held);
	CHECK(model.LastResult() == Result::Succeeded);
	REQUIRE(fleet.Answer(model.Helm(true)) == Result::Succeeded);
	CHECK(fleet.Helmed(fleet.ids[1]));
	CHECK(model.Readout().reference == kHome);

	// A helm asked for and not yet taken is left as soon as it is.
	REQUIRE(fleet.Answer(model.Helm(false)) == Result::Succeeded);
	(void)model.Helm(true);
	model.ChooseShip(fleet.ids[2]);
	fleet.world.Step();
	model.Refresh();
	for (const std::string &id : fleet.ids)
		CHECK_FALSE(fleet.Helmed(id));

	// The docks landing one keep it as the player goes to another.
	model.ChooseShip(fleet.ids[0]);
	REQUIRE(fleet.Answer(model.Helm(true)) == Result::Succeeded);
	(void)model.AutoDock();
	fleet.world.Step();
	model.Refresh();
	fleet.world.Step();
	model.Refresh();
	REQUIRE(model.AutoDocking());
	model.ChooseShip(fleet.ids[1]);
	CHECK_FALSE(model.AutoDocking());
	for (int step = 0; step < 60 * 300 && fleet.Row(0).state != Manifest::Client::kDocked; ++step)
		fleet.world.Step();
	CHECK(fleet.Row(0).placeId == kHome);
}


TEST_CASE("A ship's standing route is edited as a draft and sent with its policy by Apply (L46)")
{
	namespace World = Manifest::World;
	Fleet fleet;
	ClientModel &model = fleet.model;
	const std::string &shipId = fleet.ids[1];
	const auto row = [&]() -> const Manifest::Client::ShipRow &
	{
		model.Refresh();
		return *std::ranges::find(model.View().ships, shipId, &Manifest::Client::ShipRow::shipId);
	};
	const auto sent = [&]() -> const World::StandingRoute *
	{ return fleet.world.Registry().try_get<const World::StandingRoute>(fleet.Entity(shipId)); };
	CHECK(row().stops.empty());

	// Nothing held by a list that is drawn again makes a draft.
	model.ChooseStop(shipId, 0, "venue", "");
	model.AdjustStop(shipId, 3, "price", 1);
	model.DropStop(shipId, 3);
	CHECK_FALSE(row().edited);

	// The first stop buys where the ship is, and the next sells the same good elsewhere.
	model.AddStop(shipId);
	REQUIRE(row().stops.size() == 1);
	CHECK(row().edited);
	CHECK(row().stops[0].venueId == kHome);
	CHECK(row().stops[0].buys);
	model.ChooseStop(shipId, 0, "item", "ItemFurs");
	model.ChooseStop(shipId, 0, "item", "ItemNothing");
	CHECK(row().stops[0].itemId == "ItemFurs");
	const auto totes = static_cast<std::int64_t>(row().stops[0].totes);
	model.AdjustStop(shipId, 0, "totes", 5);
	CHECK(static_cast<std::int64_t>(row().stops[0].totes) == totes + 5);
	model.AdjustStop(shipId, 0, "totes", -1'000);
	CHECK(row().stops[0].totes == 1);
	model.AddStop(shipId);
	REQUIRE(row().stops.size() == 2);
	CHECK(row().stops[1].itemId == "ItemFurs");
	CHECK_FALSE(row().stops[1].buys);
	CHECK(row().stops[1].venueId != kHome);
	model.ChooseStop(shipId, 1, "venue", "VenueBreidablik");
	const double price = row().stops[1].price;
	CHECK(price > 0.0);
	model.AdjustStop(shipId, 1, "price", 10);
	CHECK(row().stops[1].price == doctest::Approx(price * 1.1).epsilon(0.01));
	model.AdjustStop(shipId, 1, "price", -100'000);
	CHECK(row().stops[1].price == doctest::Approx(0.01));
	model.AdjustStop(shipId, 1, "side", 1);
	CHECK(row().stops[1].buys);
	CHECK(row().stops[1].totes > 0);
	model.AdjustStop(shipId, 1, "side", 1);
	CHECK(sent() == nullptr);

	// Applied with a policy changed too, both are the world's and neither is a draft.
	model.AdjustAutopilot(shipId, "scouting", 1);
	CHECK(row().scouting);
	CHECK(fleet.Answer(model.ApplyAutopilot(shipId)) == Result::Succeeded);
	REQUIRE(sent() != nullptr);
	CHECK(sent()->stops.size() == 2);
	CHECK(fleet.world.Registry().get<const World::Policy>(fleet.Entity(shipId)).scouting);
	CHECK_FALSE(row().edited);
	CHECK(row().stops[0].next);

	// A stop too few is refused in words and stays on the screen, and none at all takes it away.
	model.DropStop(shipId, 1);
	CHECK(fleet.Answer(model.ApplyAutopilot(shipId)) == Result::InvalidQuantity);
	CHECK(row().stops.size() == 1);
	CHECK(sent()->stops.size() == 2);
	model.DropStop(shipId, 0);
	CHECK(fleet.Answer(model.ApplyAutopilot(shipId)) == Result::Succeeded);
	CHECK(sent() == nullptr);
	CHECK_FALSE(row().edited);

	// No more than the most a route has.
	for (std::size_t added = 0; added <= World::kMostRouteStops; ++added)
		model.AddStop(shipId);
	CHECK(row().stops.size() == World::kMostRouteStops);
}


#ifdef MANIFEST_STEADY_DIRECTORY
TEST_CASE("A ship's policy is given each script the content has in turn, then none (L39)")
{
	CHECK_FALSE(Fleet{}.model.View().policyScripts);
	Fleet fleet{{MANIFEST_STEADY_DIRECTORY}};
	ClientModel &model = fleet.model;
	const std::string &shipId = fleet.ids[1];
	CHECK(model.View().policyScripts);
	const auto turned = [&]
	{
		model.AdjustAutopilot(shipId, "script", 1);
		CHECK(fleet.Answer(model.ApplyAutopilot(shipId)) == Result::Succeeded);
		const std::string script =
		    fleet.world.Registry().get<const Manifest::World::Policy>(fleet.Entity(shipId)).script;
		CHECK(
		    std::ranges::find(model.View().ships, shipId, &Manifest::Client::ShipRow::shipId)->script ==
		    script);
		return script;
	};
	CHECK(turned() == "steady");
	CHECK(turned().empty());
}
#endif


TEST_CASE(
    "A standing route that may sell a good for no more than it cost is warned of, not refused (L46)")
{
	namespace World = Manifest::World;
	Fleet fleet;
	ClientModel &model = fleet.model;
	const std::string &shipId = fleet.ids[1];
	const auto row = [&]() -> const Manifest::Client::ShipRow &
	{
		model.Refresh();
		return *std::ranges::find(model.View().ships, shipId, &Manifest::Client::ShipRow::shipId);
	};
	const std::vector<std::string> furs{"ItemFurs"};
	row();

	// A sale is offered over what the route pays, wherever and whenever it is made one.
	model.AddStop(shipId);
	model.AdjustStop(shipId, 0, "price", 100'000);
	model.AddStop(shipId);
	CHECK(row().stops[1].price > row().stops[0].price);
	CHECK(row().soldUnderCost.empty());
	model.ChooseStop(shipId, 0, "item", "ItemFurs");
	model.AdjustStop(shipId, 0, "price", 1'000);
	CHECK(row().soldUnderCost.empty());
	model.ChooseStop(shipId, 1, "item", "ItemFurs");
	const double paid = row().stops[0].price;
	CHECK(row().stops[1].price == doctest::Approx(paid * 1.01).epsilon(0.001));
	model.ChooseStop(shipId, 1, "venue", "VenueBreidablik");
	CHECK(row().stops[1].price > paid);
	model.AdjustStop(shipId, 1, "side", 1);
	CHECK(row().soldUnderCost.empty());
	model.AdjustStop(shipId, 1, "side", 1);
	CHECK(row().stops[1].price > paid);
	CHECK(row().soldUnderCost.empty());

	// At what it cost or under, it is named once, whichever stop is the cheapest.
	model.AdjustStop(shipId, 1, "price", -1);
	CHECK(row().stops[1].price == doctest::Approx(paid).epsilon(0.001));
	CHECK(row().soldUnderCost == furs);
	model.AddStop(shipId);
	model.AdjustStop(shipId, 2, "side", 1);
	model.ChooseStop(shipId, 2, "item", "ItemFurs");
	model.AdjustStop(shipId, 2, "price", -50);
	CHECK(row().soldUnderCost == furs);
	model.AdjustStop(shipId, 1, "price", 50);
	CHECK(row().soldUnderCost == furs);

	// It is set all the same, and the route flown is warned of as the draft was.
	CHECK(fleet.Answer(model.ApplyAutopilot(shipId)) == Result::Succeeded);
	CHECK_FALSE(row().edited);
	CHECK(row().stops.size() == 3);
	CHECK(row().soldUnderCost == furs);
	model.DropStop(shipId, 0);
	CHECK(row().soldUnderCost.empty());
}


TEST_CASE("The fleet's rows say where each ship is, what it is bound by and what it needs (L66)")
{
	namespace World = Manifest::World;
	Fleet fleet;
	ClientModel &model = fleet.model;
	entt::registry &registry = fleet.world.Registry();
	const FleetRow fresh = fleet.Row(1);
	CHECK(fresh.state == Manifest::Client::kDocked);
	CHECK(fresh.placeId == kHome);
	CHECK(fresh.peopled);
	CHECK(fresh.airDays > Manifest::Client::kLowOxygenDays);
	CHECK(fresh.needs.empty());
	CHECK(fleet.Row(0).chosen);
	CHECK_FALSE(fresh.chosen);

	// On its way, its time told once it cruises.
	REQUIRE(fleet.Answer(model.Travel("VenueBreidablik")) == Result::Succeeded);
	for (int step = 0; step < 60 * 600 && !fleet.Row(0).timed; ++step)
		fleet.world.Step();
	const FleetRow sent = fleet.Row(0);
	CHECK(sent.state == Manifest::Client::kUnderWay);
	CHECK(sent.placeId == "VenueBreidablik");
	CHECK(sent.leg == "Cruising");
	CHECK(sent.lanes == 0);
	REQUIRE(sent.timed);
	CHECK(sent.endsDay >= model.View().day);
	CHECK(sent.endsMinutes < 24 * 60);
	CHECK(sent.needs.empty());

	// Fixture state: each thing that needs the player, alone and then together.
	const entt::entity ship = fleet.Entity(fleet.ids[1]);
	registry.get<World::Cargo>(ship).lots = {{"ItemCopper", fresh.hold}};
	CHECK(fleet.Row(1).needs == Needs{"idle"});
	registry.emplace_or_replace<World::Policy>(ship, World::Policy{.enabled = true});
	CHECK(fleet.Row(1).policy);
	CHECK(fleet.Row(1).needs.empty());
	CHECK(fleet.Row(1).duty == Manifest::Client::kTrading);
	registry.emplace_or_replace<World::Job>(ship).phase = World::Phase::Scouting;
	CHECK(fleet.Row(1).duty == Manifest::Client::kScouting);
	registry.remove<World::Job>(ship);
	registry.emplace<World::StandingRoute>(
	    ship, World::StandingRoute{
	              {{std::string{kHome}, "ItemFurs", World::Side::Buy, 1, 1},
	               {"VenueBreidablik", "ItemFurs", World::Side::Sell, 0, 1}}});
	CHECK(fleet.Row(1).duty == Manifest::Client::kOnRoute);
	registry.remove<World::StandingRoute>(ship);
	registry.remove<World::Policy>(ship);
	CHECK(fleet.Row(1).duty.empty());
	registry.emplace_or_replace<World::Arrears>(
	    ship, World::Arrears{.owed = 1'234, .since = fleet.world.Clock().Step()});
	CHECK(fleet.Row(1).bill == 1'234);
	CHECK(fleet.Row(1).needs == Needs{"bill", "idle"});
	registry.get<World::Fuel>(ship).pellets = 0.0;
	std::ranges::fill(registry.get<World::LifeSupport>(ship).tanks, 0.001);
	const FleetRow short_ = fleet.Row(1);
	CHECK(short_.pelletsPercent == 0);
	CHECK(short_.airDays < 0.1);
	CHECK(short_.needs == Needs{"air", "fuel", "bill", "idle"});

	// Bound by a booking and by freight, which a full hold is waiting on.
	const std::uint64_t soon = fleet.world.Clock().Step() + 10'000;
	const entt::entity last = fleet.Entity(fleet.ids[2]);
	registry.get<World::Cargo>(last).lots = {{"ItemCopper", fresh.hold}};
	registry.emplace<World::Booking>(
	    last, World::Booking{
	              .venueId = "VenueVingolf",
	              .companyId = model.View().companyId,
	              .arriveBy = soon,
	              .hours = 1});
	registry.emplace<World::Freight>(
	    fleet.services.identities.MustCreate(registry, Kind::Freight, "Freight1"),
	    World::Freight{
	        .companyId = model.View().companyId,
	        .itemId = "ItemCopper",
	        .originId = kHome,
	        .destinationId = "VenueVingolf",
	        .totes = 5,
	        .state = World::TenderState::Awarded,
	        .carrierId = model.View().companyId,
	        .deliveryClose = soon,
	        .shipId = fleet.ids[2],
	        .delivered = 1});
	const FleetRow bound = fleet.Row(2);
	CHECK(bound.bookedAt == "VenueVingolf");
	REQUIRE(bound.freight.size() == 1);
	CHECK(bound.freight.front().destinationId == "VenueVingolf");
	CHECK(bound.freight.front().totes == 5);
	CHECK(bound.freight.front().delivered == 1);
	CHECK(bound.needs.empty());
}


TEST_CASE(
    "Over a server the pilot goes from ship to ship, sells the one chosen, and another trades (L66)")
{
	using namespace std::chrono_literals;
	Served served{"trading"};
	served.ProvisionPlayers();
	const std::unique_ptr<Manifest::Remote::Client> pRemote = served.Dial(served.ada);
	ClientModel model{
	    *pRemote,
	    {},
	    [](std::string_view scenario)
	    { return Manifest::Host::Validate({MANIFEST_MOD_DIRECTORY, {}, std::string{scenario}}); }};

	// The server steps against the wall clock, and the client flies its prediction beside it.
	auto due = std::chrono::steady_clock::now();
	const auto stepDuration = std::chrono::duration_cast<std::chrono::steady_clock::duration>(
	    std::chrono::duration<double>{served.pSession->World().FixedStep()});
	std::shared_ptr<Manifest::Client::Prediction> pShown;
	std::optional<Jettison::Sim::Stepper> stepper;
	const auto until = [&](const std::function<bool()> &done)
	{
		const auto deadline = std::chrono::steady_clock::now() + 20s;
		while (!done() && std::chrono::steady_clock::now() < deadline)
		{
			served.pServer->Poll(0ms);
			for (; std::chrono::steady_clock::now() >= due; due += stepDuration)
				served.Step();
			model.Refresh();
			if (model.Predicting() != pShown)
			{
				stepper.reset();
				pShown = model.Predicting();
				if (pShown)
					stepper.emplace(pShown->World(), [pStepped = pShown.get()] { pStepped->Step(); });
			}
			if (stepper)
				(void)stepper->Advance(pShown->Seconds(stepper->Alpha()));
			if (model.AtHelm())
				(void)model.Pilot({});
			std::this_thread::sleep_until(due);
		}
		return done();
	};
	const auto answered = [&](const Receipt &receipt)
	{
		REQUIRE(receipt.status == Receipt::Status::Queued);
		REQUIRE(until([&] { return !model.Waiting(); }));
		return model.LastResult();
	};
	REQUIRE(until([&] { return !model.View().ships.empty(); }));
	entt::registry &registry = served.pSession->World().Registry();
	const Manifest::World::Identities &identities =
	    Manifest::Host::HostedServices(*served.pSession).identities;
	Outfit(registry, identities, model);
	model.ShowTreesOf(std::string{Manifest::Client::kStationTrees});
	for (std::size_t owned = 2; owned <= 3; ++owned)
	{
		REQUIRE(answered(model.BuyShip(kStarter)) == Result::Succeeded);
		REQUIRE(until([&] { return model.View().ships.size() == owned; }));
	}
	std::vector<std::string> ids;
	for (const Manifest::Client::ShipRow &ship : model.View().ships)
		ids.push_back(ship.shipId);
	const auto helmed = [&](const std::string &id)
	{ return registry.all_of<Jettison::Sim::Helm>(identities.Require(Kind::Ship, id)); };

	// The third trades by its policy from here on.
	model.ChooseShip(ids[2]);
	REQUIRE(answered(model.SetAutopilot(true)) == Result::Succeeded);
	model.ChooseShip(ids[0]);

	// The first undocked and flown, then the second chosen at its helm: the first is let go of, and its
	// Flights still on the way are not taken for the second's.
	REQUIRE(answered(model.Helm(true)) == Result::Succeeded);
	REQUIRE(until([&] { return model.AtHelm() && model.Predicted() != nullptr; }));
	REQUIRE(answered(model.Undock()) == Result::Succeeded);
	REQUIRE(until([&] { return ChosenShip(model.View())->dockedAt.empty(); }));
	model.ChooseShip(ids[1]);
	CHECK_FALSE(model.AtHelm());
	CHECK(model.Predicted() == nullptr);
	bool flown = false;
	REQUIRE(until(
	    [&]
	    {
		    flown = flown || model.AtHelm();
		    return !helmed(ids[0]);
	    }));
	CHECK_FALSE(flown);

	// Taken at once, the second is predicted, and it is the second.
	REQUIRE(answered(model.Helm(true)) == Result::Succeeded);
	REQUIRE(until([&] { return model.AtHelm() && model.Predicted() != nullptr; }));
	CHECK(model.Predicted()->Newest().ship.shipId == ids[1]);
	CHECK(helmed(ids[1]));
	CHECK_FALSE(helmed(ids[0]));

	// A journey quoted is the chosen ship's: docked at home, where the first no longer is.
	model.WatchRoutes(true);
	REQUIRE(until([&] { return model.Snapshot().tripsOf == ids[1] && !model.View().routes.empty(); }));

	// Sold from under its pilot, the first is chosen again and can be flown.
	REQUIRE(answered(model.SellShip(ids[1])) == Result::Succeeded);
	REQUIRE(until([&] { return model.View().ships.size() == 2; }));
	CHECK(ChosenShip(model.View())->shipId == ids[0]);
	CHECK(ChosenShip(model.View())->dockedAt.empty());
	REQUIRE(until([&] { return !model.AtHelm() && model.Predicted() == nullptr; }));
	REQUIRE(answered(model.Helm(true)) == Result::Succeeded);
	REQUIRE(until([&] { return model.AtHelm() && model.Predicted() != nullptr; }));
	CHECK(model.Predicted()->Newest().ship.shipId == ids[0]);

	// Meanwhile the third has bought, or set out, by itself.
	const auto trading = [&]
	{
		const Manifest::Client::FleetScreen fleet = model.Ships();
		const FleetRow &third = fleet.ships.back();
		REQUIRE(third.shipId == ids[2]);
		return third.policy && (third.aboard > 0 || third.state != Manifest::Client::kDocked);
	};
	CHECK(until(trading));
}
