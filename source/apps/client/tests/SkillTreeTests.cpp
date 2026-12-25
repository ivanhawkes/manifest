#include "RemoteFixture.h"
#include "TestHelpers.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include <jettison/host/Session.h>
#include <jettison/reflect/Reflect.h>
#include <jettison/sim/SimWorld.h>

#include <manifest/client/ClientModel.h>
#include <manifest/client/SkillTree.h>
#include <manifest/host/Start.h>
#include <manifest/procurement/Procurement.h>
#include <manifest/query/Query.h>
#include <manifest/remote/Client.h>
#include <manifest/world/State.h>

using Manifest::Client::ClientModel;
using Manifest::Client::PlaceTree;
using Manifest::Client::TreeCell;
using Manifest::Client::TreeConnector;
using Manifest::Client::TreeDetail;
using Manifest::Client::TreeItem;
using Manifest::Client::TreeLayout;
using Manifest::Client::TreeNode;
using Manifest::Command::Receipt;
using Manifest::Command::Result;

namespace
{
constexpr const char *kHolds = "SkillShipCargoHolds";
constexpr const char *kLife = "SkillShipLifeSupport";
constexpr const char *kAlgae = "SkillShipAlgaeRecycler";
constexpr const char *kEast = "RegionGlaukosEast";
constexpr const char *kSmelting = "SkillSmelting";
constexpr const char *kRemediation = "FacilityRemediation";
constexpr const char *kHome = "VenueKaupangr";
constexpr const char *kLines = "SkillYardOutfitting";
constexpr const char *kRefit = "SkillYardRefitDocks";
constexpr const char *kStores = "SkillYardWarehousing";
constexpr const char *kDock = "SkillYardDrydock";


TreeNode NodeOf(const ClientModel &model, std::string_view id)
{
	const auto &nodes = model.Trees().nodes;
	const auto node = std::ranges::find(nodes, id, &TreeNode::id);
	REQUIRE(node != nodes.end());
	return *node;
}


// What holds of every tree: no two items in one cell, and every line leading to a later column.
void CheckPlaced(const TreeLayout &layout)
{
	for (std::size_t one = 0; one < layout.cells.size(); ++one)
	{
		CHECK(layout.cells[one].column < layout.columns);
		CHECK(layout.cells[one].row < layout.rows);
		CHECK(std::ranges::count(layout.cells, layout.cells[one]) == 1);
	}
	for (const TreeConnector &connector : layout.connectors)
		CHECK(layout.cells[connector.from].column < layout.cells[connector.to].column);
}
} // namespace


TEST_CASE("A tree is placed by what its items need, each past all of them and none on another")
{
	// Two that stand alone; a chain with a branch, whose last needs both its first and its second; and
	// one that either of two gives.
	const std::vector<TreeItem> items{
	    {"Alone", {}},
	    {"Root", {}},
	    {"Side", {{"Root"}}},
	    {"Next", {{"Root"}}},
	    {"Last", {{"Root"}, {"Next"}}},
	    {"Either", {{"Side", "Last"}}},
	    {"Other", {{"NotInTheTree"}}}};
	const TreeLayout layout = PlaceTree(items);
	CheckPlaced(layout);
	CHECK(layout.cells[0] == TreeCell{0, 0});
	CHECK(layout.cells[6] == TreeCell{1, 0});
	CHECK(layout.cells[1] == TreeCell{0, 1});
	CHECK(layout.cells[2].column == 1);
	CHECK(layout.cells[3].column == 1);
	CHECK(layout.cells[4].column == 2);

	// The nearest of the two that give it.
	CHECK(layout.cells[5].column == 2);

	// Root's line to Last is Next's already.
	const auto joined = [&](std::size_t from, std::size_t to)
	{
		return std::ranges::any_of(
		    layout.connectors, [&](const TreeConnector &connector)
		    { return connector.from == from && connector.to == to; });
	};
	CHECK(joined(1, 3));
	CHECK(joined(3, 4));
	CHECK_FALSE(joined(1, 4));
	CHECK(joined(2, 5));
	CHECK_FALSE(joined(4, 5));

	// Items that need each other end somewhere, and nothing at all is nothing.
	CheckPlaced(PlaceTree(std::vector<TreeItem>{{"One", {{"Two"}}}, {"Two", {{"One"}}}}));
	CHECK(PlaceTree({}).rows == 0);
}


TEST_CASE("Two items' lines turn in lanes of their own, and a tall tree goes on beside itself")
{
	const TreeLayout crossed = PlaceTree(
	    std::vector<TreeItem>{{"A", {}}, {"B", {}}, {"C", {{"A"}, {"B"}}}, {"D", {{"A"}, {"B"}}}});
	CheckPlaced(crossed);
	for (const TreeConnector &one : crossed.connectors)
		for (const TreeConnector &other : crossed.connectors)
			if (one.from != other.from && one.lanes > 1 && other.lanes > 1)
				CHECK(one.lane != other.lane);

	constexpr int kPairs = 14;
	std::vector<TreeItem> pairs;
	for (int pair = 0; pair < kPairs; ++pair)
	{
		pairs.push_back({"First" + std::to_string(pair), {}});
		pairs.push_back({"Then" + std::to_string(pair), {{"First" + std::to_string(pair)}}});
	}
	const TreeLayout tall = PlaceTree(pairs);
	CheckPlaced(tall);
	CHECK(tall.rows == kPairs / 2);
	CHECK(tall.columns == 5);
}


// The ships' tree over a trading world, each refusal said before it is asked for, and each system
// bought from it.
TEST_CASE("The ships' tree shows what a ship can be fitted with, why not, and buys it")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Jettison::Sim::SimWorld &world = session->World();
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*session);
	entt::registry &registry = world.Registry();
	ClientModel model{world, services};
	const auto answer = [&](const Receipt &receipt)
	{
		REQUIRE(receipt.status == Receipt::Status::Queued);
		world.Step();
		model.Refresh();
		REQUIRE(model.LastResult());
		return *model.LastResult();
	};
	const auto choose = [&](const char *pNode) -> const TreeDetail &
	{
		model.ChooseNode(pNode);
		model.Refresh();
		REQUIRE(model.Trees().detail.id == pNode);
		return model.Trees().detail;
	};
	const auto refused = [&](const char *pNode, std::vector<std::string> expected)
	{
		CHECK(choose(pNode).refusals == expected);
		CHECK(choose(pNode).buyable == expected.empty());
	};

	// Nothing before a company, nor while the window is not shown.
	model.WatchTrees(true);
	model.Refresh();
	CHECK(model.Trees().nodes.empty());
	REQUIRE(answer(model.Provision("Ada", "Ada Co", "Kestrel")) == Result::Succeeded);
	CHECK(model.Trees().nodes.size() == 26);
	model.WatchTrees(false);
	model.Refresh();
	CHECK(model.Trees().nodes.empty());
	model.WatchTrees(true);
	model.Refresh();
	REQUIRE(model.Trees().subjects.size() == 1);
	CHECK(model.Trees().subjects.front().name == "Kestrel");
	CHECK(model.Trees().subjects.front().chosen);

	Manifest::World::Account &account = registry.get<Manifest::World::Account>(
	    services.identities.Require(Manifest::World::Kind::CompanyAccount, model.View().companyId));
	const std::int64_t price = choose(kHolds).cost;
	CHECK(price > 0);

	// Short of its price, and with no Life Support for the recycler; one no offer sells says only that.
	account.balance = price - 1;
	model.Refresh();
	refused(kHolds, {"credits"});
	CHECK(choose(kHolds).shortOf == 1);
	CHECK(NodeOf(model, kHolds).state == "wanting");
	CHECK(NodeOf(model, kHolds).cost == price);
	CHECK(NodeOf(model, kHolds).poor);
	CHECK(NodeOf(model, kAlgae).state == "locked");
	CHECK(NodeOf(model, kAlgae).cost == 0);
	CHECK(answer(model.FitSystem(kHolds)) == Result::InsufficientFunds);
	account.balance = 1'000'000;
	model.Refresh();
	refused(kAlgae, {"needs"});
	REQUIRE(choose(kAlgae).needs.size() == 1);
	CHECK(choose(kAlgae).needs.front().id == kLife);
	CHECK_FALSE(choose(kAlgae).needs.front().met);
	CHECK(answer(model.FitSystem(kAlgae)) == Result::NotFittable);
	CHECK_FALSE(choose("SkillShipTraderAI").offered);
	CHECK_FALSE(NodeOf(model, "SkillShipTraderAI").offered);
	CHECK(NodeOf(model, "SkillShipTraderAI").state == "locked");
	CHECK(choose("SkillShipTraderAI").refusals.empty());
	CHECK_FALSE(choose("SkillShipTraderAI").buyable);
	CHECK(model.FitSystem("SkillShipTraderAI").status == Receipt::Status::Refused);
	CHECK(model.LastResult() == Result::UnknownTarget);

	// Priced by the station's share and its refit docks, the quote sent the one shown; and not sold at
	// one without outfitting lines.
	const entt::entity market =
	    services.identities.Require(Manifest::World::Kind::Market, model.View().ships.front().dockedAt);
	auto &posted = registry.get<Manifest::World::Fees>(market);
	auto &upgrades = registry.get<Manifest::World::Systems>(market);
	CHECK(price == 27'000);
	CHECK(choose(kHolds).share == 5'400);
	CHECK(choose(kHolds).undiscounted == 0);
	posted.upgradeShareBps = 500;
	CHECK(answer(model.FitSystem(kHolds)) == Result::InvalidPrice);
	CHECK(choose(kHolds).cost == 22'950);
	CHECK(choose(kHolds).share == 1'350);
	CHECK(choose(kHolds).shareBps == 500);
	const Manifest::World::Systems lines = upgrades;
	upgrades.fitted.push_back({"SkillYardRefitDocks", 1});
	CHECK(choose(kHolds).cost == 20'655);
	CHECK(choose(kHolds).undiscounted == 22'950);
	upgrades.fitted.clear();
	refused(kHolds, {"noLines"});
	CHECK(choose(kHolds).cost == price);
	CHECK(choose(kHolds).shareBps == 0);
	CHECK(answer(model.FitSystem(kHolds)) == Result::WrongVenue);
	upgrades = lines;
	posted.upgradeShareBps = 2000;

	// The hold in totes, bought and complete at the one tier sold.
	refused(kHolds, {});
	CHECK(NodeOf(model, kHolds).state == "open");
	CHECK(choose(kHolds).stat == "hold");
	CHECK(choose(kHolds).now == 160.0);
	CHECK(choose(kHolds).next == 2'560.0);
	const std::int64_t before = model.View().credits;
	CHECK(answer(model.FitSystem(kHolds)) == Result::Succeeded);
	CHECK(model.View().credits == before - price);
	CHECK(NodeOf(model, kHolds).state == "complete");
	CHECK(NodeOf(model, kHolds).pips == std::vector<int>{1});
	CHECK(choose(kHolds).now == 2'560.0);
	CHECK(choose(kHolds).cost == 0);
	CHECK(answer(model.FitSystem(kHolds)) == Result::NotFittable);

	// Tonnes of reaction mass, days of oxygen, tier by tier, and the percent of the air recycled.
	CHECK(choose("SkillShipFuelBunkers").stat == "tanks");
	CHECK(choose("SkillShipFuelBunkers").next == choose("SkillShipFuelBunkers").now + 18.0);
	CHECK(answer(model.FitSystem("SkillShipFuelBunkers")) == Result::Succeeded);
	const double days = choose(kLife).now;
	CHECK(choose(kLife).stat == "oxygen");
	CHECK(choose(kLife).next == days + 15.0);
	const auto lit = [&model]
	{ return std::ranges::count(model.Trees().links, true, &Manifest::Client::TreeLink::lit); };
	const auto unlit = lit();
	CHECK(answer(model.FitSystem(kLife)) == Result::Succeeded);
	CHECK(lit() == unlit + 1);
	CHECK(NodeOf(model, kLife).state == "partial");
	CHECK(NodeOf(model, kLife).pips == std::vector<int>{1, 0, 0});
	CHECK(choose(kLife).now == days + 15.0);
	CHECK(choose(kAlgae).needs.front().met);
	CHECK(choose(kAlgae).stat == "recycler");
	CHECK(choose(kAlgae).now == 0.0);
	CHECK(choose(kAlgae).next == doctest::Approx(25.0));
	CHECK(answer(model.FitSystem(kAlgae)) == Result::Succeeded);
	CHECK(choose(kAlgae).now == doctest::Approx(25.0));

	// Away from a station nothing is fitted.
	model.WatchRoutes(true);
	std::optional<std::string> going;
	model.Refresh();
	for (const Manifest::Client::RouteGroup &group : model.View().routes)
		for (const Manifest::Client::RouteRow &route : group.venues)
			if (!going && route.refusal.empty())
				going = route.venueId;
	REQUIRE(going);
	CHECK(answer(model.Travel(*going)) == Result::Succeeded);
	while (!model.View().ships.front().dockedAt.empty())
	{
		refused(kLife, {"settingOut"});
		world.Step();
		model.Refresh();
	}
	refused(kLife, {"notDocked"});
	CHECK(answer(model.FitSystem(kLife)) == Result::NotDocked);
}


TEST_CASE("Over a server the ships' tree is the scenario's, and buys as it does alone")
{
	Manifest::Test::Served served{"trading"};
	const std::unique_ptr<Manifest::Remote::Client> pRemote = served.Dial(served.ada);
	ClientModel model{
	    *pRemote,
	    {},
	    [&served](std::string_view)
	    { return Manifest::Host::HostedServices(*served.pSession).fleet.Content(); }};
	model.WatchTrees(true);
	const auto until = [&](auto done)
	{
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
		while (!done() && std::chrono::steady_clock::now() < deadline)
		{
			served.pServer->Poll(std::chrono::milliseconds{1});
			served.Step();
			model.Refresh();
		}
		return done();
	};
	REQUIRE(until([&] { return model.Principal() == "Ada"; }));
	CHECK(model.Provision("Ada", "Ada Co", "Kestrel").status == Receipt::Status::Queued);
	REQUIRE(until([&] { return model.View().provisioned; }));
	model.ChooseNode(kLife);
	REQUIRE(until([&] { return model.Trees().detail.id == kLife; }));
	REQUIRE(model.Trees().detail.buyable);
	CHECK(model.FitSystem(kLife).status == Receipt::Status::Queued);
	REQUIRE(until([&] { return !model.Waiting(); }));
	CHECK(model.LastResult() == Result::Succeeded);
	CHECK(until([&] { return NodeOf(model, kLife).rank == 1; }));
}


// The stations' tree over a trading world: what the station a ship is docked at has, then, once the
// player operates it, what it could, for goods in its warehouse, and its share of ships' upgrades.
TEST_CASE("The stations' tree shows any docked there what it has, and buys for its operator alone")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Jettison::Sim::SimWorld &world = session->World();
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*session);
	entt::registry &registry = world.Registry();
	ClientModel model{world, services};
	const auto answer = [&](const Receipt &receipt)
	{
		REQUIRE(receipt.status == Receipt::Status::Queued);
		world.Step();
		model.Refresh();
		REQUIRE(model.LastResult());
		return *model.LastResult();
	};
	const auto choose = [&](const char *pNode) -> const TreeDetail &
	{
		model.ChooseNode(pNode);
		model.Refresh();
		REQUIRE(model.Trees().detail.id == pNode);
		return model.Trees().detail;
	};
	const auto entity = [&](Manifest::World::Kind kind, const std::string &id)
	{ return services.identities.Require(kind, id); };
	using Refusals = std::vector<std::string>;
	using Manifest::World::Kind;

	const Manifest::Client::SystemTree tree =
	    Manifest::Client::MakeStationTree(services.fleet.Content());
	CHECK(tree.skills.size() == 5);
	CheckPlaced(tree.layout);

	REQUIRE(answer(model.Provision("Ada", "Ada Co", "Kestrel")) == Result::Succeeded);
	model.WatchTrees(true);
	model.ShowTreesOf(std::string{Manifest::Client::kStationTrees});
	model.Refresh();
	REQUIRE(model.Trees().subjects.size() == 1);
	CHECK(model.Trees().subjects.front().id == kHome);
	CHECK(model.Trees().subjects.front().mark == Manifest::Client::kDockedMark);
	CHECK_FALSE(model.Trees().operated);
	CHECK(model.Trees().sells);
	CHECK(model.Trees().share.bps == 2'000);
	CHECK(NodeOf(model, kLines).state == "complete");
	CHECK(choose(kLines).now == 20.0);
	CHECK(choose(kRefit).refusals == Refusals{"notOperator"});
	CHECK(choose(kRefit).goods.empty());
	CHECK(answer(model.FitStation(kRefit)) == Result::NotAuthorised);
	model.SetShare(kHome, "share", 0);
	model.Refresh();
	CHECK(model.Trees().share.bps == 2'000);

	// Fixture state: the player directs the Port Authority, which runs four of its stations.
	registry
	    .get<Manifest::World::Organisation>(entity(Kind::Organisation, "OrganisationAlbaPortAuthority"))
	    .principalId = "Ada";
	model.Refresh();
	REQUIRE(model.Trees().subjects.size() == 4);
	CHECK(
	    std::ranges::count(
	        model.Trees().subjects, Manifest::Client::kOperatedMark,
	        &Manifest::Client::TreeSubject::mark) == 4);
	model.ChooseTree(kHome);
	model.Refresh();
	CHECK(model.Trees().subjectId == kHome);
	CHECK(model.Trees().operated);

	// Short of its goods, held some and held all; one no offer sells says only that.
	auto &holdings =
	    registry.get<Manifest::World::Stock>(entity(Kind::Company, model.View().companyId)).holdings;
	CHECK(choose(kRefit).refusals == Refusals{"goods"});
	holdings = {
	    {kHome, "ItemMachinery", 20, 0}, {kHome, "ItemRobots", 5, 0}, {kHome, "ItemSteel", 29, 0}};
	CHECK(choose(kRefit).refusals == Refusals{"goods"});
	const auto &goods = choose(kRefit).goods;
	const auto steel = std::ranges::find(goods, "ItemSteel", &Manifest::Client::TreeGood::itemId);
	REQUIRE(steel != goods.end());
	CHECK(steel->held == 29);
	CHECK(steel->totes == 30);
	CHECK(answer(model.FitStation(kRefit)) == Result::InsufficientStock);
	holdings.back().available = 30;
	CHECK(choose(kRefit).buyable);
	CHECK(NodeOf(model, kRefit).state == "open");
	CHECK(answer(model.FitStation(kRefit)) == Result::Succeeded);
	CHECK(NodeOf(model, kRefit).state == "complete");
	CHECK(holdings.empty());
	CHECK_FALSE(choose("SkillYardModularHulls").offered);
	CHECK(choose("SkillYardModularHulls").refusals.empty());
	CHECK(choose(kStores).now == 2'000.0);
	CHECK(choose(kStores).next == 4'000.0);
	CHECK(choose(kStores).nowEach == 200.0);
	CHECK(choose(kStores).nextEach == 400.0);

	// The share, changed on the screen, at the refit docks' lower price, and posted.
	model.AdjustVenue(kHome, "share", -1);
	model.Refresh();
	CHECK(model.Trees().share.bps == 1'990);
	CHECK(model.Trees().shareEdited);
	CHECK(model.Trees().share.price == 24'276);
	CHECK(answer(model.ApplyVenue(kHome)) == Result::Succeeded);
	CHECK_FALSE(model.Trees().shareEdited);
	CHECK(choose(kLines).now == doctest::Approx(19.9));

	// Without its lines it sells nothing, and nothing can follow them.
	registry.get<Manifest::World::Systems>(entity(Kind::Market, kHome)).fitted.clear();
	CHECK(choose(kRefit).refusals == Refusals{"stationNeeds", "goods"});
	CHECK(NodeOf(model, kRefit).state == "locked");
	CHECK_FALSE(model.Trees().sells);
}


// The dry dock's part of it, each reason it shows for not selling a ship held to the command's answer.
TEST_CASE("A dry dock's window sells ships and buys them back, refusing what the commands would (L48)")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Jettison::Sim::SimWorld &world = session->World();
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*session);
	entt::registry &registry = world.Registry();
	ClientModel model{world, services};
	using Manifest::World::Kind;
	using Refusals = std::vector<std::string>;
	const auto entity = [&](Kind kind, const std::string &id)
	{ return services.identities.Require(kind, id); };
	const auto answer = [&](const Receipt &receipt)
	{
		REQUIRE(receipt.status == Receipt::Status::Queued);
		world.Step();
		model.Refresh();
		REQUIRE(model.LastResult());
		return *model.LastResult();
	};
	const auto dock = [&]() -> const TreeDetail &
	{
		model.Refresh();
		REQUIRE(model.Trees().detail.id == kDock);
		return model.Trees().detail;
	};
	// The starter as it is sold there, after the compact, which is cheaper.
	const auto starter = [&]() -> const Manifest::Client::HullForSale &
	{
		return *std::ranges::find(
		    dock().hulls, "HullLoneTraderStarter", &Manifest::Client::HullForSale::hullId);
	};
	REQUIRE(answer(model.Provision("Ada", "Ada Co", "Kestrel")) == Result::Succeeded);
	model.WatchTrees(true);
	model.ShowTreesOf(std::string{Manifest::Client::kStationTrees});
	model.ChooseNode(kDock);
	std::int64_t &credits =
	    registry.get<Manifest::World::Account>(entity(Kind::CompanyAccount, model.View().companyId))
	        .balance;
	CHECK_FALSE(dock().yard);
	CHECK(answer(model.BuyShip("HullLoneTraderStarter")) == Result::WrongVenue);

	// Fixture state: the station has a dry dock.
	registry.get<Manifest::World::Systems>(entity(Kind::Market, kHome)).fitted = {
	    {kDock, 1}, {kLines, 1}};
	credits = 34'990;
	REQUIRE(dock().yard);
	REQUIRE(dock().hulls.size() == services.fleet.Content().hullsForSale.size());
	CHECK(dock().hulls.front().hullId == "HullCompactSingle");
	CHECK(dock().hulls.front().hold == 32);
	CHECK(dock().hulls.front().shortOf == 10);
	CHECK(dock().newName.empty());
	credits = 59'990;
	CHECK(starter().price == 60'000);
	CHECK(starter().shortOf == 10);
	CHECK(starter().refusals.empty());
	CHECK_FALSE(starter().buyable);
	CHECK(answer(model.BuyShip("HullLoneTraderStarter")) == Result::InsufficientFunds);
	REQUIRE(dock().ships.size() == 1);
	CHECK(dock().ships.front().refusals == Refusals{"last"});
	CHECK(dock().ships.front().displayName == "Kestrel");
	const std::string kestrel = dock().ships.front().shipId;
	CHECK(answer(model.SellShip(kestrel)) == Result::NotForSale);

	// Cheaper by its operator's share, and bought at what the window shows.
	CHECK(
	    model.Trees().shipShare ==
	    Manifest::Client::ShareRow{2'000, 150, 300, "HullCompactSingle", 35'000, 7'000});
	registry.get<Manifest::World::Fees>(entity(Kind::Market, kHome)).shipShareBps = 1'000;
	CHECK(starter().price == 54'000);
	CHECK(starter().buyable);
	CHECK(dock().newName == model.View().companyName + " 2");
	REQUIRE(answer(model.BuyShip("HullLoneTraderStarter", "Skylark")) == Result::Succeeded);
	CHECK(credits == 5'990);
	REQUIRE(dock().ships.size() == 2);
	CHECK(dock().ships.back().displayName == "Skylark");
	CHECK(dock().ships.front().sellable);

	// Each thing the ship may hold, shown and refused.
	const entt::entity ship = entity(Kind::Ship, kestrel);
	const auto refused = [&](const char *pReason, Result expected)
	{
		CAPTURE(pReason);
		CHECK(dock().ships.front().refusals == Refusals{pReason});
		CHECK_FALSE(dock().ships.front().sellable);
		CHECK(answer(model.SellShip(kestrel)) == expected);
	};
	const auto holding = [&](const char *pReason, const auto &component)
	{
		using Held = std::remove_cvref_t<decltype(component)>;
		registry.emplace_or_replace<Held>(ship, component);
		refused(pReason, Result::Encumbered);
		registry.remove<Held>(ship);
	};
	const std::uint64_t soon = world.Clock().Step() + 10'000;
	registry.get<Manifest::World::Cargo>(ship).lots = {{"ItemCopper", 1}};
	refused("cargo", Result::Encumbered);
	registry.get<Manifest::World::Cargo>(ship).lots.clear();
	holding("debt", Manifest::World::Arrears{.owed = 1, .since = world.Clock().Step()});
	holding("debt", Manifest::World::Damage{.bill = 1});
	holding("claim", Manifest::World::Insurance{.claim = 1});
	holding(
	    "booked", Manifest::World::Booking{
	                  .venueId = "VenueVingolf",
	                  .companyId = model.View().companyId,
	                  .arriveBy = soon,
	                  .hours = 1});
	const entt::entity freight = services.identities.MustCreate(registry, Kind::Freight, "Freight1");
	registry.emplace<Manifest::World::Freight>(
	    freight, Manifest::World::Freight{
	                 .companyId = model.View().companyId,
	                 .itemId = "ItemCopper",
	                 .originId = kHome,
	                 .destinationId = "VenueVingolf",
	                 .totes = 1,
	                 .state = Manifest::World::TenderState::Awarded,
	                 .carrierId = model.View().companyId,
	                 .deliveryClose = soon,
	                 .shipId = kestrel});
	refused("freight", Result::Encumbered);
	services.identities.Destroy(registry, freight);
	registry.get<Manifest::World::LifeSupport>(ship).servicedUntil = soon;
	refused("serviced", Result::InService);
	registry.get<Manifest::World::LifeSupport>(ship).servicedUntil = 0;

	// The player is asked before it is sold, and asked again after looking elsewhere.
	model.AskSale(kestrel);
	CHECK(dock().ships.front().asked);
	CHECK_FALSE(dock().ships.back().asked);
	model.ChooseNode(kDock);
	CHECK_FALSE(dock().ships.front().asked);
	CHECK(dock().ships.front().resale == 30'000);
	CHECK(answer(model.SellShip(kestrel)) == Result::Succeeded);
	CHECK(credits == 35'990);
	REQUIRE(dock().ships.size() == 1);
	CHECK(dock().ships.front().refusals == Refusals{"last"});

	// A private port that denies the company, which none of this world's is, and a public one, which
	// admits every company whatever its terms say.
	credits = 1'000'000;
	registry.emplace_or_replace<Manifest::World::Terms>(
	    entity(Kind::Market, kHome), Manifest::World::Terms{.denied = {model.View().companyId}});
	CHECK(dock().hulls.front().buyable);
	const Manifest::Query::Snapshot seen =
	    Manifest::Query::Observe(world, services.identities, {.id = model.Principal()});
	Manifest::Content::ContentSet content = services.fleet.Content();
	std::ranges::find(
	    content.scenarios.at(content.scenario).venues, kHome,
	    &Manifest::Content::VenueDefinition::venueId)
	    ->isPublic = false;
	Manifest::Client::TreeScreen screen;
	Manifest::Client::ShowStationTree(
	    screen, Manifest::Client::MakeStationTree(content), content, seen, kHome, false, kDock);
	CHECK(screen.detail.hulls.front().refusals == Refusals{"denied"});

	// A fleet as large as a company may buy.
	while (dock().ships.size() < services.fleet.Content().tuning.company.mostShips)
		REQUIRE(answer(model.BuyShip("HullLoneTraderStarter")) == Result::Succeeded);
	CHECK(dock().hulls.front().refusals == Refusals{"fleet"});
	CHECK(answer(model.BuyShip("HullLoneTraderStarter")) == Result::LimitReached);
}


// The compact is flown as any ship is once it is the first of the company's, which the client flies:
// bought at a dry dock and the starter sold there, it goes to another station and docks (L119).
TEST_CASE("The compact is bought, the starter sold, and it flies to another station in the client")
{
	using Manifest::World::Kind;
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Jettison::Sim::SimWorld &world = session->World();
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*session);
	ClientModel model{world, services};
	const auto answer = [&](const Receipt &receipt)
	{
		REQUIRE(receipt.status == Receipt::Status::Queued);
		world.Step();
		model.Refresh();
		REQUIRE(model.LastResult());
		return *model.LastResult();
	};
	const auto entity = [&](Kind kind, const std::string &id)
	{ return services.identities.Require(kind, id); };
	REQUIRE(answer(model.Provision("Ada", "Ada Co", "Kestrel")) == Result::Succeeded);

	// Fixture state: a dry dock where the player starts, and credits for the ship and its journey.
	world.Registry().get<Manifest::World::Systems>(entity(Kind::Market, "VenueKaupangr")).fitted = {
	    {"SkillYardDrydock", 1}, {"SkillYardOutfitting", 1}};
	world.Registry()
	    .get<Manifest::World::Account>(entity(Kind::CompanyAccount, model.View().companyId))
	    .balance = 40'000;
	model.WatchTrees(true);
	model.ShowTreesOf(std::string{Manifest::Client::kStationTrees});
	model.ChooseNode("SkillYardDrydock");
	model.Refresh();
	const std::string starter = model.View().ships.front().shipId;
	REQUIRE(answer(model.BuyShip("HullCompactSingle", "Snail")) == Result::Succeeded);
	REQUIRE(answer(model.SellShip(starter)) == Result::Succeeded);
	REQUIRE(model.View().ships.size() == 1);
	const Manifest::Client::ShipRow &compact = model.View().ships.front();
	CHECK(compact.displayName == "Snail");
	CHECK(compact.hullId == "HullCompactSingle");
	CHECK(compact.hold == 32);

	REQUIRE(answer(model.Travel("VenueBreidablik")) == Result::Succeeded);
	CHECK(model.UnderWay());
	model.SetFastForward(true);
	for (int frame = 0; frame < 10'000 && model.UnderWay(); ++frame)
		(void)model.FastForward(std::chrono::milliseconds{50});
	model.Refresh();
	CHECK(compact.dockedAt == "VenueBreidablik");
	CHECK(compact.leg == "Arrived");
}


// A region's tree over the governance world: nothing of one the player does not govern, then, bought,
// what it knows, builds and could, the queue it is given, and why not.
TEST_CASE("A region's tree shows its governor what it knows, builds and can queue, and no one else")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "governance"});
	Jettison::Sim::SimWorld &world = session->World();
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*session);
	entt::registry &registry = world.Registry();
	ClientModel model{world, services};
	const auto answer = [&](const Receipt &receipt)
	{
		REQUIRE(receipt.status == Receipt::Status::Queued);
		world.Step();
		model.Refresh();
		REQUIRE(model.LastResult());
		return *model.LastResult();
	};
	const auto choose = [&](const char *pNode) -> const TreeDetail &
	{
		model.ChooseNode(pNode);
		model.Refresh();
		REQUIRE(model.Trees().detail.id == pNode);
		return model.Trees().detail;
	};
	const auto queue = [&](const char *pNode)
	{
		REQUIRE(choose(pNode).buyable);
		return answer(model.QueueProject(choose(pNode).projectId));
	};

	// Every item the projects give, once, placed, a remediation where one can be built alone.
	const Manifest::Client::RegionTree tree =
	    Manifest::Client::MakeRegionTree(services.fleet.Content(), false);
	CHECK(tree.items.size() == 42);
	CheckPlaced(tree.layout);
	const Manifest::Client::RegionTree restorable =
	    Manifest::Client::MakeRegionTree(services.fleet.Content(), true);
	CHECK(restorable.items.size() == 43);
	CheckPlaced(restorable.layout);

	REQUIRE(answer(model.Provision("Ada", "Ada Co", "Kestrel")) == Result::Succeeded);
	model.WatchTrees(true);
	model.ShowTreesOf(std::string{Manifest::Client::kRegionTrees});
	model.ChooseTree(kEast);
	model.Refresh();
	CHECK(model.Trees().subjects.size() == 5);
	CHECK(model.Trees().subjectId == kEast);
	CHECK_FALSE(model.Trees().known);
	CHECK(model.Trees().nodes.empty());
	CHECK(model.Trees().queue.empty());
	CHECK(model.Trees().treasury == 0);
	CHECK(answer(model.QueueProject("ProjectSmelting2")) == Result::NotAuthorised);
	model.AdjustSpendingLimit(1);
	CHECK(answer(model.SetDevelopment(true)) == Result::NotAuthorised);
	CHECK(model.Trees().spendingLimit == 0);

	registry
	    .get<Manifest::World::Account>(
	        services.identities.Require(Manifest::World::Kind::CompanyAccount, model.View().companyId))
	    .balance = 100'000'000;
	model.Refresh();
	REQUIRE(answer(model.BuyRegion(kEast)) == Result::Succeeded);
	REQUIRE(model.Trees().known);
	CHECK(model.Trees().treasury > 0);

	// Its development policy, off, with a limit filled in: set, changed on the screen until it is sent,
	// never to one that buys nothing, and turned off with its limit kept.
	CHECK(model.Trees().tendering == "off");
	CHECK(model.Trees().spendingLimit == 500'000);
	const auto adjust = [&model](std::int64_t steps)
	{
		model.AdjustSpendingLimit(steps);
		model.Refresh();
	};
	adjust(1);
	CHECK(model.Trees().spendingLimit == 550'000);
	CHECK_FALSE(model.Trees().limitEdited);
	REQUIRE(answer(model.SetDevelopment(true)) == Result::Succeeded);
	CHECK(model.Trees().tendering == "on");
	CHECK_FALSE(model.Trees().limitEdited);
	adjust(-100);
	CHECK(model.Trees().spendingLimit == 50'000);
	CHECK(model.Trees().limitEdited);
	REQUIRE(answer(model.SetDevelopment(true)) == Result::Succeeded);
	CHECK_FALSE(model.Trees().limitEdited);
	REQUIRE(answer(model.SetDevelopment(false)) == Result::Succeeded);
	CHECK(model.Trees().tendering == "off");
	CHECK(model.Trees().spendingLimit == 50'000);
	const entt::entity region = services.identities.Require(Manifest::World::Kind::Region, kEast);

	// The project it had, still first.
	REQUIRE(model.Trees().queue.size() == 1);
	CHECK(model.Trees().queue.front().itemId == "ProjectBronzeMetallurgy");
	CHECK(model.Trees().queue.front().phase == "Tendering");
	CHECK(model.Trees().queue.front().totes == 10);
	CHECK(model.Trees().queue.front().waiting == 0);
	CHECK(model.Trees().queue.front().cancellable);

	// Fixture state: some of its goods at the station, some on their way down, some landed (L128). All
	// of them are held, and the first two are still to come down.
	{
		const entt::entity project = services.identities.Require(
		    Manifest::World::Kind::Project,
		    Manifest::World::ProjectId(kEast, "ProjectBronzeMetallurgy"));
		auto &holdings = world.Registry().get<Manifest::World::Stock>(project).holdings;
		auto &store = world.Registry().get<Manifest::World::Project>(project).store;
		holdings = {{"VenueJorvik", "ItemTin", 1, 0}};
		store = {{"VenueJorvik", "ItemCopper", 4, 2}};
		model.Refresh();
		CHECK(model.Trees().queue.front().held == 7);
		CHECK(model.Trees().queue.front().waiting == 3);
		holdings.clear();
		store.clear();
		model.Refresh();
	}
	CHECK(NodeOf(model, "ProjectBronzeMetallurgy").underWay);
	CHECK(NodeOf(model, "ProjectBronzeMetallurgy").state == "open");

	// A rank at a time, each once the one below it is known or before it in the queue, and what
	// needs one of them after it.
	CHECK(NodeOf(model, kSmelting).state == "partial");
	CHECK(NodeOf(model, kSmelting).pips == std::vector<int>{1, 0, 0, 0, 0});
	CHECK(choose(kSmelting).nextRank == 2);
	CHECK_FALSE(choose(kSmelting).goods.empty());
	CHECK(choose(kSmelting).days > 0);
	CHECK(choose("FacilitySmelter").refusals == std::vector<std::string>{"regionNeeds"});
	CHECK(NodeOf(model, "FacilitySmelter").state == "locked");
	REQUIRE(queue(kSmelting) == Result::Succeeded);
	CHECK(choose(kSmelting).underWay);
	CHECK(choose(kSmelting).nextRank == 3);
	REQUIRE(choose("FacilitySmelter").needs.size() == 1);
	CHECK(choose("FacilitySmelter").needs.front().coming);
	CHECK_FALSE(choose("FacilitySmelter").needs.front().met);
	CHECK(NodeOf(model, "FacilitySmelter").state == "open");
	REQUIRE(queue("FacilitySmelter") == Result::Succeeded);
	CHECK(choose("FacilitySmelter").projectId.empty());
	REQUIRE(model.Trees().queue.size() == 3);
	CHECK(model.Trees().queue[1].rank == 2);
	CHECK(model.Trees().queue[1].phase == "Queued");
	CHECK(model.Trees().queue[2].itemId == "FacilitySmelter");
	CHECK(model.Trees().queue[2].rank == 0);

	// Taken out again, its rank is the next once more.
	REQUIRE(answer(model.CancelProject(model.Trees().queue[1].projectId)) == Result::Succeeded);
	CHECK(model.Trees().queue.size() == 2);
	CHECK(choose(kSmelting).nextRank == 2);

	// What it lacks: a skill at a rank, any one of some facilities, and AI capability.
	CHECK(choose("SkillElectrification").refusals == std::vector<std::string>{"regionNeeds"});
	CHECK(choose("SkillPowerGeneration").needs.back().rank == 0);
	CHECK(choose("SkillPowerGeneration").needs.back().others.size() > 1);
	CHECK(choose("SkillAdvancedLithography").capability == 50);
	CHECK(choose("SkillAdvancedLithography").capabilityHas == 0);
	CHECK(
	    choose("SkillAdvancedLithography").refusals ==
	    std::vector<std::string>{"regionNeeds", "capability"});
	CHECK(choose("ProjectPublicPort").refusals.size() == 1);

	// Fixture state: a rank let fall, which the next cannot be built on; two plants, the most a
	// plant's node counts; a project half worked; and a policy.
	registry.get<Manifest::World::Knowledge>(region).skills.front().kept = 0.25;
	CHECK(choose(kSmelting).refusals == std::vector<std::string>{"kept"});
	auto &facilities = registry.get<Manifest::World::Facilities>(region).facilities;
	facilities.push_back({"One", Manifest::Content::FacilityKind::CoalPlant, true});
	facilities.push_back({"Two", Manifest::Content::FacilityKind::CoalPlant, true});
	CHECK(choose("FacilityCoalPlant").standing == 2);
	CHECK(NodeOf(model, "FacilityCoalPlant").state == "partial");
	CHECK_FALSE(choose("FacilityCoalPlant").projectId.empty());
	CHECK(choose("SkillPowerGeneration").needs.back().met);
	for (const auto wait :
	     {Manifest::World::DevelopmentWait::SpendingLimit,
	      Manifest::World::DevelopmentWait::InsufficientFunds})
	{
		registry.emplace_or_replace<Manifest::World::Development>(region, true, 1, wait);
		model.Refresh();
		CHECK(model.Trees().tendering == Jettison::Reflect::EnumName(wait));
	}
	auto &project = registry.get<Manifest::World::Project>(services.identities.Require(
	    Manifest::World::Kind::Project, Manifest::World::ProjectId(kEast, "ProjectBronzeMetallurgy")));
	project.phase = Manifest::World::ProjectPhase::Working;
	project.worked = Manifest::Procurement::Steps(7, world.FixedStep()) / 2;
	model.Refresh();
	CHECK(model.Trees().queue.front().percent == 50);
	CHECK_FALSE(model.Trees().queue.front().cancellable);
	CHECK(NodeOf(model, "ProjectBronzeMetallurgy").progress == 50);

	// Its goods all in, nothing waits on the policy.
	CHECK(model.Trees().tendering == "on");
}


TEST_CASE("A ruined region's tree has the remediation, which no other's has")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Jettison::Sim::SimWorld &world = session->World();
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*session);
	ClientModel model{world, services};
	const auto answer = [&](const Receipt &receipt)
	{
		REQUIRE(receipt.status == Receipt::Status::Queued);
		world.Step();
		model.Refresh();
		REQUIRE(model.LastResult());
		return *model.LastResult();
	};
	REQUIRE(answer(model.Provision("Ada", "Ada Co", "Kestrel")) == Result::Succeeded);
	world.Registry()
	    .get<Manifest::World::Account>(
	        services.identities.Require(Manifest::World::Kind::CompanyAccount, model.View().companyId))
	    .balance = 100'000'000;
	model.WatchTrees(true);
	model.ShowTreesOf(std::string{Manifest::Client::kRegionTrees});
	const auto govern = [&](const char *pRegion)
	{
		REQUIRE(answer(model.BuyRegion(pRegion)) == Result::Succeeded);
		model.ChooseTree(pRegion);
		model.ChooseNode(kRemediation);
		model.Refresh();
		REQUIRE(model.Trees().known);
	};

	govern("RegionBriseisCoast");
	CHECK(
	    std::ranges::find(model.Trees().nodes, kRemediation, &TreeNode::id) ==
	    model.Trees().nodes.end());
	CHECK(answer(model.QueueProject("ProjectRemediation")) == Result::UnknownTarget);

	// Nothing comes first, so it is built at once, and once.
	govern("RegionPhestosSteppe");
	CHECK(NodeOf(model, kRemediation).state == "open");
	REQUIRE(model.Trees().detail.id == kRemediation);
	CHECK(model.Trees().detail.needs.empty());
	CHECK(model.Trees().detail.goods.size() == 2);
	REQUIRE(model.Trees().detail.buyable);
	CHECK(answer(model.QueueProject(model.Trees().detail.projectId)) == Result::Succeeded);
	CHECK(NodeOf(model, kRemediation).underWay);
	CHECK(model.Trees().detail.projectId.empty());
	world.Registry()
	    .get<Manifest::World::Facilities>(
	        services.identities.Require(Manifest::World::Kind::Region, "RegionPhestosSteppe"))
	    .facilities.push_back({"One", Manifest::Content::FacilityKind::Remediation, true});
	model.Refresh();
	CHECK(NodeOf(model, kRemediation).state == "complete");
}


TEST_CASE("Over a server a region's governor queues and cancels, and another player sees none of it")
{
	Manifest::Test::Served served;
	const auto contents = [&served](std::string_view)
	{ return Manifest::Host::HostedServices(*served.pSession).fleet.Content(); };
	const std::unique_ptr<Manifest::Remote::Client> pAda = served.Dial(served.ada);
	const std::unique_ptr<Manifest::Remote::Client> pBea = served.Dial(served.bea);
	ClientModel ada{*pAda, {}, contents};
	ClientModel bea{*pBea, {}, contents};
	for (ClientModel *pModel : {&ada, &bea})
	{
		pModel->WatchTrees(true);
		pModel->ShowTreesOf(std::string{Manifest::Client::kRegionTrees});
		pModel->ChooseTree(kEast);
	}
	const auto until = [&](auto done)
	{
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
		while (!done() && std::chrono::steady_clock::now() < deadline)
		{
			served.pServer->Poll(std::chrono::milliseconds{1});
			served.Step();
			ada.Refresh();
			bea.Refresh();
		}
		return done();
	};
	REQUIRE(until([&] { return ada.Principal() == "Ada" && bea.Principal() == "Bea"; }));
	(void)ada.Provision("Ada", "Ada Co", "Kestrel");
	(void)bea.Provision("Bea", "Bea Co", "Merlin");
	REQUIRE(until([&] { return ada.View().provisioned && bea.View().provisioned; }));
	served.pSession->World()
	    .Registry()
	    .get<Manifest::World::Account>(
	        Manifest::Host::HostedServices(*served.pSession)
	            .identities.Require(Manifest::World::Kind::CompanyAccount, ada.View().companyId))
	    .balance = 100'000'000;
	REQUIRE(until([&] { return ada.View().credits == 100'000'000; }));
	(void)ada.BuyRegion(kEast);
	REQUIRE(until([&] { return ada.Trees().known; }));
	ada.ChooseNode(kSmelting);
	REQUIRE(until([&] { return ada.Trees().detail.id == kSmelting; }));
	const std::string projectId = ada.Trees().detail.projectId;
	(void)ada.QueueProject(projectId);
	REQUIRE(until([&] { return ada.Trees().queue.size() == 2; }));
	(void)ada.CancelProject(projectId);
	CHECK(until([&] { return ada.Trees().queue.size() == 1; }));
	(void)ada.SetDevelopment(true);
	CHECK(until([&] { return !ada.Trees().tendering.empty() && ada.Trees().tendering != "off"; }));

	REQUIRE(until(
	    [&]
	    {
		    return std::ranges::any_of(
		        bea.View().regions, [](const Manifest::Client::RegionRow &region)
		        { return region.regionId == kEast && !region.forSale; });
	    }));
	CHECK(bea.Trees().subjectId == kEast);
	CHECK_FALSE(bea.Trees().known);
	CHECK(bea.Trees().nodes.empty());
	CHECK(bea.Trees().queue.empty());
	CHECK(bea.Trees().tendering.empty());
}
