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
#include <jettison/sim/SimWorld.h>

#include <manifest/client/ClientModel.h>
#include <manifest/client/SkillTree.h>
#include <manifest/host/Start.h>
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
