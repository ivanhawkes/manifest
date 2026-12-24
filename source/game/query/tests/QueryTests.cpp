#include "Hosted.h"
#include "Scenario.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <jettison/sim/SimWorld.h>

#include <manifest/company/Company.h>
#include <manifest/query/Query.h>
#include <manifest/travel/Travel.h>
#include <manifest/world/Haulage.h>
#include <manifest/world/World.h>

using namespace Manifest::Query;
using Manifest::Command::Actor;
using Manifest::Command::ActorKind;
using Manifest::Command::Result;
using Manifest::World::Kind;
namespace Company = Manifest::Company;
namespace World = Manifest::World;

namespace
{
const Actor kHost{ActorKind::Administrator, "Host"};
const Actor kAda{ActorKind::Principal, "Ada"};
const Actor kBea{ActorKind::Principal, "Bea"};


// A world as the host makes one, in the scenario's initial state, with players provisioned.
struct Hosted
{
	explicit Hosted(const std::string &scenario)
	    : content{Manifest::Test::Scenario(scenario)},
	      identities{(Company::RegisterTypes(), World::RegisterWorld(world))},
	      requests{Manifest::Command::RegisterRequests(world, identities)}
	{
		Manifest::Travel::Fleet &fleet =
		    Manifest::Travel::Register(world, requests, identities, content);
		Company::RegisterCommands(world, requests, identities, fleet, content);
		World::CreateInitialState(world, identities, content);
		Manifest::Travel::OpenStations(world, fleet);
	}


	template <typename T> Result Run(const Actor &actor, std::string_view command, const T &payload)
	{
		return Manifest::Test::RunNext(world, requests, actor, command, Company::kVersion, payload);
	}


	Result Provision(const std::string &principalId)
	{
		return Run(
		    kHost, Company::kProvision, Company::Provision{principalId, principalId, "Co", "Kestrel"});
	}


	World::Stock &Stock(const std::string &companyId)
	{
		return world.Registry().get<World::Stock>(identities.Find(Kind::Company, companyId));
	}


	Snapshot Observe(const Actor &actor) const
	{
		return Manifest::Query::Observe(world, identities, actor);
	}

	Manifest::Content::ContentSet content;
	Jettison::Sim::SimWorld world{1.0, 0};
	World::Identities &identities;
	Manifest::Command::Requests &requests;
};
} // namespace


TEST_CASE("A player sees their own company as it was at the completed step, and the copy stays so")
{
	Hosted hosted{"trading"};
	CHECK(hosted.Observe(kAda).companies.empty());
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	hosted.Stock("Company1").holdings = {{"VenueKaupangr", "ItemCopper", 3, 2}};
	const Company::Move move{"Ship1", "VenueKaupangr", "ItemCopper", 3};
	REQUIRE(hosted.Run(kAda, Company::kLoad, move) == Result::Succeeded);

	const std::uint64_t hash = hosted.world.StateHash();
	Snapshot loaded = hosted.Observe(kAda);
	CHECK(hosted.world.StateHash() == hash);

	loaded.markets.clear();
	loaded.regions.clear();
	const auto names = std::exchange(loaded.names, {});
	loaded.stations.clear();
	CHECK(
	    loaded == Snapshot{
	                  2,
	                  {{"Company1",
	                    "Co",
	                    25000 - World::ChargeOf(
	                                World::BaseWorth(hosted.content, "ItemCopper", 3),
	                                hosted.content.tuning.haulage.handlingBps),
	                    {{"VenueKaupangr", "ItemCopper", 0, 2}},
	                    {{"Ship1",
	                      "Kestrel",
	                      "HullLoneTraderStarter",
	                      "VenueKaupangr",
	                      {{"ItemCopper", 3}},
	                      {},
	                      {},
	                      {{10.0, 10.0, 10.0}, {30.0}, "VenueKaupangr"},
	                      160,
	                      {},
	                      {},
	                      {},
	                      World::Fuel{4000.0, 12.5},
	                      World::Fuel{4000.0, 12.5}}}}}});
	CHECK(names == std::vector<Manifest::Query::NameView>{{"Company1", "Co", 500}});

	REQUIRE(hosted.Run(kAda, Company::kUnload, move) == Result::Succeeded);
	CHECK(loaded.companies[0].ships[0].cargo[0].totes == 3);
	const Snapshot unloaded = hosted.Observe(kAda);
	CHECK(unloaded.step == 3);
	CHECK(unloaded.companies[0].ships[0].cargo.empty());
	CHECK(unloaded.companies[0].holdings[0].available == 3);
}


TEST_CASE("A company's ships are in the order they were made, whatever their IDs' text")
{
	Hosted hosted{"trading"};
	for (int player = 1; player <= 9; ++player)
		REQUIRE(hosted.Provision("P" + std::to_string(player)) == Result::Succeeded);
	const Actor last{ActorKind::Principal, "P9"};
	hosted.world.Registry()
	    .get<World::Account>(hosted.identities.Find(Kind::CompanyAccount, "Company9"))
	    .balance = 400'000;
	REQUIRE(
	    hosted.Run(last, Company::kClaim, Company::Claim{"GrantFreighterMedium"}) == Result::Succeeded);
	const Snapshot seen = hosted.Observe(last);
	REQUIRE(seen.companies[0].ships.size() == 2);
	CHECK(seen.companies[0].ships[0].shipId == "Ship9");
	CHECK(seen.companies[0].ships[1].shipId == "Ship10");
}


TEST_CASE("Each player sees only their own company and results, and the host sees every company")
{
	Hosted hosted{"governance"};
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	REQUIRE(hosted.Provision("Bea") == Result::Succeeded);
	hosted.Stock("Company2").holdings = {{"VenueJorvik", "ItemCopper", 10, 0}};
	REQUIRE(
	    hosted.Run(kBea, Company::kLoad, Company::Move{"Ship2", "VenueJorvik", "ItemCopper", 1}) ==
	    Result::Succeeded);

	const Snapshot adas = hosted.Observe(kAda);
	REQUIRE(adas.companies.size() == 1);
	CHECK(adas.companies[0].companyId == "Company1");
	CHECK(adas.companies[0].holdings.empty());
	REQUIRE(adas.companies[0].ships.size() == 1);
	CHECK(adas.companies[0].ships[0].shipId == "Ship1");
	CHECK(adas.companies[0].ships[0].cargo.empty());

	const Snapshot beas = hosted.Observe(kBea);
	REQUIRE(beas.companies.size() == 1);
	CHECK(beas.companies[0].companyId == "Company2");
	CHECK(beas.companies[0].ships[0].cargo == std::vector<World::Lot>{{"ItemCopper", 1}});

	// A principal the world does not have, and one named as the host is, see nothing.
	CHECK(hosted.Observe({ActorKind::Principal, "Cy"}).companies.empty());
	CHECK(hosted.Observe({ActorKind::Principal, "Host"}).companies.empty());
	const Snapshot all = hosted.Observe(kHost);
	REQUIRE(all.companies.size() == 2);
	CHECK(all.companies[0] == adas.companies[0]);
	CHECK(all.companies[1] == beas.companies[0]);

	// Bea's load was her first request: Ada's ledger has no such result.
	CHECK(hosted.requests.Outcome(kBea, 1));
	CHECK_FALSE(hosted.requests.Outcome(kAda, 1));
}


TEST_CASE("A player's markets are the published reports, live where a ship of theirs is docked")
{
	Hosted hosted{"trading"};
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	REQUIRE(hosted.Provision("Bea") == Result::Succeeded);
	entt::registry &registry = hosted.world.Registry();
	const std::uint64_t step = hosted.world.Clock().Step();
	const World::Report furs{
	    "VenueKaupangr",
	    World::Source::Published,
	    step - 1,
	    0,
	    {{"ItemFurs", {{5, 1}}, {{7, 2}, {8, 3}}, 0, 0, 0}}};
	registry.emplace<World::Reports>(
	    registry.create(), std::vector<World::Report>{
	                           {"VenueBreidablik", World::Source::Published, step - 1, 0, {}}, furs});

	const World::Fees &brine = hosted.world.Registry().get<World::Fees>(
	    hosted.identities.Find(Kind::Market, "VenueBreidablik"));
	const World::Fees &phestos =
	    hosted.world.Registry().get<World::Fees>(hosted.identities.Find(Kind::Market, "VenueKaupangr"));
	const Snapshot seen = hosted.Observe(kAda);
	REQUIRE(seen.markets.size() == 2);
	CHECK_FALSE(seen.markets[0].live);
	CHECK(seen.markets[0].fees == brine);
	CHECK(seen.markets[1].live);
	CHECK(seen.markets[1].report.observed == step);
	CHECK(seen.markets[1].report.lines.front().itemId == "ItemFurs");
	CHECK(seen.markets[1].report != furs);
	CHECK(seen.markets[1].fees == phestos);

	// Once Bea directs Briseis's operator, the fees she posts show in Ada's next snapshot, her report
	// stale or not, and not in the one Ada holds.
	hosted.world.Registry()
	    .get<World::Organisation>(
	        hosted.identities.Find(Kind::Organisation, "OrganisationAlbaPortAuthority"))
	    .principalId = "Bea";
	World::Fees raised = brine;
	raised.classes.front().docking += 1000;
	raised.berthPerOccupantHour = 9;
	REQUIRE(
	    hosted.Run(kBea, Company::kSetFees, Company::SetFees{"VenueBreidablik", raised}) ==
	    Result::Succeeded);
	CHECK(seen.markets[0].fees != raised);
	CHECK(hosted.Observe(kAda).markets[0].fees == raised);

	// Bea reads the same; the host has none.
	const Snapshot beas = hosted.Observe(kBea);
	REQUIRE(beas.markets.size() == 2);
	CHECK(beas.markets[0].report == seen.markets[0].report);
	CHECK(hosted.Observe(kHost).markets.empty());
	CHECK(hosted.Observe({ActorKind::Principal, "Cy"}).markets.empty());
}


TEST_CASE("A player's bought report shows in place of an older published one, not live, to them alone")
{
	Hosted hosted{"trading"};
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	REQUIRE(hosted.Provision("Bea") == Result::Succeeded);
	entt::registry &registry = hosted.world.Registry();
	const std::uint64_t step = hosted.world.Clock().Step();
	registry.emplace<World::Reports>(
	    registry.create(), std::vector<World::Report>{
	                           {"VenueBreidablik", World::Source::Published, step - 2, 0, {}},
	                           {"VenueKaupangr", World::Source::Published, step - 2, 0, {}}});
	const World::Report bought{"VenueBreidablik", World::Source::Bought, step - 1, 0, {}};
	registry.emplace<World::BoughtReports>(
	    hosted.identities.Find(Kind::Company, hosted.Observe(kAda).companies.front().companyId),
	    std::vector<World::Report>{bought});

	const Snapshot seen = hosted.Observe(kAda);
	REQUIRE(seen.markets.size() == 2);
	CHECK(seen.markets[0].report == bought);
	CHECK_FALSE(seen.markets[0].live);
	CHECK(hosted.Observe(kBea).markets[0].report.source == World::Source::Published);

	// One no newer than the published report is not read.
	registry.get<World::Reports>(*registry.view<World::Reports>().begin()).reports[0].observed =
	    step - 1;
	CHECK(hosted.Observe(kAda).markets[0].report.source == World::Source::Published);
}


TEST_CASE("Every player sees which regions a remediation can restore: a ruined world's, in the economy")
{
	Hosted hosted{"trading"};
	const auto restorable = [&hosted]
	{
		std::vector<std::string> regions;
		for (const RegionView &region : hosted.Observe(kAda).regions)
			if (region.restorable)
				regions.push_back(region.regionId);
		return regions;
	};
	CHECK(restorable().empty());

	// Its content given it, as a host's world has.
	hosted.identities.SetContent(hosted.content);
	CHECK(restorable() == std::vector<std::string>{"RegionBriseisReach", "RegionPhestosSteppe"});
}


TEST_CASE("Every player sees each region and its governor, and its governor its treasury and queue")
{
	Hosted hosted{"governance"};
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	REQUIRE(hosted.Provision("Bea") == Result::Succeeded);
	entt::registry &registry = hosted.world.Registry();
	registry.get<World::Account>(hosted.identities.Find(Kind::CompanyAccount, "Company1")).balance =
	    300'000;
	REQUIRE(
	    hosted.Run(kAda, Company::kFound, Company::Found{"RegionGlaukosNorth", "Company1", "North"}) ==
	    Result::Succeeded);

	// Fixture bootstrap: Ada's region's policy, as SetDevelopment would set it.
	registry.emplace<World::Development>(
	    hosted.identities.Find(Kind::Region, "RegionGlaukosNorth"), true, 50'000);

	// What Bea lends it, as Trade::OfferCredit and a shortage would leave it.
	const World::CreditLine line{.companyId = "Company2", .limit = 5'000, .rateBps = 1'000, .owed = 40};
	registry.emplace<World::Borrowing>(hosted.identities.Find(Kind::Region, "RegionGlaukosNorth"))
	    .lines.push_back(line);

	// And its wage tax, as Trade::SetWageTax would set it.
	registry.get<World::Region>(hosted.identities.Find(Kind::Region, "RegionGlaukosNorth")).wageTaxBps =
	    1500;
	const auto region = [](const Snapshot &snapshot, std::string_view regionId)
	{
		const auto found = std::ranges::find(snapshot.regions, regionId, &RegionView::regionId);
		REQUIRE(found != snapshot.regions.end());
		return *found;
	};

	const Snapshot adas = hosted.Observe(kAda);
	const Snapshot beas = hosted.Observe(kBea);
	const Snapshot hosts = hosted.Observe(kHost);
	REQUIRE(adas.regions.size() == 5);
	CHECK(std::ranges::is_sorted(adas.regions, {}, &RegionView::regionId));

	// Hers, with its treasury, its empty queue and its policy.
	RegionView north = region(adas, "RegionGlaukosNorth");
	CHECK(north.planetId == "PlanetGlaukos");
	CHECK(north.governorId == "Organisation1");
	CHECK(north.governorName == "North");
	CHECK(north.playerGoverned);
	CHECK(north.population == 25'000.0);
	CHECK(north.health == 100.0);
	CHECK(north.wageTaxBps == 1500);
	CHECK_FALSE(north.basicIncomeOn);
	CHECK(north.treasury == 1'200'000);
	CHECK(
	    north.knowledge ==
	    registry.get<World::Knowledge>(hosted.identities.Find(Kind::Region, "RegionGlaukosNorth")));
	CHECK(
	    north.facilities ==
	    registry.get<World::Facilities>(hosted.identities.Find(Kind::Region, "RegionGlaukosNorth")));
	CHECK(north.queue.empty());
	CHECK(north.development == World::Development{true, 50'000});

	// Bea sees whose it is, and none of its treasury, knowledge, facilities, queue or policy.
	RegionView seen = region(beas, "RegionGlaukosNorth");
	CHECK(seen.governorName == "North");
	CHECK(seen.playerGoverned);
	CHECK(seen.wageTaxBps == 1500);
	CHECK(north.credit == std::vector<World::CreditLine>{line});
	CHECK(seen.credit == north.credit);
	CHECK_FALSE(seen.treasury.has_value());
	CHECK_FALSE(seen.knowledge.has_value());
	CHECK_FALSE(seen.facilities.has_value());
	CHECK(seen.queue.empty());
	CHECK_FALSE(seen.development.has_value());

	// Open to founding, and an AI neighbour's, its figures the AI's alone, which the host sees.
	CHECK(region(beas, "RegionGlaukosSouth").governorId.empty());
	const RegionView east = region(adas, "RegionGlaukosEast");
	CHECK(east.governorName == "Glaukos East Council");
	CHECK_FALSE(east.playerGoverned);
	CHECK(east.wageTaxBps == 1000);
	CHECK_FALSE(east.treasury.has_value());
	CHECK_FALSE(east.knowledge.has_value());
	CHECK_FALSE(east.facilities.has_value());
	CHECK(east.queue.empty());
	const RegionView hostsEast = region(hosts, "RegionGlaukosEast");
	CHECK(hostsEast.treasury == 1'000'000);
	CHECK(hostsEast.knowledge.has_value());
	CHECK(hostsEast.facilities.has_value());
	REQUIRE(hostsEast.queue.size() == 1);
	CHECK(hostsEast.queue[0].project.projectId == "ProjectBronzeMetallurgy");
	CHECK(hostsEast.queue[0].stock.empty());

	// Observed again, nothing has changed: a reconnecting player sees the same.
	CHECK(hosted.Observe(kAda) == adas);
}


TEST_CASE("A region's corruption is shown to every player as a band, at each threshold's edge")
{
	Hosted hosted{"governance"};
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	const Manifest::Content::CorruptionBandTuning &bands =
	    hosted.content.tuning.procurement.corruptionBands;
	const entt::entity region = hosted.identities.Find(Kind::Region, "RegionGlaukosEast");
	const auto below = [](double edge) { return std::nextafter(edge, 0.0); };
	const std::vector<std::pair<double, World::CorruptionBand>> cases{
	    {0.0, World::CorruptionBand::Clean},
	    {below(bands.cleanBelow), World::CorruptionBand::Clean},
	    {bands.cleanBelow, World::CorruptionBand::Low},
	    {below(bands.lowBelow), World::CorruptionBand::Low},
	    {bands.lowBelow, World::CorruptionBand::Moderate},
	    {below(bands.moderateBelow), World::CorruptionBand::Moderate},
	    {bands.moderateBelow, World::CorruptionBand::High},
	    {below(bands.highBelow), World::CorruptionBand::High},
	    {bands.highBelow, World::CorruptionBand::Rampant},
	    {1.0, World::CorruptionBand::Rampant}};
	for (const auto &[trait, band] : cases)
	{
		CAPTURE(trait);
		hosted.world.Registry().get<World::Region>(region).corruption = trait;
		for (const Actor &actor : {kHost, kAda, kBea})
		{
			const Snapshot snapshot = hosted.Observe(actor);
			const auto seen =
			    std::ranges::find(snapshot.regions, "RegionGlaukosEast", &RegionView::regionId);
			REQUIRE(seen != snapshot.regions.end());
			CHECK(seen->corruption == band);
		}
	}
}


TEST_CASE("A view's holding and cargo are read by venue and item, 0 for none")
{
	CompanyView company;
	company.holdings = {{"VenueA", "ItemB", 4, 2}, {"VenueB", "ItemA", 7, 0}};
	CHECK(Held(company, "VenueA", "ItemB") == 4);
	CHECK(Held(company, "VenueB", "ItemA") == 7);
	CHECK(Held(company, "VenueA", "ItemA") == 0);

	ShipView ship;
	ship.cargo = {{"ItemA", 3}, {"ItemB", 5}};
	CHECK(Aboard(ship, "ItemB") == 5);
	CHECK(Aboard(ship, "ItemC") == 0);
}


TEST_CASE("A frontier's projects are seen in the order they were issued, with the goods they hold")
{
	Hosted hosted{"trading"};
	entt::registry &registry = hosted.world.Registry();
	const std::vector<World::Holding> held{{"VenueKaupangr", "ItemCopper", 3, 0}};
	for (const std::string number : {"10", "2"})
	{
		const auto create = [&](Kind kind, const std::string &name)
		{
			const entt::entity entity = hosted.identities.MustCreate(registry, kind, name + number);
			if (number == "2")
				registry.emplace<World::Stock>(entity).holdings = held;
			return entity;
		};
		registry.emplace<World::Extraction>(create(Kind::Extraction, "Extraction"));
		registry.emplace<World::Colony>(create(Kind::Colony, "Colony"));
		registry.emplace<World::Expedition>(create(Kind::Expedition, "Expedition"));
	}
	const Snapshot seen = hosted.Observe(kAda);
	const auto check = [&held](const auto &views, auto id, const std::string &name)
	{
		REQUIRE(views.size() == 2);
		CHECK(views[0].*id == name + "2");
		CHECK(views[0].delivered == held);
		CHECK(views[1].*id == name + "10");
		CHECK(views[1].delivered.empty());
	};
	check(seen.extractions, &ExtractionView::extractionId, "Extraction");
	check(seen.colonies, &ColonyView::colonyId, "Colony");
	check(seen.expeditions, &ExpeditionView::expeditionId, "Expedition");
}
