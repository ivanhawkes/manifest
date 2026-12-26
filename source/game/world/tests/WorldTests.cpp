#include "Scenario.h"
#include "TestHelpers.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#include <jettison/serialise/Archive.h>
#include <jettison/sim/SimWorld.h>

#include <manifest/content/Content.h>
#include <manifest/world/FromContent.h>
#include <manifest/world/Periods.h>
#include <manifest/world/Social.h>
#include <manifest/world/World.h>

using namespace Manifest::World;
using Jettison::Sim::SimWorld;

namespace
{
const Manifest::Content::ContentSet &Trading()
{
	return Manifest::Test::Scenario("trading");
}


// A world with the hosted registrations, as the host makes one.
struct Hosted
{
	Hosted() : identities{(RegisterTypes(), RegisterWorld(world))}
	{
	}

	SimWorld world{1.0, 0};
	Identities &identities;
};


std::int64_t Balance(const Hosted &hosted, Kind kind, const std::string &id)
{
	const entt::entity account = hosted.identities.Find(kind, id);
	REQUIRE(account != entt::null);
	return hosted.world.Registry().get<Account>(account).balance;
}


// A contract's terms and life, a tender's and a freight's alike: whole while open, awarded with part of
// its totes delivered, and closed each way, and broken by a change of any one of them.
template <typename Contract> void CheckLife(Contract open, std::string Contract::*winner)
{
	open.itemId = "ItemA";
	open.totes = 4;
	open.budget = 100;
	open.published = 10;
	open.bidClose = 20;
	open.deliveryDays = 1;
	Contract awarded = open;
	awarded.state = TenderState::Awarded;
	awarded.award = Award::Lowest;
	awarded.*winner = "CompanyB";
	awarded.price = 90;
	awarded.bond = 9;
	awarded.deliveryClose = 30;
	if constexpr (requires { awarded.collected; })
	{
		awarded.shipId = "ShipB";
		awarded.collected = 4;
	}
	awarded.delivered = 2;
	Contract fulfilled = awarded;
	fulfilled.state = TenderState::Fulfilled;
	fulfilled.delivered = 4;
	fulfilled.closed = 25;
	Contract unawarded = open;
	unawarded.state = TenderState::Unawarded;
	unawarded.award = Award::NoBids;
	unawarded.closed = 20;
	for (const Contract &whole : {open, awarded, fulfilled, unawarded})
		CHECK(Broken(whole).value_or("") == "");

	const auto broken = [](Contract contract, auto change)
	{
		change(contract);
		return Broken(contract).has_value();
	};
	CHECK(broken(open, [](Contract &contract) { contract.totes = 0; }));
	CHECK(broken(open, [](Contract &contract) { contract.budget = 0; }));
	CHECK(broken(open, [](Contract &contract) { contract.deliveryDays = 0; }));
	CHECK(broken(open, [](Contract &contract) { contract.bidClose = contract.published; }));
	CHECK(broken(open, [](Contract &contract) { contract.closed = 20; }));
	CHECK(broken(open, [](Contract &contract) { contract.award = Award::Lowest; }));
	CHECK(broken(open, [](Contract &contract) { contract.price = 1; }));
	CHECK(broken(awarded, [winner](Contract &contract) { (contract.*winner).clear(); }));
	CHECK(broken(awarded, [](Contract &contract) { contract.price = contract.budget + 1; }));
	CHECK(broken(awarded, [](Contract &contract) { contract.bond = -1; }));
	CHECK(broken(awarded, [](Contract &contract) { contract.deliveryClose = contract.bidClose; }));
	CHECK(broken(awarded, [](Contract &contract) { contract.delivered = contract.totes; }));
	CHECK(broken(fulfilled, [](Contract &contract) { contract.closed = 0; }));
	CHECK(broken(fulfilled, [](Contract &contract) { contract.delivered = 3; }));
	CHECK(broken(unawarded, [](Contract &contract) { contract.award = Award::None; }));
}
} // namespace


TEST_CASE("A tender and a freight keep one life's rules")
{
	Tender tender;
	tender.regionId = "RegionA";
	tender.needId = "NeedA";
	tender.venueId = "VenueA";
	CheckLife(tender, &Tender::companyId);
	Freight freight;
	freight.companyId = "CompanyA";
	freight.originId = "VenueA";
	freight.destinationId = "VenueB";
	CheckLife(freight, &Freight::carrierId);
}


TEST_CASE(
    "The scenario seeds its organisations, its regions and their accounts, and its venues' brokers")
{
	Hosted hosted;
	CreateInitialState(hosted.world, hosted.identities, Trading());
	const entt::registry &registry = hosted.world.Registry();
	CHECK(registry.view<const Organisation>().size() == 10);
	CHECK(registry.view<const Region>().size() == 10);

	// Three a region (public, households', employer's), and a venue's broker's and its own, twelve
	// each: a station of each region and each planet's yards (W22b).
	CHECK(registry.view<const Account>().size() == 55);

	// Phestos's broker holds the venue's stock, 21 totes of furs, with the authored treasury.
	const entt::entity broker = hosted.identities.Find(Kind::Broker, "VenueKaupangr");
	REQUIRE(broker != entt::null);
	CHECK(registry.get<Broker>(broker).operatorId == "OrganisationAlbaPortAuthority");
	const Stock &stock = registry.get<Stock>(broker);

	// Twenty goods, the ships' reaction mass (D-108), the hauler's deuterium (W22b) and the torch's
	// pellets (L132).
	CHECK(stock.holdings.size() == 23);
	CHECK(!Broken(stock));
	const auto furs = std::ranges::find(stock.holdings, std::string{"ItemFurs"}, &Holding::itemId);
	REQUIRE(furs != stock.holdings.end());
	CHECK(*furs == Holding{"VenueKaupangr", "ItemFurs", 21, 0});
	CHECK(
	    registry.get<Account>(hosted.identities.Find(Kind::BrokerAccount, "VenueKaupangr")).balance ==
	    1'000'000);
	CHECK(
	    registry.get<Account>(hosted.identities.Find(Kind::VenueAccount, "VenueKaupangr")).balance ==
	    0);

	const entt::entity highlands = hosted.identities.Find(Kind::Region, "RegionPhestosHighlands");
	REQUIRE(highlands != entt::null);
	CHECK(registry.get<Region>(highlands).governorId.empty());
	CHECK(registry.get<Region>(highlands).population == 25000.0);
	const entt::entity council =
	    hosted.identities.Find(Kind::Organisation, "OrganisationBriseisCouncil");
	REQUIRE(council != entt::null);
	CHECK(registry.get<Organisation>(council).principalId.empty());

	// One region's ID names two accounts, told apart by their kind.
	CHECK(Balance(hosted, Kind::PublicAccount, "RegionPhestosHighlands") == 1000000);
	CHECK(Balance(hosted, Kind::HouseholdAccount, "RegionPhestosHighlands") == 5000000);
	CHECK(hosted.identities.Find(Kind::CompanyAccount, "RegionPhestosHighlands") == entt::null);

	// The yards have a dry dock beside the outfitting lines every station starts with (L115), by skill.
	CHECK(
	    registry.get<Systems>(hosted.identities.Find(Kind::Market, "VenueKaupangr")).fitted ==
	    std::vector<Fitting>{{"SkillYardOutfitting", 1}});
	CHECK(
	    registry.get<Systems>(hosted.identities.Find(Kind::Market, "VenueVingolf")).fitted ==
	    std::vector<Fitting>{{"SkillYardDrydock", 1}, {"SkillYardOutfitting", 1}});

	CHECK_THROWS_AS(
	    CreateInitialState(hosted.world, hosted.identities, Trading()), std::invalid_argument);
}


TEST_CASE("The same content seeds the same world")
{
	Hosted first;
	Hosted second;
	CreateInitialState(first.world, first.identities, Trading());
	CreateInitialState(second.world, second.identities, Trading());
	CHECK(first.world.StateHash() == second.world.StateHash());
}


TEST_CASE("An ID is unique within its kind, and the same text in two kinds is two entities")
{
	Hosted hosted;
	entt::registry &registry = hosted.world.Registry();
	const entt::entity company = hosted.identities.Create(registry, Kind::Company, "Shared");
	const entt::entity organisation = hosted.identities.Create(registry, Kind::Organisation, "Shared");
	REQUIRE(company != entt::null);
	REQUIRE(organisation != entt::null);
	CHECK(company != organisation);
	CHECK(hosted.identities.Find(Kind::Company, "Shared") == company);
	CHECK(hosted.identities.Find(Kind::Organisation, "Shared") == organisation);

	CHECK(hosted.identities.Create(registry, Kind::Company, "Shared") == entt::null);
	CHECK(hosted.identities.Create(registry, Kind::Company, "") == entt::null);
	CHECK(registry.view<const Identity>().size() == 2);
}


TEST_CASE("Issued IDs count up, skip one already held and are never issued twice across a save")
{
	Hosted hosted;
	REQUIRE(hosted.identities.Create(hosted.world.Registry(), Kind::Company, "Company2") != entt::null);
	CHECK(hosted.identities.Issue(Kind::Company) == "Company1");
	CHECK(hosted.identities.Issue(Kind::Company) == "Company3");
	CHECK(hosted.identities.Issue(Kind::Principal) == "Principal1");

	const std::vector<std::byte> save = hosted.world.Save();
	Hosted loaded;
	loaded.world.Load(save);
	CHECK(loaded.identities.Issue(Kind::Company) == "Company4");
	CHECK(loaded.identities.Issue(Kind::Organisation) == "Organisation1");
}


TEST_CASE("A required, a created and an issued identity, and the number an issued ID holds")
{
	Hosted hosted;
	entt::registry &registry = hosted.world.Registry();
	const std::string companyId = hosted.identities.MustIssue(Kind::Company);
	CHECK(companyId == "Company1");
	const entt::entity company = hosted.identities.MustCreate(registry, Kind::Company, companyId);
	CHECK(hosted.identities.Require(Kind::Company, companyId) == company);

	CHECK(IssuedNumber(Kind::Company, "Company12") == 12);
	CHECK(IssuedNumber(Kind::Ship, "Ship1") == 1);
	CHECK_FALSE(IssuedNumber(Kind::Company, "Ship1"));
	CHECK_FALSE(IssuedNumber(Kind::Company, "Company"));
	CHECK_FALSE(IssuedNumber(Kind::Company, "Company1x"));
	CHECK_FALSE(IssuedNumber(Kind::Company, "Company-1"));
}


TEST_CASE("A region's director, a ship's owner, and what a cargo, a stock and facilities hold")
{
	Hosted hosted;
	entt::registry &registry = hosted.world.Registry();
	Identities &identities = hosted.identities;
	const entt::entity player = identities.MustCreate(registry, Kind::Organisation, "Player");
	registry.emplace<Organisation>(player).principalId = "Ada";
	registry.emplace<Organisation>(identities.MustCreate(registry, Kind::Organisation, "Ai"));
	Region region;
	CHECK_FALSE(DirectorOf(registry, identities, region));
	region.governorId = "Player";
	CHECK(DirectorOf(registry, identities, region) == "Ada");
	region.governorId = "Ai";
	CHECK(DirectorOf(registry, identities, region) == "");
	region.governorId = "Nobody";
	CHECK_FALSE(DirectorOf(registry, identities, region));

	registry.emplace<Company>(identities.MustCreate(registry, Kind::Company, "Company1")).principalId =
	    "Ada";
	const entt::entity ship = identities.MustCreate(registry, Kind::Ship, "Ship1");
	registry.emplace<Ship>(ship).companyId = "Company1";
	CHECK(Owns(registry, identities, "Ada", ship));
	CHECK_FALSE(Owns(registry, identities, "Bea", ship));

	const Cargo cargo{{{"ItemA", 3}, {"ItemB", 2}}, {{"ItemA", 0.5}}};
	CHECK(identities.Filled(cargo) == 6 * Manifest::Core::kLitresPerTote);
	CHECK(Aboard(cargo, "ItemA", 10.0) == 30.5);
	CHECK(Aboard(cargo, "ItemB", 10.0) == 20.0);
	CHECK(Aboard(cargo, "ItemC", 10.0) == 0.0);

	// The same item at two venues, and a missing one whose place is between them.
	const Stock stock{{{"VenueA", "ItemA", 4, 1}, {"VenueB", "ItemA", 2, 0}}};
	REQUIRE(Find(stock.holdings, "VenueB", "ItemA") != nullptr);
	CHECK(Find(stock.holdings, "VenueA", "ItemA")->available == 4);
	CHECK(Find(stock.holdings, "VenueB", "ItemA")->available == 2);
	CHECK(Find(stock.holdings, "VenueA", "ItemB") == nullptr);
	const HoldingKey missing{"VenueA", "ItemB"};
	CHECK(std::ranges::lower_bound(stock.holdings, missing, {}, KeyOf) == stock.holdings.begin() + 1);
	CHECK(KeyOf(stock.holdings[0]) < missing);
	CHECK(Broken(Stock{{{"VenueB", "ItemA", 1, 0}, {"VenueA", "ItemB", 1, 0}}}).has_value());

	Facilities facilities;
	facilities.facilities = {{"Shop", Manifest::Content::FacilityKind::Workshop, false}};
	CHECK_FALSE(Operational(facilities, Manifest::Content::FacilityKind::Workshop));
	facilities.facilities.front().operational = true;
	CHECK(Operational(facilities, Manifest::Content::FacilityKind::Workshop));
}


TEST_CASE("Goods on the ground are held to a venue, an item, room for them and their order")
{
	const std::uint64_t most = Manifest::Core::kMaxWarehouseTotes;
	const Project project{.regionId = "RegionA", .projectId = "ProjectA"};
	const auto broken = [&](const std::vector<Hauled> &goods)
	{
		Production making;
		making.made = goods;
		Production keeping;
		keeping.store = goods;
		Pantry pantry;
		pantry.store = goods;
		Project gathering = project;
		gathering.store = goods;
		const std::vector<bool> each{
		    Broken(making).has_value(), Broken(keeping).has_value(), Broken(pantry).has_value(),
		    Broken(gathering).has_value()};
		CHECK(std::ranges::count(each, each.front()) == 4);
		return each.front();
	};
	CHECK_FALSE(broken({}));
	CHECK_FALSE(
	    broken({{"VenueA", "ItemA", 1, 0}, {"VenueA", "ItemB", 0, 1}, {"VenueB", "ItemA", 1, 1}}));
	CHECK_FALSE(broken({{"VenueA", "ItemA", most - 1, 1}}));
	CHECK(broken({{"", "ItemA", 1, 0}}));
	CHECK(broken({{"VenueA", "", 1, 0}}));
	CHECK(broken({{"VenueA", "ItemA", 0, 0}}));
	CHECK(broken({{"VenueA", "ItemA", most + 1, 0}}));
	CHECK(broken({{"VenueA", "ItemA", 1, most}}));
	CHECK(broken({{"VenueA", "ItemB", 1, 0}, {"VenueA", "ItemA", 1, 0}}));
	CHECK(broken({{"VenueA", "ItemA", 1, 0}, {"VenueA", "ItemA", 1, 0}}));
}


TEST_CASE("A whole split evenly gives the remainder to the first, and nothing to no one")
{
	CHECK(ShareOf(10, 3, 0) == 4);
	CHECK(ShareOf(10, 3, 1) == 3);
	CHECK(ShareOf(10, 3, 2) == 3);
	CHECK(ShareOf(10, 0, 0) == 0);
	CHECK(ShareOf(-7, 2, 0) == -4);
}


TEST_CASE("A job's lot is cut to the sealed totes aboard, the spare ones the first to go")
{
	Job job;
	job.phase = Phase::Selling;
	job.itemId = "ItemTin";
	job.destinationId = "VenueKaupangr";
	job.totes = 4;
	job.cost = 400;
	job.charges = 40;
	Cargo cargo;
	cargo.lots = {{"ItemCopper", 2}, {"ItemTin", 5}};
	ReconcileLot(job, cargo);
	CHECK(job.totes == 4);
	CHECK(job.cost == 400);

	cargo.lots = {{"ItemCopper", 2}, {"ItemTin", 3}};
	ReconcileLot(job, cargo);
	CHECK(job.totes == 3);
	CHECK(job.cost == 300);
	CHECK(job.charges == 30);

	// A tote opened is no longer the lot's.
	cargo.lots = {{"ItemCopper", 2}};
	cargo.opened = {{"ItemTin", 0.5}};
	ReconcileLot(job, cargo);
	CHECK(job == Job{});
}


TEST_CASE("A world's hour, day and turn are whole steps, and a period's last step is found")
{
	const Periods periods = PeriodsOf(1.0 / 60.0, 600.0);
	CHECK(periods.hourSteps == 216'000);
	CHECK(periods.daySteps == 5'184'000);
	CHECK(periods.turnSteps == 36'000);
	CHECK_THROWS_AS(PeriodsOf(1.0, 600.5), std::invalid_argument);
	CHECK_THROWS_AS(PeriodsOf(1.0, 0.0), std::invalid_argument);
	CHECK_THROWS_AS(PeriodsOf(7.0, 700.0), std::invalid_argument);
	CHECK(LastStepOf(0, 10) == 9);
	CHECK(LastStepOf(9, 10) == 9);
	CHECK(LastStepOf(10, 10) == 19);
	CHECK(EndsPeriod(9, 10));
	CHECK_FALSE(EndsPeriod(10, 10));
}


TEST_CASE("A social score is marked, drifts back day by day, and good marks are rare")
{
	Hosted hosted;
	const Manifest::Content::SocialTuning tuning = Trading().tuning.social;
	constexpr std::uint64_t kDay = 10;
	const entt::entity company =
	    hosted.identities.Create(hosted.world.Registry(), Kind::Company, "CompanyA");
	hosted.world.Registry().emplace<Company>(company, "Ada", "Ada Co");
	const auto score = [&](std::uint64_t step)
	{ return ScoreOf(hosted.world.Registry(), hosted.identities, company, step); };
	const auto judge = [&](Conduct conduct, std::int64_t worth)
	{ Judge(hosted.world, hosted.identities, "CompanyA", conduct, worth, "CompanyB"); };

	// A world with no rules for them keeps none.
	judge(Conduct::Smuggling, 1);
	CHECK_FALSE(score(0));
	CHECK_FALSE(hosted.world.Registry().all_of<SocialScore>(company));

	hosted.identities.SetSocial({tuning, kDay});
	CHECK(score(0) == 500);
	judge(Conduct::LoanRepaid, tuning.leastCredits - 1);
	CHECK(score(0) == 500);
	judge(Conduct::Smuggling, 1);
	CHECK(score(0) == 440);

	// A twentieth of the way each whole day, rounded up, and no further than the start.
	CHECK(score(9) == 440);
	CHECK(score(10) == 443);
	CHECK(score(20) == 446);
	CHECK(score(1'000) == 500);

	// One good mark of a kind in a week, and none lost for another kind.
	judge(Conduct::LoanRepaid, 1'000'000);
	judge(Conduct::LoanRepaid, 1'000'000);
	CHECK(score(0) == 450);
	judge(Conduct::FreightDelivered, 1'000'000);
	CHECK(score(0) == 460);
	for (std::uint64_t step = 0; step < 7 * kDay; ++step)
		hosted.world.Step();
	judge(Conduct::LoanRepaid, 1'000'000);
	const SocialScore &kept = hosted.world.Registry().get<const SocialScore>(company);
	CHECK(kept.marks.size() == 4);
	CHECK(kept.marks.back() == Mark{Conduct::LoanRepaid, 10, 70, "CompanyB"});

	// Never below 0, a mark saying what it moved, and the last twelve kept.
	for (int at = 0; at < 20; ++at)
		judge(Conduct::Smuggling, 1);
	CHECK(score(70) == 0);
	CHECK(kept.marks.size() == kMostMarks);
	CHECK(kept.marks.back().points == 0);

	// Kept by a save, which refuses one off its scale.
	Hosted loaded;
	loaded.identities.SetSocial({tuning, kDay});
	loaded.world.Load(hosted.world.Save());
	CHECK(
	    loaded.world.Registry().get<const SocialScore>(
	        loaded.identities.Find(Kind::Company, "CompanyA")) == kept);
	hosted.world.Registry().get<SocialScore>(company).score = 1'001;
	CHECK_THROWS_AS(loaded.world.Load(hosted.world.Save()), Jettison::Serialise::FormatError);
}


TEST_CASE("A load rebuilds the lookup from the saved entities")
{
	Hosted hosted;
	CreateInitialState(hosted.world, hosted.identities, Trading());
	const std::vector<std::byte> save = hosted.world.Save();

	Hosted loaded;
	REQUIRE(loaded.identities.Create(loaded.world.Registry(), Kind::Company, "Stale") != entt::null);
	loaded.world.Load(save);
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
	CHECK(loaded.identities.Find(Kind::Company, "Stale") == entt::null);
	for (const auto [entity, identity] : hosted.world.Registry().view<const Identity>().each())
	{
		CAPTURE(identity.id);
		const entt::entity found = loaded.identities.Find(identity.kind, identity.id);
		REQUIRE(found != entt::null);
		CHECK(loaded.world.Registry().get<Identity>(found).id == identity.id);
	}
	CHECK(Balance(loaded, Kind::HouseholdAccount, "RegionBriseisCoast") == 5000000);
}


TEST_CASE("A save naming two entities alike does not load, and the world is as it was")
{
	Hosted broken;
	entt::registry &registry = broken.world.Registry();
	for (int copy = 0; copy < 2; ++copy)
		registry.emplace<Identity>(registry.create(), Kind::Region, "RegionTwice");
	const std::vector<std::byte> save = broken.world.Save();

	Hosted hosted;
	CreateInitialState(hosted.world, hosted.identities, Trading());
	const std::uint64_t before = hosted.world.StateHash();
	CHECK_THROWS_AS(hosted.world.Load(save), Jettison::Serialise::FormatError);
	CHECK(hosted.world.StateHash() == before);
	CHECK(hosted.identities.Find(Kind::Region, "RegionPhestosHighlands") != entt::null);
	CHECK(hosted.identities.Find(Kind::Region, "RegionTwice") == entt::null);
}


TEST_CASE("A save whose stock or cargo breaks its rules does not load, and the world is as it was")
{
	Hosted hosted;
	CreateInitialState(hosted.world, hosted.identities, Trading());
	const std::uint64_t before = hosted.world.StateHash();
	constexpr std::uint64_t kFull = Manifest::Core::kMaxWarehouseTotes;
	const std::vector<Stock> stocks{
	    {{{"VenueA", "ItemB", 1, 0}, {"VenueA", "ItemA", 1, 0}}},
	    {{{"VenueA", "ItemA", 1, 0}, {"VenueA", "ItemA", 2, 0}}},
	    {{{"VenueA", "ItemA", kFull + 1, 0}}},
	    {{{"VenueA", "ItemA", kFull, 1}}},
	    {{{"VenueA", "ItemA", 1, std::numeric_limits<std::uint64_t>::max()}}},
	    {{{"VenueA", "ItemA", 0, 0}}},
	    {{{"", "ItemA", 1, 0}}}};
	for (const Stock &stock : stocks)
	{
		Hosted broken;
		broken.world.Registry().emplace<Stock>(broken.world.Registry().create(), stock);
		CHECK_THROWS_AS(hosted.world.Load(broken.world.Save()), Jettison::Serialise::FormatError);
	}
	const std::vector<Cargo> holds{
	    {{{"ItemB", 1}, {"ItemA", 1}}},
	    {{{"ItemA", 1}, {"ItemA", 1}}},
	    {{{"ItemA", 0}}},
	    {{{"", 1}}},
	    {{{"ItemA", Manifest::Core::kMaxHoldTotes * Manifest::Core::kLitresPerTote + 1}}},
	    {{{"ItemA", Manifest::Core::kMaxHoldTotes * Manifest::Core::kLitresPerTote}, {"ItemB", 1}}}};
	for (const Cargo &cargo : holds)
	{
		Hosted broken;
		broken.world.Registry().emplace<Cargo>(broken.world.Registry().create(), cargo);
		CHECK_THROWS_AS(hosted.world.Load(broken.world.Save()), Jettison::Serialise::FormatError);
	}
	CHECK(hosted.world.StateHash() == before);
}


TEST_CASE("What is worked out from the content is made once, and again only once that has grown")
{
	Hosted hosted;
	const Manifest::Content::ContentSet &content = hosted.identities.SetContent(Trading());
	int made = 0;
	const FromContent<std::size_t> systems{
	    hosted.identities, std::function{[&]
	                                     {
		                                     ++made;
		                                     return content.systems.size();
	                                     }}};
	const FromContent<std::size_t> shared = systems;
	CHECK(made == 1);
	CHECK(*systems == Trading().systems.size());
	CHECK(*shared == *systems);
	CHECK(made == 1);

	hosted.identities.Grow(hosted.world.Registry());
	CHECK(*shared == Trading().systems.size());
	CHECK(made == 2);
	CHECK(*systems == *shared);
	CHECK(made == 2);

	// A load moves it too, and a load refused does not.
	const std::vector<std::byte> save = hosted.world.Save();
	hosted.world.Load(save);
	CHECK(*systems == Trading().systems.size());
	CHECK(made == 3);
	hosted.world.Registry().emplace<Identity>(hosted.world.Registry().create(), Kind::Region, "");
	const std::vector<std::byte> broken = hosted.world.Save();
	CHECK_THROWS_AS(hosted.world.Load(broken), Jettison::Serialise::FormatError);
	CHECK(*systems == Trading().systems.size());
	CHECK(made == 3);
}
