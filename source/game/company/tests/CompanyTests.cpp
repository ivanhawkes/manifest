#include "Hosted.h"
#include "Scenario.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <limits>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include <jettison/dock/Docks.h>
#include <jettison/serialise/Archive.h>
#include <jettison/sim/SimWorld.h>

#include <manifest/company/Company.h>
#include <manifest/host/Start.h>
#include <manifest/query/Query.h>
#include <manifest/trade/Trade.h>
#include <manifest/travel/Travel.h>
#include <manifest/world/Haulage.h>
#include <manifest/world/Periods.h>
#include <manifest/world/World.h>

using namespace Manifest::Company;
using Jettison::Serialise::BinaryArchive;
using Jettison::Serialise::FormatVersion;
using Jettison::Sim::SimWorld;
using Manifest::Command::Actor;
using Manifest::Command::ActorKind;
using Manifest::Command::Receipt;
using Manifest::Command::Result;
using Manifest::Query::CompanyView;
using Manifest::Query::Snapshot;
using Manifest::Test::Scenario;
using Manifest::World::Kind;
namespace World = Manifest::World;

namespace
{
const Actor kHost{ActorKind::Administrator, "Host"};
const Actor kAda{ActorKind::Principal, "Ada"};
const Actor kBea{ActorKind::Principal, "Bea"};


// A world as the host makes one, in its scenario's initial state. What a player can see is checked
// through their query; the registry is read only for what a snapshot leaves out, and written only
// as fixture bootstrap.
struct Hosted
{
	explicit Hosted(const std::string &scenario = "trading") : Hosted{Scenario(scenario)}
	{
	}


	// On content a test has changed, which must outlive it.
	explicit Hosted(const Manifest::Content::ContentSet &set)
	    : content{set}, identities{(RegisterTypes(), World::RegisterWorld(world))},
	      requests{Manifest::Command::RegisterRequests(world, identities)}
	{
		Manifest::Travel::Fleet &fleet =
		    Manifest::Travel::Register(world, requests, identities, content);
		RegisterCommands(world, requests, identities, fleet, content);
		World::CreateInitialState(world, identities, content);
		Manifest::Travel::OpenStations(world, fleet);
	}


	// The request admitted as the actor's next.
	template <typename T>
	Receipt Admit(
	    const Actor &actor, std::string_view command, const T &payload,
	    std::uint32_t version = kVersion)
	{
		return requests.Submit(world, actor, command, version, payload).receipt;
	}


	// The request admitted, as the actor's next, and run in the next step.
	template <typename T>
	Result Run(
	    const Actor &actor, std::string_view command, const T &payload,
	    std::uint32_t version = kVersion)
	{
		return Manifest::Test::RunNext(world, requests, actor, command, version, payload);
	}


	Result Outcome(const Actor &actor, std::uint64_t sequence) const
	{
		const auto completed = requests.Outcome(actor, sequence);
		REQUIRE(completed);
		return completed->result;
	}


	Result Provision(const std::string &principalId)
	{
		return Run(
		    kHost, kProvision, Manifest::Company::Provision{principalId, principalId, "Co", "Kestrel"});
	}


	Result Load(const Actor &actor, const Move &move)
	{
		return Run(actor, kLoad, move);
	}


	Result Unload(const Actor &actor, const Move &move)
	{
		return Run(actor, kUnload, move);
	}


	Snapshot Observe(const Actor &actor) const
	{
		return Manifest::Query::Observe(world, identities, actor);
	}


	// The player's own company, as their query shows it.
	CompanyView Seen(const Actor &actor) const
	{
		const Snapshot snapshot = Observe(actor);
		REQUIRE(snapshot.companies.size() == 1);
		return snapshot.companies[0];
	}


	entt::entity Find(Kind kind, const std::string &id) const
	{
		const entt::entity found = identities.Find(kind, id);
		REQUIRE_MESSAGE(found != entt::null, id);
		return found;
	}


	World::Stock &Stock(const std::string &companyId)
	{
		return world.Registry().get<World::Stock>(Find(Kind::Company, companyId));
	}


	World::LifeSupport &Support(const std::string &shipId)
	{
		return world.Registry().get<World::LifeSupport>(Find(Kind::Ship, shipId));
	}


	World::Cargo &Hold(const std::string &shipId)
	{
		return world.Registry().get<World::Cargo>(Find(Kind::Ship, shipId));
	}


	World::Ship &Record(const std::string &shipId)
	{
		return world.Registry().get<World::Ship>(Find(Kind::Ship, shipId));
	}


	Result Service(const Actor &actor, std::string_view command, const std::string &shipId)
	{
		return Run(actor, command, Manifest::Company::Service{shipId});
	}

	const Manifest::Content::ContentSet &content;
	SimWorld world{1.0, 0};
	World::Identities &identities;
	Manifest::Command::Requests &requests;
};


// The totes of the item aboard the company's ship, 0 where it carries none.
std::uint64_t Aboard(const CompanyView &company, std::string_view shipId, std::string_view itemId)
{
	for (const Manifest::Query::ShipView &ship : company.ships)
		if (ship.shipId == shipId)
			return Manifest::Query::Aboard(ship, itemId);
	return 0;
}


// The fixture's stock, written between the first two steps as bootstrap: no player command makes it.
void Seed(Hosted &hosted)
{
	hosted.Stock("Company1").holdings = {{"VenueJorvik", "ItemCopper", 10, 0}};
	hosted.Stock("Company2").holdings = {{"VenueJorvik", "ItemTin", 3, 0}};
}
} // namespace


TEST_CASE("Provisioning gives a player a company, its credits and a ship docked at the starter venue")
{
	Hosted hosted;
	CHECK(hosted.Observe(kAda).companies.empty());
	CHECK(hosted.Provision("Ada") == Result::Succeeded);

	// Its tanks full and its cartridge fresh, once (D-045, D-050), and connected to Phestos's life
	// support; its 4 t of reaction mass tanks and its 12.5 kg pellet magazine full (D-108).
	const World::LifeSupport granted{{10.0, 10.0, 10.0}, {30.0}, "VenueKaupangr"};
	const World::Fuel filled{4000.0, 12.5};
	CHECK(
	    hosted.Seen(kAda) == CompanyView{
	                             "Company1",
	                             "Co",
	                             25000,
	                             {},
	                             {{"Ship1",
	                               "Kestrel",
	                               "HullLoneTraderStarter",
	                               "VenueKaupangr",
	                               {},
	                               {},
	                               {},
	                               granted,
	                               160,
	                               {},
	                               {},
	                               {},
	                               filled,
	                               filled}}});

	// What the snapshot leaves out: the principal. No polity is made and no region governed (D-089).
	const entt::registry &registry = hosted.world.Registry();
	CHECK(registry.get<World::Principal>(hosted.Find(Kind::Principal, "Ada")).displayName == "Ada");
	CHECK(hosted.identities.Find(Kind::Organisation, "Organisation1") == entt::null);
	CHECK(registry.get<World::Region>(hosted.Find(Kind::Region, "RegionPhestosHighlands"))
	          .governorId.empty());

	// Again under a new sequence, it makes nothing: the ledger answers a retry, this the principal.
	const std::size_t entities = registry.view<const World::Identity>().size();
	CHECK(hosted.Provision("Ada") == Result::AlreadyProvisioned);
	CHECK(hosted.Run(kHost, kProvision, Provision{"", "", "", "Kestrel"}) == Result::MalformedPayload);

	// An ID admission would refuse to act as.
	const std::string longest(Manifest::Command::kMaxActorIdBytes, 'A');
	CHECK(hosted.Provision(longest + "A") == Result::MalformedPayload);
	CHECK(registry.view<const World::Identity>().size() == entities);
	Hosted bounded;
	CHECK(bounded.Provision(longest) == Result::Succeeded);

	// Every player starts at the one venue, connected, until its life support's 15 connections are
	// taken (D-047), and the rejection spends no ID.
	int players = 1;
	while (hosted.Provision(std::format("Player{}", players)) == Result::Succeeded)
		++players;
	CHECK(players == 15);
	CHECK(hosted.Provision(std::format("Player{}", players)) == Result::NoServiceFree);
	CHECK(hosted.Observe(kHost).companies.size() == static_cast<std::size_t>(players));
	CHECK(hosted.identities.Issue(Kind::Company) == std::format("Company{}", players + 1));

	// With connections to spare, until its pads that fit the starter are taken.
	Manifest::Content::ContentSet roomy = Scenario("trading");
	roomy.scenarios.at("trading").venues[0].lifeSupportCapacity = 1000;
	Hosted padded{roomy};
	players = 0;
	while (padded.Provision(std::format("Player{}", players)) == Result::Succeeded)
		++players;
	CHECK(players > 15);
	CHECK(padded.Provision(std::format("Player{}", players)) == Result::NoPadFree);
}


TEST_CASE("A warehouse is paid once for each load and unload that is made, by the ship's company (L49)")
{
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	hosted.Stock("Company1").holdings = {{"VenueKaupangr", "ItemCopper", 10, 0}};
	entt::registry &registry = hosted.world.Registry();
	const auto balance = [&hosted, &registry](Kind kind, const std::string &id) -> std::int64_t &
	{ return registry.get<World::Account>(hosted.Find(kind, id)).balance; };
	const auto cost = [&hosted](std::uint64_t totes)
	{
		return World::ChargeOf(
		    World::BaseWorth(hosted.content, "ItemCopper", totes),
		    hosted.content.tuning.haulage.handlingBps);
	};
	const std::int64_t company = balance(Kind::CompanyAccount, "Company1");
	const std::int64_t venue = balance(Kind::VenueAccount, "VenueKaupangr");
	const std::int64_t load = cost(4);
	REQUIRE(load > 0);

	// Refused, nothing is charged; made, each end is, once.
	CHECK(hosted.Load(kAda, {"Ship1", "VenueKaupangr", "ItemCopper", 11}) == Result::InsufficientStock);
	CHECK(balance(Kind::CompanyAccount, "Company1") == company);
	REQUIRE(hosted.Load(kAda, {"Ship1", "VenueKaupangr", "ItemCopper", 4}) == Result::Succeeded);
	CHECK(balance(Kind::CompanyAccount, "Company1") == company - load);
	CHECK(balance(Kind::VenueAccount, "VenueKaupangr") == venue + load);
	REQUIRE(hosted.Unload(kAda, {"Ship1", "VenueKaupangr", "ItemCopper", 4}) == Result::Succeeded);
	CHECK(balance(Kind::CompanyAccount, "Company1") == company - 2 * load);
	CHECK(balance(Kind::VenueAccount, "VenueKaupangr") == venue + 2 * load);

	// A company with nothing is not held up: what it cannot pay, its ship owes.
	const std::int64_t held = std::exchange(balance(Kind::CompanyAccount, "Company1"), 0);
	REQUIRE(hosted.Load(kAda, {"Ship1", "VenueKaupangr", "ItemCopper", 4}) == Result::Succeeded);
	const entt::entity ship = hosted.Find(Kind::Ship, "Ship1");
	REQUIRE(registry.all_of<World::Arrears>(ship));
	CHECK(registry.get<World::Arrears>(ship).owed == load);
	CHECK(balance(Kind::VenueAccount, "VenueKaupangr") == venue + 2 * load);
	balance(Kind::CompanyAccount, "Company1") = held;

	// Whoever directs the station's operator does not pay themselves.
	registry.get<World::Organisation>(hosted.Find(Kind::Organisation, "OrganisationAlbaPortAuthority"))
	    .principalId = "Ada";
	REQUIRE(hosted.Unload(kAda, {"Ship1", "VenueKaupangr", "ItemCopper", 4}) == Result::Succeeded);
	CHECK(balance(Kind::CompanyAccount, "Company1") == held);
}


TEST_CASE("New players start at the hub, then farther out as its planet fills")
{
	Hosted hosted{"stargates"};
	const Manifest::Content::ScenarioDefinition &scenario = hosted.content.scenarios.at("stargates");
	std::map<std::string, int> started;
	constexpr int kGuild = 60;
	for (int player = 1; player <= kGuild; ++player)
	{
		REQUIRE(hosted.Provision(std::format("Player{}", player)) == Result::Succeeded);
		const std::string &venueId = hosted.Record(std::format("Ship{}", player)).dockedAt;
		if (player == 1)
			CHECK(venueId == "VenueKaupangr");
		++started[std::ranges::find(
		              scenario.venues, venueId, &Manifest::Content::VenueDefinition::venueId)
		              ->planetId];
	}

	// The hub takes more than any other planet, those a gate out some, and every starting planet one.
	for (const auto &[planetId, players] : started)
		CHECK((planetId == "PlanetPhestos" || players < started.at("PlanetPhestos")));
	CHECK(started.at("PlanetCirce") > started.at("PlanetMegara"));
	CHECK(started.size() == scenario.starterVenues.size() + 1);
}


TEST_CASE("A player's company and ship are named as they found it, a name refused naming why (D-123)")
{
	Hosted hosted;
	const auto found = [&hosted](std::string company, std::string ship)
	{
		return hosted.Run(
		    kAda, kProvision, Provision{"Ada", "Ada", std::move(company), std::move(ship)});
	};
	std::string longest;
	for (std::size_t point = 0; point < kMaxNameCodePoints; ++point)
		longest += "海";
	const std::vector<std::pair<std::string, Result>> refused{
	    {"", Result::NameEmpty},
	    {"   ", Result::NameEmpty},
	    {" 　 ", Result::NameEmpty},
	    {std::string(kMaxNameCodePoints + 1, 'x'), Result::NameTooLong},
	    {longest + "海", Result::NameTooLong},
	    {"Tab\there", Result::NameNotPrintable},
	    {"Line\nbreak", Result::NameNotPrintable},
	    {std::string{"Del"} + "\x7f", Result::NameNotPrintable},
	    {std::string{"C1"} + "\xc2\x85", Result::NameNotPrintable},
	    {"\xff", Result::NameNotPrintable},
	    {std::string{"Cut"} + "\xe6\xb5", Result::NameNotPrintable},
	    {"\xc0\xaf", Result::NameNotPrintable},
	    {"\xed\xa0\x80", Result::NameNotPrintable}};
	for (const auto &[name, result] : refused)
	{
		CAPTURE(name);
		CHECK(found(name, "Kestrel") == result);
		CHECK(found("Ada Freight", name) == result);
	}
	CHECK(hosted.identities.Find(Kind::Principal, "Ada") == entt::null);

	// Trimmed of spaces, a name of kMaxNameCodePoints Japanese characters, three bytes each, will do.
	REQUIRE(found("  Ada Freight 　", longest + " ") == Result::Succeeded);
	CHECK(hosted.Seen(kAda).displayName == "Ada Freight");
	REQUIRE(hosted.Seen(kAda).ships.size() == 1);
	CHECK(hosted.Seen(kAda).ships.front().displayName == longest);

	// The name is the ship's own, saved with it.
	Hosted loaded;
	loaded.world.Load(hosted.world.Save());
	CHECK(loaded.Seen(kAda).ships.front().displayName == longest);
	CHECK(loaded.Seen(kAda) == hosted.Seen(kAda));
}


TEST_CASE("A ship no one names takes its company's name and its numeral, kept within the bound")
{
	CHECK(DefaultShipName("Ada Co", 1) == "Ada Co 1");
	CHECK(DefaultShipName(std::string(40, 'x'), 12) == std::string(29, 'x') + " 12");
	std::string japanese;
	for (int point = 0; point < 40; ++point)
		japanese += "海";
	std::string cut;
	for (int point = 0; point < 30; ++point)
		cut += "海";
	CHECK(DefaultShipName(japanese, 2) == cut + " 2");
}


TEST_CASE("A player founds their own company once, and no one else's (D-122)")
{
	Hosted hosted;

	// Admitted from a principal the world does not have yet, for that principal alone.
	CHECK(
	    hosted.Run(kBea, kProvision, Provision{"Ada", "Ada", "Ada Freight", "Kestrel"}) ==
	    Result::NotAuthorised);
	CHECK(hosted.identities.Find(Kind::Principal, "Ada") == entt::null);
	CHECK(hosted.identities.Find(Kind::Principal, "Bea") == entt::null);
	CHECK(
	    hosted.Run(kAda, kProvision, Provision{"Ada", "Ada", "Ada Freight", "Kestrel"}) ==
	    Result::Succeeded);
	CHECK(hosted.Seen(kAda).displayName == "Ada Freight");
	CHECK(
	    hosted.Run(kAda, kProvision, Provision{"Ada", "Ada", "Again", "Kestrel"}) ==
	    Result::AlreadyProvisioned);
	CHECK(
	    hosted.Run(kAda, kProvision, Provision{"Bea", "Bea", "Bea's", "Kestrel"}) ==
	    Result::NotAuthorised);
	CHECK(hosted.Observe(kHost).companies.size() == 1);

	// Its other commands still need a principal the world has; the host still provisions anyone.
	CHECK(
	    hosted.Admit(kBea, kLoad, Move{"Ship1", "VenueKaupangr", "ItemFurs", 1}).result ==
	    Result::NotAuthorised);
	CHECK(hosted.Provision("Bea") == Result::Succeeded);
	CHECK(hosted.Observe(kHost).companies.size() == 2);
}


TEST_CASE("A ship on station life support uses none of its own, and off it draws its own in order")
{
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	const World::LifeSupport granted = hosted.Support("Ship1");
	for (int step = 0; step < 10; ++step)
		hosted.world.Step();
	CHECK(hosted.Support("Ship1") == granted);

	// A retried provisioning is refused and restores nothing.
	hosted.Support("Ship1").tanks[0] = 5.0;
	CHECK(hosted.Provision("Ada") == Result::AlreadyProvisioned);
	CHECK(hosted.Support("Ship1").tanks[0] == 5.0);
	hosted.Support("Ship1").tanks[0] = 10.0;

	// Fixture bootstrap: Ada's ship off its pad, as travel leaves it when it lets go.
	hosted.Record("Ship1").dockedAt.clear();

	// An hour of 1 s steps at one occupant: 1/24 kg of oxygen and 1/24 of an occupant-day.
	for (int step = 0; step < 3600; ++step)
		hosted.world.Step();
	const World::LifeSupport &used = hosted.Support("Ship1");
	CHECK(used.connectedTo.empty());
	CHECK(used.tanks[0] == doctest::Approx(10.0 - 1.0 / 24.0).epsilon(1e-12));
	CHECK(used.tanks[1] == 10.0);
	CHECK(used.tanks[2] == 10.0);
	CHECK(used.cartridges[0] == doctest::Approx(30.0 - 1.0 / 24.0).epsilon(1e-12));

	// The first tank's last drop, then the second's; never below nothing, and an exhausted
	// cartridge stays at 0.
	hosted.Support("Ship1").tanks = {0.25 / 86400.0, 10.0, 10.0};
	hosted.Support("Ship1").cartridges = {0.5 / 86400.0};
	hosted.world.Step();
	CHECK(hosted.Support("Ship1").tanks[0] == 0.0);
	CHECK(hosted.Support("Ship1").tanks[1] == doctest::Approx(10.0 - 0.75 / 86400.0).epsilon(1e-15));
	CHECK(hosted.Support("Ship1").cartridges[0] == 0.0);
	hosted.world.Step();
	CHECK(hosted.Support("Ship1").cartridges[0] == 0.0);
}


TEST_CASE("A ship docked with every connection taken draws its own until one is let go")
{
	Manifest::Content::ContentSet content = Scenario("trading");
	content.scenarios.at("trading").venues[0].lifeSupportCapacity = 4;
	Hosted hosted{content};
	for (const std::string principal : {"Ada", "Bea", "Cy", "Di"})
		REQUIRE(hosted.Provision(principal) == Result::Succeeded);

	// Fixture bootstrap, as travel's undocking and docking would leave them: Ada's ship leaves, Eve
	// takes the connection it let go of, and Ada's docks again, at a venue with none free.
	hosted.Record("Ship1").dockedAt.clear();
	hosted.world.Step();
	CHECK(hosted.Support("Ship1").connectedTo.empty());
	REQUIRE(hosted.Provision("Eve") == Result::Succeeded);
	CHECK(hosted.Support("Ship5").connectedTo == "VenueKaupangr");
	hosted.Record("Ship1").dockedAt = "VenueKaupangr";
	const double before = hosted.Support("Ship1").tanks[0];
	hosted.world.Step();
	CHECK(hosted.Support("Ship1").connectedTo.empty());
	CHECK(hosted.Support("Ship1").tanks[0] < before);

	// Bea's ship leaves: in the same step Ada's is connected, and draws nothing.
	hosted.Record("Ship2").dockedAt.clear();
	const World::LifeSupport waiting = hosted.Support("Ship1");
	hosted.world.Step();
	CHECK(hosted.Support("Ship2").connectedTo.empty());
	CHECK(hosted.Support("Ship1").connectedTo == "VenueKaupangr");
	CHECK(hosted.Support("Ship1").tanks == waiting.tanks);
	CHECK(hosted.Support("Ship1").cartridges == waiting.cartridges);
}


TEST_CASE("Refill and Replace take the life-support goods from the hold, opening a tote at a time")
{
	// Governance's highport trades both goods, which a ship could unload there.
	Hosted hosted{"governance"};
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	REQUIRE(hosted.Provision("Bea") == Result::Succeeded);
	CHECK(hosted.Service(kAda, kRefill, "Ship1") == Result::CapacityExceeded);

	// Fixture bootstrap: tanks used to 2, 10 and 0 kg and a cartridge to 12 occupant-days. Docked and
	// connected, the ship uses none of them while the commands run.
	hosted.Support("Ship1").tanks = {2.0, 10.0, 0.0};
	hosted.Support("Ship1").cartridges = {12.0};
	const World::LifeSupport used = hosted.Support("Ship1");

	// What is refused writes nothing.
	CHECK(hosted.Service(kAda, kRefill, "Ship9") == Result::UnknownTarget);
	CHECK(hosted.Service(kBea, kRefill, "Ship1") == Result::NotAuthorised);
	CHECK(hosted.Service(kAda, kRefill, "Ship1") == Result::InsufficientStock);
	CHECK(hosted.Service(kAda, kReplace, "Ship1") == Result::InsufficientStock);
	World::LifeSupport &support = hosted.Support("Ship1");
	CHECK(support == used);

	// Fixture bootstrap: a tote each of oxygen (128.25 kg) and of cartridges (two) aboard.
	hosted.Hold("Ship1").lots = {{"ItemCarbonScrubberCartridge", 1}, {"ItemOxygen", 1}};
	CHECK(hosted.Service(kAda, kRefill, "Ship1") == Result::Succeeded);
	CHECK(support.tanks == std::vector<double>{10.0, 10.0, 10.0});
	CHECK(hosted.Hold("Ship1").lots == std::vector<World::Lot>{{"ItemCarbonScrubberCartridge", 1}});
	CHECK(hosted.Hold("Ship1").opened == std::vector<World::Opened>{{"ItemOxygen", 110.25}});
	CHECK(hosted.Service(kAda, kRefill, "Ship1") == Result::CapacityExceeded);

	// The opened tote is drawn on first; it is no tote to unload.
	support.tanks[1] = 9.0;
	CHECK(hosted.Service(kAda, kRefill, "Ship1") == Result::Succeeded);
	CHECK(hosted.Hold("Ship1").opened == std::vector<World::Opened>{{"ItemOxygen", 109.25}});
	CHECK(
	    hosted.Unload(kAda, Move{"Ship1", "VenueJorvik", "ItemOxygen", 1}) ==
	    Result::InsufficientStock);

	// A fresh cartridge in place of the used one, which is thrown away; then the tote's second.
	CHECK(hosted.Service(kAda, kReplace, "Ship1") == Result::Succeeded);
	CHECK(support.cartridges == std::vector<double>{30.0});
	CHECK(hosted.Hold("Ship1").lots.empty());
	CHECK(
	    hosted.Hold("Ship1").opened ==
	    std::vector<World::Opened>{{"ItemCarbonScrubberCartridge", 1.0}, {"ItemOxygen", 109.25}});
	CHECK(hosted.Service(kAda, kReplace, "Ship1") == Result::Succeeded);
	CHECK(hosted.Hold("Ship1").opened == std::vector<World::Opened>{{"ItemOxygen", 109.25}});
	CHECK(hosted.Service(kAda, kReplace, "Ship1") == Result::InsufficientStock);

	// The opened tote still takes its tote of the 160-tote hold.
	hosted.Stock("Company1").holdings = {{"VenueJorvik", "ItemCopper", 160, 0}};
	const Move copper{"Ship1", "VenueJorvik", "ItemCopper", 160};
	CHECK(hosted.Load(kAda, copper) == Result::CapacityExceeded);
	CHECK(hosted.Load(kAda, Move{"Ship1", "VenueJorvik", "ItemCopper", 159}) == Result::Succeeded);

	// Anywhere: the hold is aboard. Fixture bootstrap: the ship off its pad, its last tank used.
	hosted.Record("Ship1").dockedAt.clear();
	support.tanks[2] = 0.0;
	CHECK(hosted.Service(kAda, kRefill, "Ship1") == Result::Succeeded);
	CHECK(support.tanks[2] == 10.0);
	CHECK(hosted.Hold("Ship1").opened == std::vector<World::Opened>{{"ItemOxygen", 99.25}});
}


TEST_CASE("A larger hull's bank is exchanged a tank at a time, every kilogram keeping its owner (L07)")
{
	const std::string kaupangr = "VenueKaupangr";
	const std::string oxygen = "ItemOxygen";
	constexpr double kTote = 128.25;
	Hosted hosted;
	Manifest::Trade::Register(hosted.world, hosted.requests, hosted.identities, hosted.content);
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	REQUIRE(hosted.Provision("Bea") == Result::Succeeded);
	Manifest::Trade::Quote(hosted.world, hosted.identities, hosted.content);
	entt::registry &registry = hosted.world.Registry();
	const auto credits = [&](Kind kind, const std::string &id) -> std::int64_t &
	{ return registry.get<World::Account>(hosted.Find(kind, id)).balance; };
	const auto broker = [&]() -> World::Stock &
	{ return registry.get<World::Stock>(hosted.Find(Kind::Broker, kaupangr)); };

	// What an owner holds of oxygen at Phestos's highport, in kilograms: its totes and its loose
	// oxygen.
	const auto warehoused = [&](const World::Stock &stock)
	{
		const World::Holding *pHolding = World::Find(stock.holdings, kaupangr, oxygen);
		double held =
		    pHolding ? static_cast<double>(pHolding->available + pHolding->reserved) * kTote : 0.0;
		for (const World::Loose &loose : stock.loose)
			if (loose.venueId == kaupangr && loose.itemId == oxygen)
				held += loose.quantity;
		return held;
	};
	const auto ada = [&]
	{
		const World::LifeSupport &lifeSupport = hosted.Support("Ship3");
		return lifeSupport.tanks[0] + lifeSupport.tanks[1] + warehoused(hosted.Stock("Company1")) +
		       World::Aboard(hosted.Hold("Ship3"), oxygen, kTote);
	};

	// Fixture bootstrap: Ada funded for the medium freighter, whose bank its four crew's 100 days give
	// two standard tanks.
	credits(Kind::CompanyAccount, "Company1") = 1'000'000;
	REQUIRE(hosted.Run(kAda, kClaim, Claim{"GrantFreighterMedium"}) == Result::Succeeded);
	CHECK(hosted.Support("Ship3").tanks == std::vector<double>{200.0, 200.0});

	// Off its pad an hour, its crew draw the first tank alone.
	hosted.Record("Ship3").dockedAt.clear();
	for (int step = 0; step < 3600; ++step)
		hosted.world.Step();
	CHECK(hosted.Support("Ship3").tanks[0] == doctest::Approx(200.0 - 4.0 / 24.0).epsilon(1e-12));
	CHECK(hosted.Support("Ship3").tanks[1] == 200.0);
	CHECK(hosted.Service(kAda, kExchange, "Ship3") == Result::NotDocked);

	// Fixture bootstrap: docked again, the first tank used to 40 kg; a tote aboard refills it in part.
	hosted.Record("Ship3").dockedAt = kaupangr;
	hosted.Support("Ship3").tanks[0] = 40.0;
	hosted.Hold("Ship3").lots = {{oxygen, 1}};
	REQUIRE(hosted.Service(kAda, kRefill, "Ship3") == Result::Succeeded);
	CHECK(hosted.Support("Ship3").tanks == std::vector<double>{40.0 + kTote, 200.0});
	CHECK(hosted.Hold("Ship3").lots.empty());
	CHECK(hosted.Hold("Ship3").opened.empty());

	// What is refused writes nothing: another's ship, too little for the fee, every tank full, and the
	// warehouse's room all held for the company's orders.
	const World::LifeSupport refilled = hosted.Support("Ship3");
	// A copy, not a reference: the broker as it was, which the refusals below must leave it.
	const World::Stock brokered = World::Stock{broker()};
	CHECK(hosted.Service(kAda, kExchange, "Ship9") == Result::UnknownTarget);
	CHECK(hosted.Service(kBea, kExchange, "Ship3") == Result::NotAuthorised);
	hosted.Record("Ship3").dockedAt = "VenueThingvellir";
	CHECK(hosted.Service(kAda, kExchange, "Ship3") == Result::WrongVenue);
	hosted.Record("Ship3").dockedAt = kaupangr;
	credits(Kind::CompanyAccount, "Company1") = 24;
	CHECK(hosted.Service(kAda, kExchange, "Ship3") == Result::InsufficientFunds);
	credits(Kind::CompanyAccount, "Company1") = 1'000'000;
	hosted.Support("Ship3").tanks = {200.0, 200.0};
	CHECK(hosted.Service(kAda, kExchange, "Ship3") == Result::CapacityExceeded);
	hosted.Support("Ship3") = refilled;
	hosted.Stock("Company1").holdings = {{kaupangr, oxygen, 0, Manifest::Core::kMaxWarehouseTotes}};
	CHECK(hosted.Service(kAda, kExchange, "Ship3") == Result::CapacityExceeded);
	CHECK(hosted.Stock("Company1").holdings.size() == 1);
	hosted.Stock("Company1").holdings.clear();
	CHECK(hosted.Support("Ship3") == refilled);
	CHECK(hosted.Stock("Company1") == World::Stock{});
	CHECK(broker() == brokered);
	CHECK(credits(Kind::CompanyAccount, "Company1") == 1'000'000);

	// The emptiest tank swapped: the two totes the full tank needs bought from the broker, and what
	// they and the removed tank have over it Ada's at the venue, a whole tote and 96.5 kg loose.
	const double adaBefore = ada();
	const double brokerBefore = warehoused(broker());
	const std::int64_t moneyBefore = credits(Kind::CompanyAccount, "Company1") +
	                                 credits(Kind::BrokerAccount, kaupangr) +
	                                 credits(Kind::VenueAccount, kaupangr);
	const std::int64_t venueBefore = credits(Kind::VenueAccount, kaupangr);
	const std::uint64_t ran = hosted.world.Clock().Step();
	REQUIRE(hosted.Service(kAda, kExchange, "Ship3") == Result::Succeeded);
	CHECK(hosted.Support("Ship3").tanks == std::vector<double>{200.0, 200.0});
	CHECK(hosted.Stock("Company1").holdings == std::vector<World::Holding>{{kaupangr, oxygen, 1, 0}});
	CHECK(hosted.Stock("Company1").loose == std::vector<World::Loose>{{kaupangr, oxygen, 96.5}});
	CHECK(ada() == doctest::Approx(adaBefore + 2.0 * kTote).epsilon(1e-12));
	CHECK(warehoused(broker()) == doctest::Approx(brokerBefore - 2.0 * kTote).epsilon(1e-12));
	CHECK(
	    credits(Kind::CompanyAccount, "Company1") + credits(Kind::BrokerAccount, kaupangr) +
	        credits(Kind::VenueAccount, kaupangr) ==
	    moneyBefore);
	CHECK(credits(Kind::VenueAccount, kaupangr) - venueBefore >= 25);

	// Ten minutes docked, the station swapping the tank.
	const Manifest::Travel::Travel leave{"Ship3", "VenueBreidablik"};
	CHECK(hosted.Support("Ship3").servicedUntil == ran + 600);
	CHECK(
	    hosted.Run(kAda, Manifest::Travel::kTravel, leave, Manifest::Travel::kVersion) ==
	    Result::InService);

	// Fixture bootstrap: the second tank drawn to 150 kg. Ada's own oxygen there fills the next tank,
	// nothing bought, and the removed tank's joins what is left: a tote and 46.5 kg.
	hosted.Support("Ship3").tanks[1] = 150.0;
	const double adaOwn = ada();
	const std::vector<std::byte> payload =
	    BinaryArchive::Write(Service{"Ship3"}, FormatVersion{kVersion});
	const Manifest::Command::Submitted exchange =
	    hosted.requests.Submit(hosted.world, kAda, kExchange, kVersion, Service{"Ship3"});
	hosted.world.Step();
	CHECK(hosted.Outcome(kAda, exchange.sequence) == Result::Succeeded);
	CHECK(hosted.Support("Ship3").tanks == std::vector<double>{200.0, 200.0});
	CHECK(hosted.Stock("Company1").holdings == std::vector<World::Holding>{{kaupangr, oxygen, 1, 0}});
	CHECK(hosted.Stock("Company1").loose.size() == 1);
	CHECK(hosted.Stock("Company1").loose[0].quantity == doctest::Approx(46.5).epsilon(1e-12));
	CHECK(ada() == doctest::Approx(adaOwn).epsilon(1e-12));
	CHECK(warehoused(broker()) == doctest::Approx(brokerBefore - 2.0 * kTote).epsilon(1e-12));

	// Saved and loaded, the tanks, the loose oxygen and the service carry on; an identical retry is
	// answered by the ledger and exchanges nothing.
	Hosted loaded;
	Manifest::Trade::Register(loaded.world, loaded.requests, loaded.identities, loaded.content);
	loaded.world.Load(hosted.world.Save());
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
	CHECK(loaded.Support("Ship3") == hosted.Support("Ship3"));
	CHECK(loaded.Stock("Company1") == hosted.Stock("Company1"));
	const Manifest::Command::Receipt retried = loaded.requests.Admit(
	    loaded.world, kAda, exchange.sequence, std::string{kExchange}, kVersion, payload);
	CHECK(retried.status == Receipt::Status::Completed);
	CHECK(retried.result == Result::Succeeded);
	loaded.world.Step();
	CHECK(loaded.Support("Ship3").tanks == hosted.Support("Ship3").tanks);
	CHECK(loaded.Stock("Company1") == hosted.Stock("Company1"));

	// Free to leave once its service is done.
	const std::uint64_t until = loaded.Support("Ship3").servicedUntil;
	while (loaded.world.Clock().Step() < until)
		loaded.world.Step();
	CHECK(
	    loaded.Run(kAda, Manifest::Travel::kTravel, leave, Manifest::Travel::kVersion) !=
	    Result::InService);
}


TEST_CASE("A ship held by its tank exchange refuses Undock InService, and accepts it once done (L07)")
{
	const std::string kaupangr = "VenueKaupangr";
	Hosted hosted;
	Manifest::Trade::Register(hosted.world, hosted.requests, hosted.identities, hosted.content);
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	REQUIRE(hosted.Provision("Bea") == Result::Succeeded);
	Manifest::Trade::Quote(hosted.world, hosted.identities, hosted.content);
	entt::registry &registry = hosted.world.Registry();
	const auto credits = [&](Kind kind, const std::string &id) -> std::int64_t &
	{ return registry.get<World::Account>(hosted.Find(kind, id)).balance; };

	// Fixture bootstrap: Ada funded for the medium freighter, its first tank used to 40 kg, and it
	// docked at the highport with its helm taken.
	credits(Kind::CompanyAccount, "Company1") = 1'000'000;
	REQUIRE(hosted.Run(kAda, kClaim, Claim{"GrantFreighterMedium"}) == Result::Succeeded);
	CHECK(hosted.Support("Ship3").tanks == std::vector<double>{200.0, 200.0});
	hosted.Record("Ship3").dockedAt = kaupangr;
	hosted.Support("Ship3").tanks[0] = 40.0;
	REQUIRE(
	    hosted.Run(
	        kAda, Manifest::Travel::kHelm, Manifest::Travel::Helm{"Ship3", true},
	        Manifest::Travel::kHelmVersion) == Result::Succeeded);

	// The exchange holds the ship docked: Undock is refused InService and writes nothing.
	std::uint64_t ran = hosted.world.Clock().Step();
	REQUIRE(hosted.Service(kAda, kExchange, "Ship3") == Result::Succeeded);
	CHECK(hosted.Support("Ship3").servicedUntil == ran + 600);
	const entt::entity ship = hosted.Find(Kind::Ship, "Ship3");
	const World::Ship shipBefore = hosted.Record("Ship3");
	const Jettison::Dock::Docking docked = registry.get<Jettison::Dock::Docking>(ship);
	const std::int64_t companyBefore = credits(Kind::CompanyAccount, "Company1");
	const std::int64_t venueBefore = credits(Kind::VenueAccount, kaupangr);
	CHECK(
	    hosted.Run(
	        kAda, Manifest::Travel::kUndock, Manifest::Travel::Undock{"Ship3"},
	        Manifest::Travel::kHelmVersion) == Result::InService);
	CHECK(hosted.Record("Ship3") == shipBefore);
	CHECK(registry.get<Jettison::Dock::Docking>(ship) == docked);
	CHECK(credits(Kind::CompanyAccount, "Company1") == companyBefore);
	CHECK(credits(Kind::VenueAccount, kaupangr) == venueBefore);

	// Once the held time has passed, the helm is the company's again and Undock is accepted.
	const std::uint64_t until = hosted.Support("Ship3").servicedUntil;
	while (hosted.world.Clock().Step() < until)
		hosted.world.Step();
	REQUIRE(
	    hosted.Run(
	        kAda, Manifest::Travel::kHelm, Manifest::Travel::Helm{"Ship3", true},
	        Manifest::Travel::kHelmVersion) == Result::Succeeded);
	CHECK(
	    hosted.Run(
	        kAda, Manifest::Travel::kUndock, Manifest::Travel::Undock{"Ship3"},
	        Manifest::Travel::kHelmVersion) == Result::Succeeded);
	CHECK(hosted.Record("Ship3").dockedAt.empty());
	CHECK(registry.get<Jettison::Dock::Docking>(ship).stage == Jettison::Dock::Stage::Leaving);
}


TEST_CASE("A save whose life support its hull cannot hold, or connected to no venue, does not load")
{
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	World::LifeSupport &support = hosted.Support("Ship1");
	const World::LifeSupport granted = support;
	support.tanks[1] = 10.5;
	const std::vector<std::byte> overfull = hosted.world.Save();
	support = granted;
	support.cartridges.push_back(30.0);
	const std::vector<std::byte> extra = hosted.world.Save();
	support = granted;
	support.tanks[0] = -1.0;
	const std::vector<std::byte> negative = hosted.world.Save();
	support = granted;
	support.connectedTo = "VenueNowhere";
	const std::vector<std::byte> nowhere = hosted.world.Save();
	support = granted;
	World::Cargo &cargo = hosted.Hold("Ship1");
	cargo.lots = {{"ItemCopper", 160}};
	cargo.opened = {{"ItemOxygen", 1.0}};
	const std::vector<std::byte> crowded = hosted.world.Save();
	cargo.lots = {{"ItemCopper", 159}};
	const std::vector<std::byte> full = hosted.world.Save();

	Hosted loaded;
	for (const auto &[save, problem] :
	     {std::pair{&overfull, "holds tanks or cartridges"},
	      {&extra, "holds tanks or cartridges"},
	      {&negative, "less than nothing"},
	      {&nowhere, "a venue the world does not hold"},
	      {&crowded, "more than its hold"}})
	{
		CAPTURE(problem);
		CHECK_THROWS_WITH_AS(
		    loaded.world.Load(*save), doctest::Contains(problem), Jettison::Serialise::FormatError);
	}
	loaded.world.Load(full);
	CHECK(loaded.Hold("Ship1").opened == std::vector<World::Opened>{{"ItemOxygen", 1.0}});
	CHECK(loaded.Support("Ship1") == granted);
}


TEST_CASE("A principal's ID can be a company's, and the two stay apart")
{
	Hosted hosted;
	CHECK(hosted.Provision("Company1") == Result::Succeeded);
	CHECK(hosted.Find(Kind::Principal, "Company1") != hosted.Find(Kind::Company, "Company1"));
	CHECK(hosted.Seen({ActorKind::Principal, "Company1"}).companyId == "Company1");
}


TEST_CASE("Loading and unloading conserve the goods between the venue and the hold")
{
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	hosted.Stock("Company1").holdings = {{"VenueKaupangr", "ItemCopper", 10, 0}};
	auto move = [](std::uint64_t totes) { return Move{"Ship1", "VenueKaupangr", "ItemCopper", totes}; };
	auto split = [&](std::uint64_t atVenue, std::uint64_t aboard)
	{
		const CompanyView ada = hosted.Seen(kAda);
		CHECK(Manifest::Query::Held(ada, "VenueKaupangr", "ItemCopper") == atVenue);
		CHECK(Aboard(ada, "Ship1", "ItemCopper") == aboard);

		// Nothing is kept as a record of zero.
		CHECK(ada.holdings.empty() == (atVenue == 0));
		CHECK(ada.ships[0].cargo.empty() == (aboard == 0));
	};

	CHECK(hosted.Load(kAda, move(4)) == Result::Succeeded);
	split(6, 4);
	CHECK(hosted.Unload(kAda, move(1)) == Result::Succeeded);
	split(7, 3);
	CHECK(hosted.Unload(kAda, move(3)) == Result::Succeeded);
	CHECK(hosted.Seen(kAda).ships[0].cargo.empty());
	hosted.Stock("Company1").holdings = {{"VenueKaupangr", "ItemCopper", 10, 0}};
	CHECK(hosted.Load(kAda, move(10)) == Result::Succeeded);
	split(0, 10);

	// Eighteen totes handled at 0.5% of 12,591 credits each (L49), and nothing else paid.
	CHECK(hosted.Seen(kAda).credits == 25000 - 1134);

	// Unloading at a venue holding none of the item makes its holding, in its place.
	hosted.Stock("Company1").holdings = {
	    {"VenueA", "ItemCopper", 1, 0}, {"VenueZ", "ItemCopper", 1, 0}};
	CHECK(hosted.Unload(kAda, move(10)) == Result::Succeeded);
	const CompanyView ada = hosted.Seen(kAda);
	REQUIRE(ada.holdings.size() == 3);
	CHECK(ada.holdings[1] == World::Holding{"VenueKaupangr", "ItemCopper", 10, 0});
}


TEST_CASE("A rejected move writes nothing")
{
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	hosted.Stock("Company1").holdings = {
	    {"VenueBreidablik", "ItemSalt", 50, 0},
	    {"VenueKaupangr", "ItemCopper", 200, 5},
	    {"VenueKaupangr", "ItemTin", 1, 0}};
	REQUIRE(hosted.Load(kAda, {"Ship1", "VenueKaupangr", "ItemTin", 1}) == Result::Succeeded);
	const CompanyView before = hosted.Seen(kAda);

	auto copper = [](std::uint64_t totes, std::string venue = "VenueKaupangr")
	{ return Move{"Ship1", std::move(venue), "ItemCopper", totes}; };
	const std::uint64_t huge = std::numeric_limits<std::uint64_t>::max();
	const struct
	{
		bool aboard;
		Move move;
		Result expected;
	} rejected[]{
	    {true, {"Ship9", "VenueKaupangr", "ItemCopper", 1}, Result::UnknownTarget},
	    {true, copper(1, "VenueBreidablik"), Result::WrongVenue},
	    {true, {"Ship1", "VenueBreidablik", "ItemSalt", 1}, Result::WrongVenue},
	    {true, {"Ship1", "VenueKaupangr", "ItemBronze", 1}, Result::UnknownTarget},
	    {true, copper(0), Result::InvalidQuantity},
	    // 200 available and 5 reserved: the reserved do not load.
	    {true, copper(203), Result::InsufficientStock},
	    {true, copper(huge), Result::InsufficientStock},
	    // The starter holds 160 totes, one of them tin.
	    {true, copper(160), Result::CapacityExceeded},
	    {false, copper(1), Result::InsufficientStock},
	    {false, {"Ship1", "VenueKaupangr", "ItemTin", 2}, Result::InsufficientStock},
	    {false, {"Ship1", "VenueKaupangr", "ItemTin", huge}, Result::InsufficientStock},
	};
	for (const auto &[aboard, move, expected] : rejected)
	{
		CAPTURE(move.itemId);
		CAPTURE(move.totes);
		CHECK((aboard ? hosted.Load(kAda, move) : hosted.Unload(kAda, move)) == expected);
		CHECK(hosted.Seen(kAda) == before);
	}

	// A player with no company of their own, or a ship of someone else's.
	entt::registry &registry = hosted.world.Registry();
	registry.emplace<World::Principal>(
	    hosted.identities.Create(registry, Kind::Principal, "Bea"), "Bea");
	CHECK(hosted.Load(kBea, copper(1)) == Result::NotAuthorised);
	CHECK(hosted.Observe(kBea).companies.empty());
	CHECK(hosted.Seen(kAda) == before);

	registry.get<World::Ship>(hosted.Find(Kind::Ship, "Ship1")).dockedAt.clear();
	const CompanyView undocked = hosted.Seen(kAda);
	CHECK(hosted.Load(kAda, copper(1)) == Result::NotDocked);
	CHECK(hosted.Unload(kAda, {"Ship1", "VenueKaupangr", "ItemTin", 1}) == Result::NotDocked);

	// Off its pad it draws on its own life support, which the moves leave alone.
	CHECK(hosted.Seen(kAda).holdings == undocked.holdings);
	CHECK(hosted.Seen(kAda).ships[0].cargo == undocked.ships[0].cargo);
}


TEST_CASE("The commands refuse a hull whose hold is not a whole number of totes up to the largest")
{
	for (const double volume :
	     {0x1p64, static_cast<double>(Manifest::Core::kMaxHoldTotes) + 1.0, 160.5, -1.0,
	      std::numeric_limits<double>::quiet_NaN()})
	{
		CAPTURE(volume);
		Manifest::Content::ContentSet content = Scenario("trading");
		for (Manifest::Content::ShipClassSpec &hull : content.hulls)
			hull.baseStats[Manifest::Core::EffectStat::CargoVolume] = volume;
		RegisterTypes();
		SimWorld world{1.0, 0};
		World::Identities &identities = World::RegisterWorld(world);
		Manifest::Command::Requests &requests = Manifest::Command::RegisterRequests(world, identities);
		Manifest::Travel::Fleet &fleet =
		    Manifest::Travel::Register(world, requests, identities, content);
		CHECK_THROWS_AS(
		    RegisterCommands(world, requests, identities, fleet, content), std::invalid_argument);
	}
}


TEST_CASE("A save whose ship carries more than its hull's hold does not load")
{
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	World::Cargo &cargo = hosted.world.Registry().get<World::Cargo>(hosted.Find(Kind::Ship, "Ship1"));
	cargo.lots = {{"ItemCopper", 150}, {"ItemTin", 11}};
	const std::vector<std::byte> over = hosted.world.Save();
	cargo.lots = {{"ItemCopper", 150}, {"ItemTin", 10}};
	const std::vector<std::byte> full = hosted.world.Save();

	Hosted loaded;
	const std::uint64_t before = loaded.world.StateHash();
	CHECK_THROWS_WITH_AS(
	    loaded.world.Load(over), doctest::Contains("more than its hold"),
	    Jettison::Serialise::FormatError);
	CHECK(loaded.world.StateHash() == before);
	loaded.world.Load(full);
	CHECK(Aboard(loaded.Seen(kAda), "Ship1", "ItemTin") == 10);

	// A hull with no CargoVolume carries nothing, though no hull has a hold to name.
	Manifest::Content::ContentSet holdless = Scenario("trading");
	for (Manifest::Content::ShipClassSpec &hull : holdless.hulls)
		hull.baseStats.erase(Manifest::Core::EffectStat::CargoVolume);
	SimWorld world{1.0, 0};
	World::Identities &identities = World::RegisterWorld(world);
	Manifest::Command::Requests &requests = Manifest::Command::RegisterRequests(world, identities);
	RegisterCommands(
	    world, requests, identities, Manifest::Travel::Register(world, requests, identities, holdless),
	    holdless);
	CHECK_THROWS_WITH_AS(
	    world.Load(full), doctest::Contains("more than its hold"), Jettison::Serialise::FormatError);
}


TEST_CASE("A warehouse holds at most its limit of one item for one owner")
{
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	const Move one{"Ship1", "VenueKaupangr", "ItemCopper", 1};
	hosted.Stock("Company1").holdings = {{"VenueKaupangr", "ItemCopper", 1, 0}};
	REQUIRE(hosted.Load(kAda, one) == Result::Succeeded);

	// Full with what is available and what is reserved together.
	hosted.Stock("Company1").holdings = {
	    {"VenueKaupangr", "ItemCopper", Manifest::Core::kMaxWarehouseTotes - 1, 1}};
	const CompanyView full = hosted.Seen(kAda);
	CHECK(hosted.Unload(kAda, one) == Result::CapacityExceeded);
	CHECK(hosted.Seen(kAda) == full);
	hosted.Stock("Company1").holdings = {
	    {"VenueKaupangr", "ItemCopper", Manifest::Core::kMaxWarehouseTotes - 2, 1}};
	CHECK(hosted.Unload(kAda, one) == Result::Succeeded);
	CHECK(
	    Manifest::Query::Held(hosted.Seen(kAda), "VenueKaupangr", "ItemCopper") ==
	    Manifest::Core::kMaxWarehouseTotes - 1);
}


TEST_CASE("A hold carries whole totes, up to its hull's")
{
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	hosted.Stock("Company1").holdings = {
	    {"VenueKaupangr", "ItemCopper", 1000, 0}, {"VenueKaupangr", "ItemTin", 1000, 0}};
	auto move = [](std::string item, std::uint64_t totes)
	{ return Move{"Ship1", "VenueKaupangr", std::move(item), totes}; };
	REQUIRE(hosted.Load(kAda, move("ItemCopper", 150)) == Result::Succeeded);
	REQUIRE(hosted.Load(kAda, move("ItemTin", 10)) == Result::Succeeded);
	const CompanyView full = hosted.Seen(kAda);
	CHECK(hosted.Load(kAda, move("ItemCopper", 1)) == Result::CapacityExceeded);
	CHECK(hosted.Load(kAda, move("ItemTin", 1)) == Result::CapacityExceeded);
	CHECK(hosted.Seen(kAda) == full);
	REQUIRE(hosted.Unload(kAda, move("ItemTin", 1)) == Result::Succeeded);
	CHECK(hosted.Load(kAda, move("ItemCopper", 1)) == Result::Succeeded);
	CHECK(Aboard(hosted.Seen(kAda), "Ship1", "ItemCopper") == 151);
}


TEST_CASE("Cases of a dear good take a hold by the litre, beside its totes")
{
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	hosted.Stock("Company1").holdings = {
	    {"VenueKaupangr", "ItemCopper", 1000, 0}, {"VenueKaupangr", "ItemGold", 1000, 0}};
	auto move = [](std::string item, std::uint64_t count)
	{ return Move{"Ship1", "VenueKaupangr", std::move(item), count}; };

	// The hull's 160 totes: 159 of copper leave a tote's 125 litres, and one case aboard keeps the last
	// tote out.
	REQUIRE(hosted.Load(kAda, move("ItemCopper", 159)) == Result::Succeeded);
	CHECK(hosted.Load(kAda, move("ItemGold", 126)) == Result::CapacityExceeded);
	REQUIRE(hosted.Load(kAda, move("ItemGold", 1)) == Result::Succeeded);
	CHECK(hosted.Load(kAda, move("ItemCopper", 1)) == Result::CapacityExceeded);
	REQUIRE(hosted.Load(kAda, move("ItemGold", 124)) == Result::Succeeded);
	CHECK(hosted.Load(kAda, move("ItemGold", 1)) == Result::CapacityExceeded);

	// More counts than the hold has totes, and a save of them loads.
	REQUIRE(hosted.Unload(kAda, move("ItemCopper", 159)) == Result::Succeeded);
	REQUIRE(hosted.Load(kAda, move("ItemGold", 875)) == Result::Succeeded);
	const std::vector<std::byte> saved = hosted.world.Save();
	Hosted loaded;
	loaded.world.Load(saved);
	CHECK(Aboard(loaded.Seen(kAda), "Ship1", "ItemGold") == 1000);
}


TEST_CASE(
    "Two players start at the governance scenario's highport, and neither moves the other's goods")
{
	Hosted hosted{"governance"};
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	REQUIRE(hosted.Provision("Bea") == Result::Succeeded);
	const entt::registry &registry = hosted.world.Registry();

	// Two regions of one planet, each with its own two accounts: a player governs one, not the planet.
	CHECK(
	    registry.get<World::Region>(hosted.Find(Kind::Region, "RegionGlaukosNorth")).planetId ==
	    registry.get<World::Region>(hosted.Find(Kind::Region, "RegionGlaukosSouth")).planetId);
	for (const Kind kind : {Kind::PublicAccount, Kind::HouseholdAccount})
		CHECK(hosted.Find(kind, "RegionGlaukosNorth") != hosted.Find(kind, "RegionGlaukosSouth"));
	const CompanyView bea = hosted.Seen(kBea);
	CHECK(bea.companyId == "Company2");
	REQUIRE(bea.ships.size() == 1);
	CHECK(bea.ships[0].shipId == "Ship2");
	CHECK(bea.ships[0].dockedAt == "VenueJorvik");

	hosted.Stock("Company1").holdings = {{"VenueJorvik", "ItemCopper", 2, 0}};
	const Move adas{"Ship1", "VenueJorvik", "ItemCopper", 1};
	const Move beas{"Ship2", "VenueJorvik", "ItemCopper", 1};
	CHECK(hosted.Load(kBea, adas) == Result::NotAuthorised);
	CHECK(hosted.Load(kBea, beas) == Result::InsufficientStock);
	CHECK(hosted.Load(kAda, beas) == Result::NotAuthorised);
	CHECK(hosted.Load(kAda, adas) == Result::Succeeded);
	CHECK(hosted.Unload(kBea, adas) == Result::NotAuthorised);
	CHECK(Manifest::Query::Held(hosted.Seen(kAda), "VenueJorvik", "ItemCopper") == 1);
	CHECK(Aboard(hosted.Seen(kAda), "Ship1", "ItemCopper") == 1);
	CHECK(hosted.Seen(kBea) == bea);
}


namespace
{
// The company's account, written as fixture bootstrap.
World::Account &Credits(Hosted &hosted, const std::string &companyId)
{
	return hosted.world.Registry().get<World::Account>(hosted.Find(Kind::CompanyAccount, companyId));
}
} // namespace


TEST_CASE("A save whose fuel is past its tanks or magazine, below 0 or no number, does not load")
{
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	World::Fuel &fuel = hosted.world.Registry().get<World::Fuel>(hosted.Find(Kind::Ship, "Ship1"));
	const World::Fuel full = fuel;
	fuel.reactionMass = 4000.5;
	const std::vector<std::byte> overfull = hosted.world.Save();
	fuel = full;
	fuel.pellets = 12.6;
	const std::vector<std::byte> overloaded = hosted.world.Save();
	fuel = full;
	fuel.reactionMass = -1.0;
	const std::vector<std::byte> negative = hosted.world.Save();
	fuel = full;
	fuel.pellets = std::numeric_limits<double>::quiet_NaN();
	const std::vector<std::byte> nothing = hosted.world.Save();
	fuel = {0.0, 0.0};
	const std::vector<std::byte> empty = hosted.world.Save();

	Hosted loaded;
	for (const auto &[save, problem] :
	     {std::pair{&overfull, "more than its tanks"},
	      {&overloaded, "more than its tanks"},
	      {&negative, "less than nothing"},
	      {&nothing, "less than nothing"}})
	{
		CAPTURE(problem);
		CHECK_THROWS_WITH_AS(
		    loaded.world.Load(*save), doctest::Contains(problem), Jettison::Serialise::FormatError);
	}
	loaded.world.Load(empty);
	CHECK(loaded.Seen(kAda).ships[0].fuel == World::Fuel{});
	CHECK(loaded.Seen(kAda).ships[0].fuelTanks == full);
}


TEST_CASE("A company's credits buy its ship a tier of fuel bunkers, and its tanks grow by them")
{
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	const Upgrade bunkers{"Ship1", "OfferFuelBunkers", 1, 30'000};
	CHECK(hosted.Run(kAda, kUpgrade, bunkers) == Result::InsufficientFunds);
	Credits(hosted, "Company1").balance = 30000;
	CHECK(hosted.Run(kAda, kUpgrade, bunkers) == Result::Succeeded);
	const CompanyView bought = hosted.Seen(kAda);
	CHECK(bought.credits == 0);
	CHECK(bought.ships[0].systems == std::vector<World::Fitting>{{"SkillShipFuelBunkers", 1}});

	// 18 t more of reaction mass tanks, which it refuels into; what it had is still aboard, and the
	// magazine is the hull's.
	CHECK(bought.ships[0].fuelTanks.reactionMass == doctest::Approx(22000.0));
	CHECK(bought.ships[0].fuelTanks.pellets == 12.5);
	CHECK(bought.ships[0].fuel == World::Fuel{4000.0, 12.5});
	CHECK(bought.ships[0].hold == 160);

	// A save with the tanks filled loads, and one past them does not.
	World::Fuel &fuel = hosted.world.Registry().get<World::Fuel>(hosted.Find(Kind::Ship, "Ship1"));
	fuel.reactionMass = 22000.0;
	const std::vector<std::byte> full = hosted.world.Save();
	fuel.reactionMass = 22001.0;
	const std::vector<std::byte> over = hosted.world.Save();
	Hosted loaded;
	loaded.world.Load(full);
	CHECK(loaded.Seen(kAda).ships[0].fuel.reactionMass == 22000.0);
	CHECK_THROWS_WITH_AS(
	    loaded.world.Load(over), doctest::Contains("more than its tanks"),
	    Jettison::Serialise::FormatError);
}


TEST_CASE("A station's operator takes its share of an upgrade's list price, and the rest is the same")
{
	struct Sale
	{
		bool refit;
		int shareBps;
		std::int64_t price;
		std::int64_t share;
	};
	for (const auto &[refit, shareBps, price, share] :
	     {Sale{false, 2000, 27'000, 5'400}, Sale{false, 500, 22'950, 1'350},
	      Sale{false, 3500, 31'050, 9'450}, Sale{true, 2000, 24'300, 4'860},
	      Sale{true, 500, 20'655, 1'215}})
	{
		CAPTURE(refit);
		CAPTURE(shareBps);
		Hosted hosted;
		REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
		entt::registry &registry = hosted.world.Registry();
		const entt::entity market = hosted.Find(Kind::Market, "VenueKaupangr");
		if (refit)
			registry.get<World::Systems>(market).fitted.push_back({"SkillYardRefitDocks", 1});
		registry.get<World::Fees>(market).upgradeShareBps = shareBps;
		const std::int64_t &till =
		    registry.get<World::Account>(hosted.Find(Kind::VenueAccount, "VenueKaupangr")).balance;
		const std::int64_t before = till;

		// A credit short of the price, or quoted another, neither pays.
		const Upgrade holds{"Ship1", "OfferCargoHolds", 1, price};
		Credits(hosted, "Company1").balance = price - 1;
		CHECK(hosted.Run(kAda, kUpgrade, holds) == Result::InsufficientFunds);
		CHECK(Credits(hosted, "Company1").balance == price - 1);
		Credits(hosted, "Company1").balance = price;
		for (const std::int64_t quoted : {price - 1, price + 1})
			CHECK(
			    hosted.Run(kAda, kUpgrade, Upgrade{"Ship1", "OfferCargoHolds", 1, quoted}) ==
			    Result::InvalidPrice);

		// Moved between the quote and the purchase, and back.
		registry.get<World::Fees>(market).upgradeShareBps = shareBps == 500 ? 510 : shareBps - 10;
		CHECK(hosted.Run(kAda, kUpgrade, holds) == Result::InvalidPrice);
		CHECK(Credits(hosted, "Company1").balance == price);
		CHECK_FALSE(registry.all_of<World::Systems>(hosted.Find(Kind::Ship, "Ship1")));
		CHECK(till == before);
		registry.get<World::Fees>(market).upgradeShareBps = shareBps;
		CHECK(hosted.Run(kAda, kUpgrade, holds) == Result::Succeeded);
		CHECK(Credits(hosted, "Company1").balance == 0);
		CHECK(till == before + share);
	}
}


TEST_CASE(
    "A company buys a ship at a dry dock at the station's price, its operator taking its share (L48)")
{
	struct Sale
	{
		int shareBps;
		std::int64_t price;
		std::int64_t share;
	};
	for (const auto &[shareBps, price, share] :
	     {Sale{2000, 60'000, 12'000}, Sale{500, 51'000, 3'000}, Sale{3500, 69'000, 21'000}})
	{
		CAPTURE(shareBps);
		Hosted hosted;
		REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
		entt::registry &registry = hosted.world.Registry();
		World::Fees &fees = registry.get<World::Fees>(hosted.Find(Kind::Market, "VenueVingolf"));

		// Refit docks discount upgrades, not hulls.
		registry.get<World::Systems>(hosted.Find(Kind::Market, "VenueVingolf"))
		    .fitted.push_back({"SkillYardRefitDocks", 1});
		const std::int64_t &till =
		    registry.get<World::Account>(hosted.Find(Kind::VenueAccount, "VenueVingolf")).balance;
		const std::int64_t before = till;
		const BuyShip starter{"VenueVingolf", "HullLoneTraderStarter", price};
		Credits(hosted, "Company1").balance = price - 1;
		fees.shipShareBps = shareBps;
		CHECK(hosted.Run(kAda, kBuyShip, starter) == Result::InsufficientFunds);

		// The share of upgrades is no part of a hull's price.
		fees.upgradeShareBps = shareBps == 500 ? 3500 : 500;

		// The price moved between the quote and the purchase, and back.
		Credits(hosted, "Company1").balance = price;
		fees.shipShareBps = shareBps == 500 ? 510 : shareBps - 10;
		CHECK(hosted.Run(kAda, kBuyShip, starter) == Result::InvalidPrice);
		CHECK(Credits(hosted, "Company1").balance == price);
		CHECK(hosted.Seen(kAda).ships.size() == 1);
		fees.shipShareBps = shareBps;
		REQUIRE(hosted.Run(kAda, kBuyShip, starter) == Result::Succeeded);
		CHECK(Credits(hosted, "Company1").balance == 0);
		CHECK(till == before + share);

		// As new as the first, there though Ada's own ship is at the highport.
		const CompanyView bought = hosted.Seen(kAda);
		REQUIRE(bought.ships.size() == 2);
		const Manifest::Query::ShipView &ship = bought.ships[1];
		CHECK(ship.shipId == "Ship2");
		CHECK(ship.displayName == "Co 2");
		CHECK(ship.hullId == "HullLoneTraderStarter");
		CHECK(ship.dockedAt == "VenueVingolf");
		CHECK(hosted.Support("Ship2").tanks == std::vector<double>{10.0, 10.0, 10.0});
		CHECK(hosted.Support("Ship2").connectedTo == "VenueVingolf");
		CHECK(ship.fuel == World::Fuel{4000.0, 12.5});
		const entt::entity parked = hosted.Find(Kind::Ship, "Ship2");
		const auto *pDocking = registry.try_get<Jettison::Dock::Docking>(parked);
		REQUIRE(pDocking != nullptr);
		CHECK(Jettison::Dock::IsDocked(registry, parked, pDocking->platform));
	}
}


TEST_CASE("A dry dock neither sells nor buys back a hull with no price")
{
	Manifest::Content::ContentSet content = Scenario("trading");
	std::ranges::find(content.hulls, "HullLoneTraderStarter", &Manifest::Content::ShipClassSpec::hullId)
	    ->price.reset();
	std::erase(content.hullsForSale, "HullLoneTraderStarter");
	std::ranges::find(
	    content.scenarios.at("trading").venues, "VenueKaupangr",
	    &Manifest::Content::VenueDefinition::venueId)
	    ->upgrades.push_back({"SkillYardDrydock", 1});
	Hosted hosted{content};
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	Credits(hosted, "Company1").balance = 400'000;
	REQUIRE(hosted.Run(kAda, kClaim, Claim{"GrantFreighterMedium"}) == Result::Succeeded);
	CHECK(
	    hosted.Run(kAda, kBuyShip, BuyShip{"VenueKaupangr", "HullLoneTraderStarter", 60'000}) ==
	    Result::NotForSale);
	CHECK(hosted.Run(kAda, kSellShip, SellShip{"Ship1"}) == Result::NotForSale);

	// A grant's ship is sold as a bought one is.
	CHECK(hosted.Run(kAda, kSellShip, SellShip{"Ship2"}) == Result::Succeeded);
	CHECK(hosted.Seen(kAda).credits == 200'000);
}


TEST_CASE("A refused purchase of a ship pays nothing and makes none")
{
	// The highport with a dry dock, whose pads are small, and Phestos's yards a private port.
	Manifest::Content::ContentSet content = Scenario("trading");
	std::vector<Manifest::Content::VenueDefinition> &venues = content.scenarios.at("trading").venues;
	const auto venue = [&venues](std::string_view venueId) -> Manifest::Content::VenueDefinition &
	{ return *std::ranges::find(venues, venueId, &Manifest::Content::VenueDefinition::venueId); };
	venue("VenueKaupangr").upgrades.push_back({"SkillYardDrydock", 1});
	venue("VenueVingolf").isPublic = false;
	Hosted hosted{content};
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	REQUIRE(hosted.Provision("Bea") == Result::Succeeded);
	const auto refused =
	    [&](const std::string &venueId, const std::string &hullId, std::int64_t price, Result expected)
	{
		CAPTURE(venueId);
		CAPTURE(hullId);
		const CompanyView before = hosted.Seen(kAda);
		CHECK(hosted.Run(kAda, kBuyShip, BuyShip{venueId, hullId, price}) == expected);
		CHECK(hosted.Seen(kAda).credits == before.credits);
		CHECK(hosted.Seen(kAda).ships.size() == before.ships.size());
	};
	Credits(hosted, "Company1").balance = 100'000'000;
	refused("VenueNothing", "HullLoneTraderStarter", 60'000, Result::UnknownTarget);
	refused("VenueVingolf", "HullNothing", 60'000, Result::UnknownTarget);
	refused("VenueVingolf", "HullTraderLongHaul", 60'000, Result::NotForSale);
	refused("VenueBreidablik", "HullLoneTraderStarter", 60'000, Result::WrongVenue);
	refused("VenueKaupangr", "HullPulseCarrier", 6'000'000, Result::NoPadFits);

	// A private port sells to no company it denies.
	entt::registry &registry = hosted.world.Registry();
	const entt::entity yards = hosted.Find(Kind::Market, "VenueVingolf");
	registry.emplace_or_replace<World::Terms>(yards, World::Terms{1, 0, {std::string{"Company1"}}});
	refused("VenueVingolf", "HullLoneTraderStarter", 60'000, Result::NotAuthorised);
	registry.remove<World::Terms>(yards);

	// Two pads take a carrier.
	const BuyShip carrier{"VenueVingolf", "HullPulseCarrier", 6'000'000};
	REQUIRE(hosted.Run(kAda, kBuyShip, carrier) == Result::Succeeded);
	REQUIRE(hosted.Run(kAda, kBuyShip, carrier) == Result::Succeeded);
	refused("VenueVingolf", "HullPulseCarrier", 6'000'000, Result::NoPadFree);

	// The fleet's limit, a grant counting towards it and never refused by it.
	const BuyShip starter{"VenueVingolf", "HullLoneTraderStarter", 60'000};
	for (int ship = 4; ship <= 6; ++ship)
		REQUIRE(hosted.Run(kAda, kBuyShip, starter) == Result::Succeeded);
	refused("VenueVingolf", "HullLoneTraderStarter", 60'000, Result::LimitReached);
	CHECK(hosted.Run(kAda, kClaim, Claim{"GrantFreighterMedium"}) == Result::Succeeded);
	CHECK(hosted.Seen(kAda).ships.back().displayName == "Co 7");
}


TEST_CASE("A company's credits buy its ship a tier of cargo holds, once, and its hold grows by it")
{
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	const Upgrade holds{"Ship1", "OfferCargoHolds", 1, 27'000};

	// A new company's 25,000 credits are short of the offer's 27,000 (D-096).
	const CompanyView start = hosted.Seen(kAda);
	CHECK(start.ships[0].hold == 160);
	CHECK(hosted.Run(kAda, kUpgrade, holds) == Result::InsufficientFunds);
	CHECK(hosted.Seen(kAda) == start);

	// More than the holds cost, as one completed trade leaves it (W15's furs run ended at 29,590).
	Credits(hosted, "Company1").balance = 29590;
	const std::uint64_t sequence = hosted.requests.NextSequence(kAda);
	CHECK(hosted.Run(kAda, kUpgrade, holds) == Result::Succeeded);
	const CompanyView bought = hosted.Seen(kAda);
	CHECK(bought.credits == 2590);
	CHECK(bought.ships[0].hold == 2560);
	CHECK(bought.ships[0].systems == std::vector<World::Fitting>{{"SkillShipCargoHolds", 1}});

	// The request retried is answered from the ledger, and a new one for the tier it has is refused:
	// neither pays or fits again.
	const Receipt retried = hosted.requests.Admit(
	    hosted.world, kAda, sequence, std::string{kUpgrade}, kVersion,
	    BinaryArchive::Write(holds, FormatVersion{kVersion}));
	CHECK(retried.status == Receipt::Status::Completed);
	CHECK(retried.result == Result::Succeeded);
	hosted.world.Step();
	CHECK(hosted.Run(kAda, kUpgrade, holds) == Result::AlreadyFitted);
	CHECK(hosted.Seen(kAda) == bought);

	// The hold takes what the hull's alone would not, and no more.
	hosted.Stock("Company1").holdings = {{"VenueKaupangr", "ItemCopper", 2561, 0}};
	const Move copper{"Ship1", "VenueKaupangr", "ItemCopper", 2561};
	CHECK(hosted.Load(kAda, copper) == Result::CapacityExceeded);
	CHECK(hosted.Load(kAda, {"Ship1", "VenueKaupangr", "ItemCopper", 2560}) == Result::Succeeded);
	CHECK(Aboard(hosted.Seen(kAda), "Ship1", "ItemCopper") == 2560);
}


TEST_CASE("Life Support lengthens a ship's oxygen bank and an algae recycler draws less of it")
{
	struct Tier
	{
		std::uint32_t tier;
		double share;
	};
	Tier share{0, 0.0};
	SUBCASE("none")
	{
	}
	SUBCASE("first tier")
	{
		share = {1, 0.25};
	}
	SUBCASE("second tier")
	{
		share = {2, 0.4};
	}
	SUBCASE("third tier")
	{
		share = {3, 0.5};
	}
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	Credits(hosted, "Company1").balance = 100'000;
	const Upgrade recycler{"Ship1", "OfferAlgaeRecycler", 1, 12'000};
	CHECK(hosted.Run(kAda, kUpgrade, recycler) == Result::NotFittable);

	// 15 days more for one occupant: two cylinders more, empty until filled.
	REQUIRE(
	    hosted.Run(kAda, kUpgrade, Upgrade{"Ship1", "OfferLifeSupport", 1, 9'000}) ==
	    Result::Succeeded);
	CHECK(hosted.Support("Ship1").tanks == std::vector<double>{10.0, 10.0, 10.0, 0.0, 0.0});
	hosted.Hold("Ship1").lots = {{"ItemOxygen", 1}};
	REQUIRE(hosted.Service(kAda, kRefill, "Ship1") == Result::Succeeded);
	CHECK(hosted.Support("Ship1").tanks == std::vector<double>{10.0, 10.0, 10.0, 10.0, 10.0});
	for (std::uint32_t tier = 1; tier <= share.tier; ++tier)
		REQUIRE(
		    hosted.Run(kAda, kUpgrade, Upgrade{"Ship1", "OfferAlgaeRecycler", tier, 12'000}) ==
		    Result::Succeeded);
	CHECK(Credits(hosted, "Company1").balance == 91'000 - 12'000 * std::int64_t{share.tier});

	// Connected to the station it draws nothing, recycler or none.
	const World::LifeSupport docked = hosted.Support("Ship1");
	hosted.world.Step();
	CHECK(hosted.Support("Ship1") == docked);

	// Off its pad an hour: the tanks and the cartridge are drawn less by the tier's share, alike
	// stepped, passed over, and from a save.
	hosted.Record("Ship1").dockedAt.clear();
	hosted.world.Step();
	const std::vector<std::byte> saved = hosted.world.Save();
	const std::uint64_t end = hosted.world.Clock().Step() + 3'599;
	while (hosted.world.Clock().Step() < end)
		hosted.world.Step();
	const World::LifeSupport stepped = hosted.Support("Ship1");
	const double drawn = 1.0 / 24.0 * (1.0 - share.share);
	CHECK(stepped.tanks[0] == doctest::Approx(10.0 - drawn).epsilon(1e-12));
	CHECK(stepped.cartridges[0] == doctest::Approx(30.0 - drawn).epsilon(1e-12));

	Hosted loaded;
	loaded.world.Load(saved);
	while (loaded.world.Clock().Step() < end)
		loaded.world.FastForward(end);
	CHECK(loaded.Support("Ship1") == stepped);
}


TEST_CASE("A refused upgrade pays nothing and fits nothing")
{
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	REQUIRE(hosted.Provision("Bea") == Result::Succeeded);
	Credits(hosted, "Company1").balance = 100000;
	const CompanyView before = hosted.Seen(kAda);
	const struct
	{
		Actor actor;
		Upgrade upgrade;
		Result expected;
	} refused[]{
	    {kAda, {"Ship9", "OfferCargoHolds", 1}, Result::UnknownTarget},
	    {kBea, {"Ship1", "OfferCargoHolds", 1}, Result::NotAuthorised},
	    {kAda, {"Ship1", "OfferNothing", 1}, Result::UnknownTarget},
	    {kAda, {"Ship1", "OfferOutfittingLines", 1}, Result::UnknownTarget},
	    {kAda, {"Ship1", "OfferCargoHolds", 0}, Result::InvalidQuantity},
	    // A tier at a time, and the offer sells only the first.
	    {kAda, {"Ship1", "OfferCargoHolds", 2}, Result::NotFittable},
	};
	for (const auto &[actor, upgrade, expected] : refused)
	{
		CAPTURE(upgrade.shipId);
		CAPTURE(upgrade.offerId);
		CAPTURE(upgrade.tier);
		CHECK(hosted.Run(actor, kUpgrade, upgrade) == expected);
		CHECK(hosted.Seen(kAda) == before);
	}
	const entt::entity market = hosted.Find(Kind::Market, "VenueKaupangr");
	const World::Systems upgrades = hosted.world.Registry().get<World::Systems>(market);
	hosted.world.Registry().remove<World::Systems>(market);
	CHECK(
	    hosted.Run(kAda, kUpgrade, Upgrade{"Ship1", "OfferCargoHolds", 1, 27'000}) ==
	    Result::WrongVenue);
	CHECK(hosted.Seen(kAda) == before);
	hosted.world.Registry().emplace<World::Systems>(market, upgrades);
	World::Ship &ship = hosted.Record("Ship1");
	ship.dockedAt.clear();
	CHECK(
	    hosted.Run(kAda, kUpgrade, Upgrade{"Ship1", "OfferCargoHolds", 1, 27'000}) ==
	    Result::NotDocked);
	CHECK(hosted.Seen(kAda).credits == before.credits);
	CHECK_FALSE(hosted.world.Registry().all_of<World::Systems>(hosted.Find(Kind::Ship, "Ship1")));

	// A hull with no slot for the system, a prerequisite the ship lacks, and a hold past the largest.
	using Manifest::Content::ContentSet;
	const auto starter = [](ContentSet &set) -> Manifest::Content::ShipClassSpec &
	{
		return *std::ranges::find(
		    set.hulls, "HullLoneTraderStarter", &Manifest::Content::ShipClassSpec::hullId);
	};
	ContentSet slotless = Scenario("trading");
	starter(slotless).fitableEffects.clear();
	ContentSet unprepared = Scenario("trading");
	std::ranges::find(
	    unprepared.gameMode.skills, "SkillShipCargoHolds", &Manifest::Core::SkillNode::skillId)
	    ->requiredSkills = {{"SkillShipFuelBunkers", 1}};

	// A second skill of the same effect, which would take the first's place in the hold.
	ContentSet twin = Scenario("trading");
	Manifest::Core::SkillNode second = *std::ranges::find(
	    twin.gameMode.skills, "SkillShipCargoHolds", &Manifest::Core::SkillNode::skillId);
	second.skillId = "SkillShipCargoHoldsTwin";
	twin.gameMode.skills.push_back(second);
	Manifest::Content::OfferDefinition twinOffer = twin.offers.at(0);
	twinOffer.offerId = "OfferTwin";
	twinOffer.skillId = second.skillId;
	twin.offers.push_back(twinOffer);
	{
		Hosted other{twin};
		REQUIRE(other.Provision("Ada") == Result::Succeeded);
		Credits(other, "Company1").balance = 100000;
		REQUIRE(
		    other.Run(kAda, kUpgrade, Upgrade{"Ship1", "OfferCargoHolds", 1, 27'000}) ==
		    Result::Succeeded);
		CHECK(other.Run(kAda, kUpgrade, Upgrade{"Ship1", "OfferTwin", 1}) == Result::NotFittable);
		CHECK(other.Seen(kAda).credits == 73000);
		CHECK(other.Seen(kAda).ships[0].hold == 2560);
	}
	ContentSet vast = Scenario("trading");
	starter(vast).baseStats[Manifest::Core::EffectStat::CargoVolume] =
	    static_cast<double>(Manifest::Core::kMaxHoldTotes - 100);
	for (const auto &[set, expected] :
	     {std::pair<const ContentSet *, Result>{&slotless, Result::NotFittable},
	      {&unprepared, Result::NotFittable},
	      {&vast, Result::CapacityExceeded}})
	{
		Hosted other{*set};
		REQUIRE(other.Provision("Ada") == Result::Succeeded);
		Credits(other, "Company1").balance = 100000;
		CHECK(other.Run(kAda, kUpgrade, Upgrade{"Ship1", "OfferCargoHolds", 1, 27'000}) == expected);
		CHECK(other.Seen(kAda).credits == 100000);
		CHECK(other.Seen(kAda).ships[0].systems.empty());
	}
}


TEST_CASE(
    "A save keeps a ship's systems, and one whose systems break their rules or its hold does not load")
{
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	Credits(hosted, "Company1").balance = 27000;
	REQUIRE(
	    hosted.Run(kAda, kUpgrade, Upgrade{"Ship1", "OfferCargoHolds", 1, 27'000}) ==
	    Result::Succeeded);
	hosted.Hold("Ship1").lots = {{"ItemCopper", 2560}};
	Hosted loaded;
	loaded.world.Load(hosted.world.Save());
	CHECK(loaded.Seen(kAda) == hosted.Seen(kAda));
	CHECK(loaded.Seen(kAda).ships[0].hold == 2560);
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());

	// A technology is the civilisation's, never a ship's system, though its effect is the holds'.
	Manifest::Content::ContentSet known = Scenario("trading");
	Manifest::Core::SkillNode technique = *std::ranges::find(
	    known.gameMode.skills, "SkillShipCargoHolds", &Manifest::Core::SkillNode::skillId);
	technique.skillId = "TechCargoHolds";
	technique.nodeType = Manifest::Core::NodeType::Tech;
	known.gameMode.skills.push_back(technique);
	{
		Hosted taught{known};
		REQUIRE(taught.Provision("Ada") == Result::Succeeded);
		taught.world.Registry().emplace<World::Systems>(
		    taught.Find(Kind::Ship, "Ship1"), World::Systems{{{"TechCargoHolds", 1}}});
		Hosted refused{known};
		CHECK_THROWS_WITH_AS(
		    refused.world.Load(taught.world.Save()), doctest::Contains("has systems it cannot carry"),
		    Jettison::Serialise::FormatError);
	}

	World::Systems &systems =
	    hosted.world.Registry().get<World::Systems>(hosted.Find(Kind::Ship, "Ship1"));
	const struct
	{
		std::vector<World::Fitting> fitted;
		const char *problem;
	} broken[]{
	    {{{"SkillShipCargoHolds", 0}}, "fitted at tier 0"},
	    {{{"SkillShipCargoHolds", 1}, {"SkillShipCargoHolds", 1}}, "out of order or fitted twice"},
	    {{{"SkillNothing", 1}}, "has systems it cannot carry"},
	    // Past the skill's three tiers, which no purchase reaches.
	    {{{"SkillShipCargoHolds", 4}}, "has systems it cannot carry"},
	    // Without its holds, the copper is more than the hull's 160.
	    {{}, "more than its hold"},
	};
	for (const auto &[fitted, problem] : broken)
	{
		CAPTURE(problem);
		systems.fitted = fitted;
		Hosted refused;
		const std::uint64_t before = refused.world.StateHash();
		CHECK_THROWS_WITH_AS(
		    refused.world.Load(hosted.world.Save()), doctest::Contains(problem),
		    Jettison::Serialise::FormatError);
		CHECK(refused.world.StateHash() == before);
	}
}


TEST_CASE("Two systems of one exclusive group are neither bought nor loaded together")
{
	// Cargo holds and a stealth coating made rivals, the starter given a slot for each.
	Manifest::Content::ContentSet rivals = Scenario("trading");
	for (Manifest::Core::SkillNode &skill : rivals.gameMode.skills)
		if (skill.skillId == "SkillShipCargoHolds" || skill.skillId == "SkillShipStealthCoating")
			skill.exclusiveGroupId = "GroupHull";
	std::ranges::find(rivals.hulls, "HullLoneTraderStarter", &Manifest::Content::ShipClassSpec::hullId)
	    ->fitableEffects.emplace_back("StealthCoating");
	Manifest::Content::OfferDefinition coating = rivals.offers.at(0);
	coating.offerId = "OfferStealthCoating";
	coating.skillId = "SkillShipStealthCoating";
	rivals.offers.push_back(coating);

	Hosted hosted{rivals};
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	Credits(hosted, "Company1").balance = 100000;
	REQUIRE(
	    hosted.Run(kAda, kUpgrade, Upgrade{"Ship1", "OfferCargoHolds", 1, 27'000}) ==
	    Result::Succeeded);
	CHECK(
	    hosted.Run(kAda, kUpgrade, Upgrade{"Ship1", "OfferStealthCoating", 1}) == Result::NotFittable);
	CHECK(hosted.Seen(kAda).credits == 73000);
	CHECK(
	    hosted.Seen(kAda).ships[0].systems == std::vector<World::Fitting>{{"SkillShipCargoHolds", 1}});

	hosted.world.Registry().get<World::Systems>(hosted.Find(Kind::Ship, "Ship1")).fitted = {
	    {"SkillShipCargoHolds", 1}, {"SkillShipStealthCoating", 1}};
	Hosted refused{rivals};
	CHECK_THROWS_WITH_AS(
	    refused.world.Load(hosted.world.Save()), doctest::Contains("has systems it cannot carry"),
	    Jettison::Serialise::FormatError);
}


TEST_CASE("An upgrade saved pending, retried after the load and replayed from the start, pays once")
{
	const Upgrade holds{"Ship1", "OfferCargoHolds", 1, 27'000};
	Hosted hosted;
	const std::vector<std::byte> start = hosted.world.Save();
	hosted.world.SetRecording(true);
	hosted.Admit(kHost, kProvision, Provision{"Ada", "Ada", "Co", "Kestrel"});
	hosted.world.Step();

	// As one completed trade leaves it (W15's furs run ended at 29,590), written as bootstrap between
	// the first two steps.
	Credits(hosted, "Company1").balance = 29590;
	const std::uint64_t sequence = hosted.requests.NextSequence(kAda);
	hosted.Admit(kAda, kUpgrade, holds);
	const std::vector<std::byte> pending = hosted.world.Save();
	hosted.world.Step();
	CHECK(hosted.Outcome(kAda, sequence) == Result::Succeeded);
	const CompanyView bought = hosted.Seen(kAda);
	CHECK(bought.credits == 2590);
	CHECK(bought.ships[0].hold == 2560);

	Hosted loaded;
	loaded.world.Load(pending);
	CHECK(loaded.world.Commands().Pending().size() == 1);
	loaded.world.Step();
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
	CHECK(loaded.Seen(kAda) == bought);
	const Receipt retried = loaded.requests.Admit(
	    loaded.world, kAda, sequence, std::string{kUpgrade}, kVersion,
	    BinaryArchive::Write(holds, FormatVersion{kVersion}));
	CHECK(retried.status == Receipt::Status::Completed);
	CHECK(retried.result == Result::Succeeded);
	loaded.world.Step();
	CHECK(loaded.Seen(kAda) == bought);

	Hosted replayed;
	replayed.world.Load(start);
	for (std::uint64_t step = 0; step < 2; ++step)
	{
		if (step == 1)
			Credits(replayed, "Company1").balance = 29590;
		for (const Jettison::Sim::AppliedCommand &applied : hosted.world.Recorded())
			if (applied.step == step)
				replayed.world.Commands().Push(applied.command);
		replayed.world.Step();
	}
	CHECK(replayed.world.StateHash() == hosted.world.StateHash());
	CHECK(replayed.Seen(kAda) == bought);
}


TEST_CASE("Requests run in their step in admission order, the later seeing what the earlier did")
{
	Hosted hosted{"governance"};
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	hosted.Stock("Company1").holdings = {{"VenueJorvik", "ItemCopper", 10, 0}};
	const CompanyView before = hosted.Seen(kAda);
	const Move six{"Ship1", "VenueJorvik", "ItemCopper", 6};
	const Receipt first = hosted.Admit(kAda, kLoad, six);
	const Receipt second = hosted.Admit(kAda, kLoad, six);

	// Two players provisioned in one step.
	const Receipt bea = hosted.Admit(kHost, kProvision, Provision{"Bea", "Bea", "Co", "Kestrel"});
	const Receipt cy = hosted.Admit(kHost, kProvision, Provision{"Cy", "Cy", "Co", "Kestrel"});
	CHECK(second.order == first.order + 1);
	CHECK(cy.order == bea.order + 1);
	CHECK(hosted.Seen(kAda) == before);
	CHECK(hosted.Observe(kBea).companies.empty());

	hosted.world.Step();
	CHECK(hosted.Outcome(kAda, 1) == Result::Succeeded);
	CHECK(hosted.Outcome(kAda, 2) == Result::InsufficientStock);
	CHECK(hosted.requests.Outcome(kAda, 2)->step == hosted.requests.Outcome(kAda, 1)->step);
	CHECK(Manifest::Query::Held(hosted.Seen(kAda), "VenueJorvik", "ItemCopper") == 4);
	CHECK(Aboard(hosted.Seen(kAda), "Ship1", "ItemCopper") == 6);
	CHECK(hosted.Outcome(kHost, 2) == Result::Succeeded);
	CHECK(hosted.Outcome(kHost, 3) == Result::Succeeded);
	CHECK(hosted.Seen(kBea).companyId == "Company2");
	CHECK(hosted.Seen({ActorKind::Principal, "Cy"}).companyId == "Company3");
}


TEST_CASE("A retried command runs once, and the next stage's commands are refused as unsupported")
{
	Hosted hosted;
	const std::vector<std::byte> ada =
	    BinaryArchive::Write(Provision{"Ada", "Ada", "Co", "Kestrel"}, FormatVersion{kVersion});
	const std::vector<std::byte> bea =
	    BinaryArchive::Write(Provision{"Bea", "Bea", "Co", "Kestrel"}, FormatVersion{kVersion});
	auto provision = [&](const std::vector<std::byte> &payload)
	{
		return hosted.requests.Admit(
		    hosted.world, kHost, 1, std::string{kProvision}, kVersion, payload);
	};

	const Receipt queued = provision(ada);
	const Receipt pending = provision(ada);
	CHECK(pending.status == Receipt::Status::Queued);
	CHECK(pending.order == queued.order);
	CHECK(hosted.world.Commands().Pending().size() == 1);
	hosted.world.Step();
	const Receipt completed = provision(ada);
	CHECK(completed.status == Receipt::Status::Completed);
	CHECK(completed.result == Result::Succeeded);
	CHECK(provision(bea).result == Result::RequestConflict);
	CHECK(hosted.world.Commands().Pending().empty());
	CHECK(hosted.Observe(kHost).companies.size() == 1);

	hosted.Stock("Company1").holdings = {{"VenueKaupangr", "ItemCopper", 10, 0}};
	const std::vector<std::byte> load =
	    BinaryArchive::Write(Move{"Ship1", "VenueKaupangr", "ItemCopper", 4}, FormatVersion{kVersion});
	auto send = [&](std::uint64_t sequence, std::string_view command)
	{
		return hosted.requests.Admit(
		    hosted.world, kAda, sequence, std::string{command}, kVersion, load);
	};
	REQUIRE(send(1, kLoad).status == Receipt::Status::Queued);
	hosted.world.Step();
	CHECK(send(1, kLoad).status == Receipt::Status::Completed);
	CHECK(send(1, kUnload).result == Result::RequestConflict);
	hosted.world.Step();
	CHECK(Aboard(hosted.Seen(kAda), "Ship1", "ItemCopper") == 4);

	// A command no rules registered is refused, and refusing one consumes no sequence.
	for (const std::string_view command :
	     {"Manifest.Market.PlaceOrder", "Manifest.Market.CancelOrder", "Manifest.Travel.Depart"})
	{
		CAPTURE(command);
		const Receipt refused = send(2, command);
		CHECK(refused.status == Receipt::Status::Refused);
		CHECK(refused.result == Result::UnsupportedCommand);
	}
	CHECK(hosted.requests.NextSequence(kAda) == 2);
}


TEST_CASE("A save with work pending, and a replay from the start, carry the companies on alike")
{
	const Move adasCopper{"Ship1", "VenueJorvik", "ItemCopper", 4};
	const Move beasTin{"Ship2", "VenueJorvik", "ItemTin", 1};

	Hosted hosted{"governance"};
	const std::vector<std::byte> start = hosted.world.Save();
	hosted.world.SetRecording(true);
	hosted.Admit(kHost, kProvision, Provision{"Ada", "Ada", "Ada's", "Kestrel"});
	hosted.Admit(kHost, kProvision, Provision{"Bea", "Bea", "Bea's", "Kestrel"});
	hosted.world.Step();
	Seed(hosted);
	hosted.Admit(kAda, kLoad, adasCopper);
	hosted.Admit(kBea, kLoad, beasTin);
	hosted.Admit(kBea, kLoad, adasCopper);
	hosted.world.Step();
	hosted.Admit(kAda, kUnload, Move{"Ship1", "VenueJorvik", "ItemCopper", 1});
	hosted.Admit(kAda, kLoad, Move{"Ship1", "VenueJorvik", "ItemTin", 1});
	hosted.world.Step();
	hosted.Admit(kBea, kUnload, beasTin);
	const std::vector<std::byte> save = hosted.world.Save();
	hosted.world.Step();

	CHECK(hosted.Outcome(kBea, 2) == Result::NotAuthorised);
	CHECK(hosted.Outcome(kAda, 3) == Result::InsufficientStock);
	CHECK(hosted.Outcome(kBea, 3) == Result::Succeeded);
	const CompanyView adas = hosted.Seen(kAda);
	CHECK(adas.displayName == "Ada's");
	CHECK(Manifest::Query::Held(adas, "VenueJorvik", "ItemCopper") == 7);
	CHECK(Aboard(adas, "Ship1", "ItemCopper") == 3);
	CHECK(hosted.Seen(kBea).holdings == std::vector<World::Holding>{{"VenueJorvik", "ItemTin", 3, 0}});

	Hosted loaded{"governance"};
	loaded.world.Load(save);
	CHECK(loaded.world.Commands().Pending().size() == 1);
	CHECK(loaded.requests.NextSequence(kBea) == 4);
	loaded.world.Step();
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
	CHECK(loaded.Observe(kHost) == hosted.Observe(kHost));

	Hosted replayed{"governance"};
	replayed.world.Load(start);
	for (std::uint64_t step = 0; step < 4; ++step)
	{
		if (step == 1)
			Seed(replayed);
		for (const Jettison::Sim::AppliedCommand &applied : hosted.world.Recorded())
			if (applied.step == step)
				replayed.world.Commands().Push(applied.command);
		replayed.world.Step();
	}
	CHECK(replayed.world.StateHash() == hosted.world.StateHash());
	CHECK(replayed.Observe(kHost) == hosted.Observe(kHost));
	CHECK(replayed.Outcome(kBea, 2) == Result::NotAuthorised);
	CHECK(replayed.requests.NextSequence(kAda) == 4);

	// The same in every build the gate runs: Debug, Release, sanitised and the TUI off. It moves only
	// with what a save holds or the engine's save format, and a change that moves it says so.
	CHECK(hosted.world.StateHash() == 0x8941e7eb7b622e92ULL);
}


TEST_CASE(
    "A docked ship pays its berth fee each hour, owes what it cannot, with interest, and pays all to "
    "leave")
{
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	entt::registry &registry = hosted.world.Registry();

	// Bea directs the venues' operator, so the day's end leaves their fees as this test sets them.
	registry.get<World::Organisation>(hosted.Find(Kind::Organisation, "OrganisationAlbaPortAuthority"))
	    .principalId = "Bea";
	const entt::entity ship = hosted.Find(Kind::Ship, "Ship1");
	World::Account &account =
	    registry.get<World::Account>(hosted.Find(Kind::CompanyAccount, "Company1"));
	World::Account &phestos =
	    registry.get<World::Account>(hosted.Find(Kind::VenueAccount, "VenueKaupangr"));
	World::Account &briseis =
	    registry.get<World::Account>(hosted.Find(Kind::VenueAccount, "VenueBreidablik"));
	const World::Fees &posted = registry.get<World::Fees>(hosted.Find(Kind::Market, "VenueKaupangr"));
	CHECK(posted.classes.size() == 11);
	REQUIRE(World::Find(posted, "skiff"));
	CHECK(*World::Find(posted, "skiff") == World::ClassFees{"skiff", 100, 20});
	CHECK(posted.berthPerOccupantHour == 2);
	CHECK(posted.arrearsRateBps == 1000);
	const auto stepTo = [&hosted](std::uint64_t step)
	{
		while (hosted.world.Clock().Step() < step)
			hosted.world.Step();
	};
	constexpr std::uint64_t kHour = 3600;

	// The hour's fee as its last step ends, and no sooner: the skiff's 20 and 2 for its occupant, whom
	// Phestos's life support keeps.
	stepTo(kHour - 1);
	CHECK(account.balance == 25'000);
	stepTo(kHour);
	CHECK(account.balance == 24'978);
	CHECK(phestos.balance == 22);

	// With no life support connected, the skiff's 20 alone.
	registry.remove<World::LifeSupport>(ship);
	stepTo(2 * kHour);
	CHECK(account.balance == 24'958);
	CHECK(phestos.balance == 42);

	// What the account cannot pay is owed.
	account.balance = 1;
	stepTo(3 * kHour);
	CHECK(account.balance == 0);
	CHECK(phestos.balance == 43);
	CHECK(registry.get<World::Arrears>(ship) == World::Arrears{19, 0, 3 * kHour - 1});

	// A day's interest as the day ends, before the hour's fee: at a rate above the usury limit, the
	// limit's 35% a year, 350 credits a day on 365,000.
	stepTo(23 * kHour);
	registry.replace<World::Arrears>(ship, 365'000, 0);
	registry.get<World::Fees>(hosted.Find(Kind::Market, "VenueKaupangr")).arrearsRateBps = 100'000;
	stepTo(24 * kHour);
	CHECK(registry.get<World::Arrears>(ship) == World::Arrears{365'370, 0, 0});

	// Leaving pays the arrears to Phestos and the skiff's docking fee to Briseis, not another class's,
	// or the ship does not leave.
	for (World::ClassFees &fees :
	     registry.get<World::Fees>(hosted.Find(Kind::Market, "VenueBreidablik")).classes)
		if (fees.padClass != "skiff")
			fees.docking = 1;
	const Manifest::Travel::Travel toBriseis{"Ship1", "VenueBreidablik"};
	CHECK(
	    hosted.Run(kAda, Manifest::Travel::kTravel, toBriseis, Manifest::Travel::kVersion) ==
	    Result::InsufficientFunds);
	account.balance = 365'370 + 99;
	CHECK(
	    hosted.Run(kAda, Manifest::Travel::kTravel, toBriseis, Manifest::Travel::kVersion) ==
	    Result::InsufficientFunds);
	const std::int64_t oreBefore = phestos.balance;
	account.balance = 365'370 + 100;
	CHECK(
	    hosted.Run(kAda, Manifest::Travel::kTravel, toBriseis, Manifest::Travel::kVersion) ==
	    Result::Succeeded);
	CHECK(account.balance == 0);
	CHECK(phestos.balance == oreBefore + 365'370);
	CHECK(briseis.balance == 100);
	CHECK_FALSE(registry.all_of<World::Arrears>(ship));
}


TEST_CASE(
    "Fines owed are paid each hour before the berths, grow each day, and bar a licence until paid")
{
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	entt::registry &registry = hosted.world.Registry();
	const std::string authority = "OrganisationAlbaPortAuthority";
	registry.emplace<World::Principal>(
	    hosted.identities.Create(registry, Kind::Principal, "Bea"), "Bea");
	const entt::entity company = hosted.Find(Kind::Company, "Company1");
	const entt::entity ship = hosted.Find(Kind::Ship, "Ship1");
	const World::Debt venue{Kind::VenueAccount, "VenueKaupangr", authority, 465'000, 0};
	const World::Debt region{Kind::PublicAccount, "RegionPhestosHighlands", "", 5, 7};
	registry.emplace<World::Debts>(company, std::vector{venue, region});
	Credits(hosted, "Company1").balance = 100'000;
	const auto grant = [&]
	{
		World::Organisation &polity =
		    registry.get<World::Organisation>(hosted.Find(Kind::Organisation, authority));
		polity.principalId = "Bea";
		const Result result = hosted.Run(kBea, kSetLicence, SetLicence{authority, "Company1", true});
		polity.principalId.clear();
		return result;
	};

	// Neither the AI's polity nor a player's licenses a company that owes it.
	CHECK(hosted.Run(kAda, kApply, Apply{authority}) == Result::InsufficientFunds);
	CHECK(grant() == Result::InsufficientFunds);
	CHECK_FALSE(registry.all_of<World::Licences>(company));

	// All the account holds as the hour ends, in order, leaving the berth fee owed too.
	constexpr std::uint64_t kHour = 3600;
	while (hosted.world.Clock().Step() < kHour)
		hosted.world.Step();
	CHECK(Credits(hosted, "Company1").balance == 0);
	CHECK(
	    registry.get<World::Account>(hosted.Find(Kind::VenueAccount, "VenueKaupangr")).balance ==
	    100'000);
	CHECK(registry.get<World::Arrears>(ship).owed == 22);
	World::Debt left = venue;
	left.owed = 365'000;
	CHECK(registry.get<World::Debts>(company).debts == std::vector{left, region});

	// With no ship docked to wake the world, a day of it, saved and passed over, leaves the bytes
	// stepping does: 100 credits on 365,000 at 10% a year, and 5 credits' part of one carried.
	registry.remove<World::Arrears>(ship);
	registry.get<World::Ship>(ship).dockedAt.clear();
	Hosted forwarded;
	forwarded.world.Load(hosted.world.Save());
	while (hosted.world.Clock().Step() < 24 * kHour)
		hosted.world.Step();
	Manifest::Host::ForwardTo(forwarded.world, 24 * kHour);
	CHECK(forwarded.world.Save() == hosted.world.Save());
	left.owed = 365'100;
	World::Debt carried = region;
	carried.carry = 5 * 1000 + 7;
	CHECK(registry.get<World::Debts>(company).debts == std::vector{left, carried});

	// Paid in full, it is licensed again.
	Credits(hosted, "Company1").balance = 500'000;
	while (hosted.world.Clock().Step() < 25 * kHour)
		hosted.world.Step();
	CHECK(Credits(hosted, "Company1").balance == 500'000 - 365'105);
	CHECK_FALSE(registry.all_of<World::Debts>(company));
	CHECK(grant() == Result::Succeeded);
}


TEST_CASE("A save whose fines owed are broken does not load")
{
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	entt::registry &registry = hosted.world.Registry();
	const entt::entity company = hosted.Find(Kind::Company, "Company1");
	const World::Debt whole{Kind::VenueAccount, "VenueKaupangr", "OrganisationAlbaPortAuthority", 5, 7};
	const auto load = [&](std::vector<World::Debt> debts)
	{
		registry.emplace_or_replace<World::Debts>(company, std::move(debts));
		Hosted loaded;
		loaded.world.Load(hosted.world.Save());
		CHECK(loaded.world.StateHash() == hosted.world.StateHash());
	};
	load({whole});
	const auto broken = [&](auto change)
	{
		World::Debt debt = whole;
		change(debt);
		return debt;
	};
	using Jettison::Serialise::FormatError;
	CHECK_THROWS_AS(load({whole, whole}), FormatError);
	CHECK_THROWS_AS(load({broken([](World::Debt &debt) { debt.owed = 0; })}), FormatError);
	CHECK_THROWS_AS(
	    load({broken([](World::Debt &debt) { debt.carry = World::kRateYear; })}), FormatError);
	CHECK_THROWS_AS(load({broken([](World::Debt &debt) { debt.kind = Kind::Market; })}), FormatError);
	CHECK_THROWS_AS(load({broken([](World::Debt &debt) { debt.id = "VenueNowhere"; })}), FormatError);
	CHECK_THROWS_AS(
	    load({broken([](World::Debt &debt) { debt.organisationId = "OrganisationNowhere"; })}),
	    FormatError);
}


TEST_CASE("The principal directing a venue's operator sets its fees, charged from the next charge")
{
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	entt::registry &registry = hosted.world.Registry();
	registry.emplace<World::Principal>(
	    hosted.identities.Create(registry, Kind::Principal, "Bea"), "Bea");
	World::Account &phestos =
	    registry.get<World::Account>(hosted.Find(Kind::VenueAccount, "VenueKaupangr"));
	World::Account &briseis =
	    registry.get<World::Account>(hosted.Find(Kind::VenueAccount, "VenueBreidablik"));
	const World::Fees &posted = registry.get<World::Fees>(hosted.Find(Kind::Market, "VenueKaupangr"));
	const World::Fees defaults = posted;
	const auto stepTo = [&hosted](std::uint64_t step)
	{
		while (hosted.world.Clock().Step() < step)
			hosted.world.Step();
	};
	constexpr std::uint64_t kHour = 3600;

	World::Fees raised = defaults;
	for (World::ClassFees &each : raised.classes)
		each = {each.padClass, each.docking * 5, each.berthPerHour + 30};
	raised.berthPerOccupantHour = 3;
	const auto set = [&hosted](const Actor &actor, std::string venueId, const World::Fees &fees)
	{ return hosted.Run(actor, kSetFees, SetFees{std::move(venueId), fees}); };

	// The Alba Port Authority runs both venues, and the AI runs it until Bea directs it.
	CHECK(set(kBea, "VenueKaupangr", raised) == Result::NotAuthorised);
	registry.get<World::Organisation>(hosted.Find(Kind::Organisation, "OrganisationAlbaPortAuthority"))
	    .principalId = "Bea";
	World::Fees missing = raised;
	missing.classes.pop_back();
	World::Fees unknown = raised;
	unknown.classes[0].padClass = "tender";
	World::Fees negative = raised;
	negative.classes[1].berthPerHour = -1;
	World::Fees owedNegative = raised;
	owedNegative.berthPerOccupantHour = -1;
	World::Fees usurious = raised;
	usurious.arrearsRateBps = 3501;
	const auto sharing = [&raised](int bps, int ships = 2000)
	{
		World::Fees fees = raised;
		fees.upgradeShareBps = bps;
		fees.shipShareBps = ships;
		return fees;
	};
	const struct
	{
		Actor actor;
		std::string venueId;
		World::Fees fees;
		Result expected;
	} refused[]{
	    {kAda, "VenueKaupangr", raised, Result::NotAuthorised},
	    {kBea, "VenueNowhere", raised, Result::UnknownTarget},
	    {kBea, "VenueKaupangr", missing, Result::InvalidQuantity},
	    {kBea, "VenueKaupangr", unknown, Result::InvalidQuantity},
	    {kBea, "VenueKaupangr", negative, Result::InvalidQuantity},
	    {kBea, "VenueKaupangr", owedNegative, Result::InvalidQuantity},
	    {kBea, "VenueKaupangr", usurious, Result::RateTooHigh},
	    {kAda, "VenueKaupangr", sharing(500), Result::NotAuthorised},
	    {kBea, "VenueKaupangr", sharing(490), Result::InvalidQuantity},
	    {kBea, "VenueKaupangr", sharing(3510), Result::InvalidQuantity},
	    {kBea, "VenueKaupangr", sharing(2005), Result::InvalidQuantity},
	    {kBea, "VenueKaupangr", sharing(2000, 490), Result::InvalidQuantity},
	    {kBea, "VenueKaupangr", sharing(2000, 3510), Result::InvalidQuantity},
	    {kBea, "VenueKaupangr", sharing(2000, 2005), Result::InvalidQuantity},
	};
	for (const auto &[actor, venueId, fees, expected] : refused)
	{
		CAPTURE(expected);
		CHECK(set(actor, venueId, fees) == expected);
		CHECK(posted == defaults);
	}

	// The share of upgrades at its least and its most, and a step from the default's; and that of
	// ships, neither moving the other.
	for (const int bps : {500, 3500, 2010})
	{
		CHECK(set(kBea, "VenueKaupangr", sharing(bps)) == Result::Succeeded);
		CHECK(posted.upgradeShareBps == bps);
		CHECK(posted.shipShareBps == 2000);
		CHECK(set(kBea, "VenueKaupangr", sharing(2000, bps)) == Result::Succeeded);
		CHECK(posted.upgradeShareBps == 2000);
		CHECK(posted.shipShareBps == bps);
	}
	REQUIRE(set(kBea, "VenueKaupangr", defaults) == Result::Succeeded);

	// An hour charged at the defaults, 20 and 2 for the occupant, stays charged; set as the next hour
	// runs, the new fees are its fee: 50 and 3.
	stepTo(kHour);
	REQUIRE(phestos.balance == 22);
	REQUIRE(set(kBea, "VenueKaupangr", raised) == Result::Succeeded);
	CHECK(posted == raised);
	stepTo(2 * kHour);
	CHECK(phestos.balance == 22 + 53);

	// The docking fee is paid as the journey starts, and a change after it is not.
	REQUIRE(set(kBea, "VenueBreidablik", defaults) == Result::Succeeded);
	REQUIRE(
	    hosted.Run(
	        kAda, Manifest::Travel::kTravel, Manifest::Travel::Travel{"Ship1", "VenueBreidablik"},
	        Manifest::Travel::kVersion) == Result::Succeeded);
	CHECK(briseis.balance == 100);
	usurious.arrearsRateBps = 3500;
	CHECK(set(kBea, "VenueBreidablik", usurious) == Result::Succeeded);
	CHECK(briseis.balance == 100);
}


TEST_CASE("Saved fees and arrears load, and broken ones do not")
{
	Hosted hosted;
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	entt::registry &registry = hosted.world.Registry();
	const entt::entity ship = hosted.Find(Kind::Ship, "Ship1");
	registry.emplace<World::Arrears>(ship, 5, 7, 42);
	World::Fees &posted = registry.get<World::Fees>(hosted.Find(Kind::Market, "VenueKaupangr"));
	posted.upgradeShareBps = 500;
	posted.shipShareBps = 3500;
	Hosted loaded;
	loaded.world.Load(hosted.world.Save());
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
	CHECK(loaded.world.Registry().get<World::Arrears>(ship) == World::Arrears{5, 7, 42});
	CHECK(
	    loaded.world.Registry().get<World::Fees>(loaded.Find(Kind::Market, "VenueKaupangr")) == posted);
	for (int World::Fees::*const pShare : {&World::Fees::upgradeShareBps, &World::Fees::shipShareBps})
	{
		for (const int bps : {490, 3510, 2005})
		{
			posted.*pShare = bps;
			Hosted refused;
			CHECK_THROWS(refused.world.Load(hosted.world.Save()));
		}
		posted.*pShare = 2000;
	}

	for (const World::Arrears broken : {World::Arrears{0, 0}, World::Arrears{5, World::kRateYear}})
	{
		registry.replace<World::Arrears>(ship, broken);
		Hosted refused;
		CHECK_THROWS(refused.world.Load(hosted.world.Save()));
	}
	registry.replace<World::Arrears>(ship, 5, 0);
	registry.get<World::Ship>(ship).dockedAt.clear();
	Hosted undocked;
	CHECK_THROWS(undocked.world.Load(hosted.world.Save()));
	registry.get<World::Ship>(ship).dockedAt = "VenueKaupangr";
	registry.remove<World::Arrears>(ship);
	registry.get<World::Fees>(hosted.Find(Kind::Market, "VenueKaupangr")).classes[0].docking = -1;
	Hosted negative;
	CHECK_THROWS(negative.world.Load(hosted.world.Save()));
	World::Fees &fees = registry.get<World::Fees>(hosted.Find(Kind::Market, "VenueKaupangr"));
	fees.classes[0].docking = 0;
	std::swap(fees.classes[0], fees.classes[1]);
	Hosted unordered;
	CHECK_THROWS(unordered.world.Load(hosted.world.Save()));
	std::swap(fees.classes[0], fees.classes[1]);
	registry.remove<World::Pricing>(hosted.Find(Kind::Market, "VenueKaupangr"));
	Hosted unpriced;
	CHECK_THROWS(unpriced.world.Load(hosted.world.Save()));
}


TEST_CASE("A save past content's bounds on fees, opened or loose totes or a tax carry does not load")
{
	const auto refused = [](auto change, std::string_view why)
	{
		Hosted source;
		Manifest::Trade::Register(source.world, source.requests, source.identities, source.content);
		REQUIRE(source.Provision("Ada") == Result::Succeeded);
		change(source);
		Hosted loaded;
		Manifest::Trade::Register(loaded.world, loaded.requests, loaded.identities, loaded.content);
		CHECK_THROWS_WITH_AS(
		    loaded.world.Load(source.world.Save()), doctest::Contains(std::string{why}),
		    Jettison::Serialise::FormatError);
	};
	const auto fees = [](Hosted &source) -> World::Fees &
	{ return source.world.Registry().get<World::Fees>(source.Find(Kind::Market, "VenueBreidablik")); };

	// Fees of no pad class, or none at all, which travel to the venue would find none of.
	refused([&](Hosted &source) { fees(source).classes.clear(); }, "not of every pad class");
	refused(
	    [](Hosted &source)
	    { source.world.Registry().remove<World::Fees>(source.Find(Kind::Market, "VenueBreidablik")); },
	    "the market 'VenueBreidablik' has no fees");
	refused(
	    [&](Hosted &source) { fees(source).arrearsRateBps = std::numeric_limits<int>::max(); },
	    "past the highest arrears rate");
	refused(
	    [](Hosted &source) { source.Hold("Ship1").opened = {{"ItemOxygen", 1'000'000.0}}; },
	    "more than a tote of 'ItemOxygen'");
	refused(
	    [](Hosted &source)
	    { source.Stock("Company1").loose = {{"VenueKaupangr", "ItemOxygen", 128.25}}; },
	    "a loose good is a tote or more of 'ItemOxygen'");
	refused(
	    [](Hosted &source) { source.Stock("Company1").loose = {{"VenueKaupangr", "ItemOxygen", 0.0}}; },
	    "a loose good names no venue or item, or is nothing");
	refused(
	    [](Hosted &source)
	    {
		    source.world.Registry()
		        .get<World::Production>(source.Find(Kind::Employer, "RegionPhestosHighlands"))
		        .taxCarry = std::numeric_limits<std::int64_t>::max();
	    },
	    "tax carry is a withheld credit or more");

	// Within them, it loads.
	Hosted source;
	Manifest::Trade::Register(source.world, source.requests, source.identities, source.content);
	REQUIRE(source.Provision("Ada") == Result::Succeeded);
	Hosted loaded;
	Manifest::Trade::Register(loaded.world, loaded.requests, loaded.identities, loaded.content);
	loaded.world.Load(source.world.Save());
	CHECK(loaded.world.StateHash() == source.world.StateHash());
}


TEST_CASE("An AI operator's fees follow its station's occupancy each day, within their bounds")
{
	// Phestos's pads that fit the starter all taken, with connections to spare; Briseis's all free.
	Manifest::Content::ContentSet roomy = Scenario("trading");
	roomy.scenarios.at("trading").venues[0].lifeSupportCapacity = 1000;
	Hosted stepped{roomy};
	Hosted forwarded{roomy};
	for (Hosted *hosted : {&stepped, &forwarded})
		for (int players = 0; hosted->Provision(std::format("Player{}", players)) == Result::Succeeded;
		     ++players)
		{
		}
	REQUIRE(stepped.world.Save() == forwarded.world.Save());
	const std::string phestos = "VenueKaupangr";
	const std::string briseis = "VenueBreidablik";
	const auto level = [](Hosted &hosted, const std::string &venueId) -> int &
	{
		return hosted.world.Registry().get<World::Pricing>(hosted.Find(Kind::Market, venueId)).levelBps;
	};
	const auto posted = [](Hosted &hosted, const std::string &venueId) -> const World::Fees &
	{ return hosted.world.Registry().get<World::Fees>(hosted.Find(Kind::Market, venueId)); };
	const auto skiff = [&posted](Hosted &hosted, const std::string &venueId)
	{ return *World::Find(posted(hosted, venueId), "skiff"); };
	constexpr std::uint64_t kDay = 86'400;

	// Moved as the day's last step ends, not before: Phestos's up a tenth of the defaults, Briseis's
	// down, each to the nearest credit, the arrears rate the default's.
	while (stepped.world.Clock().Step() < kDay - 1)
		stepped.world.Step();
	CHECK(level(stepped, phestos) == 10'000);
	stepped.world.Step();
	CHECK(level(stepped, phestos) == 11'000);
	CHECK(level(stepped, briseis) == 9'000);
	CHECK(skiff(stepped, phestos) == World::ClassFees{"skiff", 110, 22});
	CHECK(
	    *World::Find(posted(stepped, phestos), "cruiser") ==
	    World::ClassFees{"cruiser", 59'400, 11'880});
	CHECK(posted(stepped, phestos).berthPerOccupantHour == 2);
	CHECK(posted(stepped, phestos).arrearsRateBps == 1000);
	CHECK(posted(stepped, phestos).upgradeShareBps == 2000);
	CHECK(posted(stepped, briseis).upgradeShareBps == 2000);
	CHECK(posted(stepped, phestos).shipShareBps == 2000);
	CHECK(skiff(stepped, briseis) == World::ClassFees{"skiff", 90, 18});
	CHECK(posted(stepped, briseis).berthPerOccupantHour == 2);

	// Stepped and passed over to the second day's end alike, to the byte.
	while (stepped.world.Clock().Step() < 2 * kDay)
		stepped.world.Step();
	Manifest::Host::ForwardTo(forwarded.world, 2 * kDay);
	CHECK(forwarded.world.Save() == stepped.world.Save());
	CHECK(level(forwarded, phestos) == 12'000);
	CHECK(level(forwarded, briseis) == 8'000);
	CHECK(skiff(forwarded, briseis) == World::ClassFees{"skiff", 80, 16});

	// Held within half to twice the defaults.
	level(forwarded, phestos) = 20'000;
	level(forwarded, briseis) = 5'000;
	Manifest::Host::ForwardTo(forwarded.world, 3 * kDay);
	CHECK(level(forwarded, phestos) == 20'000);
	CHECK(level(forwarded, briseis) == 5'000);
	CHECK(skiff(forwarded, phestos) == World::ClassFees{"skiff", 200, 40});
	CHECK(skiff(forwarded, briseis) == World::ClassFees{"skiff", 50, 10});
	CHECK(posted(forwarded, briseis).berthPerOccupantHour == 1);

	// The AI leaves the fees of a venue whose operator a player directs.
	forwarded.world.Registry()
	    .get<World::Organisation>(forwarded.Find(Kind::Organisation, "OrganisationAlbaPortAuthority"))
	    .principalId = "Bea";
	level(forwarded, phestos) = 15'000;
	const World::ClassFees held = skiff(forwarded, phestos);
	Manifest::Host::ForwardTo(forwarded.world, 4 * kDay);
	CHECK(level(forwarded, phestos) == 15'000);
	CHECK(skiff(forwarded, phestos) == held);
}


TEST_CASE("Founding by its planet's main station hands over the planet's gates, and their fares")
{
	Hosted hosted{"stargates"};
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	const auto set = [&](const std::string &gateId)
	{
		return hosted.Run(
		    kAda, Manifest::Travel::kSetFareScale, Manifest::Travel::SetFareScale{gateId, 15'000},
		    Manifest::Travel::kVersion);
	};
	CHECK(set("GatePhestosKeleos") == Result::NotAuthorised);
	Credits(hosted, "Company1").balance = 300'000;
	REQUIRE(
	    hosted.Run(kAda, kFound, Found{"RegionPhestosHighlands", "Company1", "Highlands"}) ==
	    Result::Succeeded);

	// Phestos's gates of both kinds are hers, and Briseis's, the same port authority's, are not.
	CHECK(set("GatePhestosKeleos") == Result::Succeeded);
	CHECK(set("MoongatePhestosBriseis") == Result::Succeeded);
	CHECK(set("MoongateBriseisPhestos") == Result::NotAuthorised);
}


TEST_CASE("A company founds its principal's one homeworld in a region no one governs, and keeps it")
{
	Hosted hosted{"governance"};
	CHECK(hosted.Provision("Ada") == Result::Succeeded);
	CHECK(hosted.Provision("Bea") == Result::Succeeded);
	Credits(hosted, "Company1").balance = 300'000;
	const entt::registry &registry = hosted.world.Registry();
	const auto region = [&](const std::string &regionId)
	{ return registry.get<World::Region>(hosted.Find(Kind::Region, regionId)); };
	const auto treasury = [&](const std::string &regionId)
	{ return registry.get<World::Account>(hosted.Find(Kind::PublicAccount, regionId)).balance; };
	const auto found =
	    [&](const Actor &actor, const std::string &regionId, const std::string &companyId)
	{ return hosted.Run(actor, kFound, Found{regionId, companyId, "Northern Republic"}); };

	// Refused, writing nothing.
	CHECK(found(kAda, "RegionNowhere", "Company1") == Result::UnknownTarget);
	CHECK(found(kAda, "RegionGlaukosNorth", "Company9") == Result::UnknownTarget);
	CHECK(found(kBea, "RegionGlaukosNorth", "Company1") == Result::NotAuthorised);
	CHECK(
	    hosted.Run(kAda, kFound, Found{"RegionGlaukosNorth", "Company1", ""}) ==
	    Result::MalformedPayload);
	CHECK(found(kAda, "RegionGlaukosEast", "Company1") == Result::Governed);
	CHECK(found(kBea, "RegionGlaukosSouth", "Company2") == Result::InsufficientFunds);
	CHECK(hosted.identities.Find(Kind::Organisation, "Organisation1") == entt::null);
	CHECK(Credits(hosted, "Company1").balance == 300'000);

	// Founded: the price into the treasury, a polity she directs governing, the rest as it was.
	World::Region before = region("RegionGlaukosNorth");
	CHECK(found(kAda, "RegionGlaukosNorth", "Company1") == Result::Succeeded);
	CHECK(Credits(hosted, "Company1").balance == 100'000);
	CHECK(treasury("RegionGlaukosNorth") == 1'200'000);
	const World::Organisation &polity =
	    registry.get<World::Organisation>(hosted.Find(Kind::Organisation, "Organisation1"));
	CHECK(polity.kind == Manifest::Content::OrganisationKind::Polity);
	CHECK(polity.displayName == "Northern Republic");
	CHECK(polity.principalId == "Ada");
	before.governorId = "Organisation1";
	CHECK(region("RegionGlaukosNorth") == before);

	// One homeworld each, and no one founds in hers.
	CHECK(found(kAda, "RegionGlaukosSouth", "Company1") == Result::AlreadyFounded);
	Credits(hosted, "Company2").balance = 500'000;
	CHECK(found(kBea, "RegionGlaukosNorth", "Company2") == Result::Governed);
	CHECK(region("RegionGlaukosNorth").governorId == "Organisation1");

	// Two founders of the last free region in one step: the first accepted founds it.
	Hosted race{"governance"};
	for (const char *principal : {"Ada", "Bea"})
		CHECK(race.Provision(principal) == Result::Succeeded);
	Credits(race, "Company1").balance = 200'000;
	Credits(race, "Company2").balance = 200'000;
	race.Admit(kBea, kFound, Found{"RegionGlaukosSouth", "Company2", "South"});
	race.Admit(kAda, kFound, Found{"RegionGlaukosSouth", "Company1", "South"});
	race.world.Step();
	CHECK(race.Outcome(kBea, 1) == Result::Succeeded);
	CHECK(race.Outcome(kAda, 1) == Result::Governed);
	CHECK(Credits(race, "Company1").balance == 200'000);

	// Saved and loaded, she still governs it.
	Hosted loaded{"governance"};
	loaded.world.Load(hosted.world.Save());
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
	CHECK(found(kAda, "RegionGlaukosSouth", "Company1") == Result::AlreadyFounded);
}


TEST_CASE("A company buys the rights of a region the AI runs at its price, a governor's next dearer")
{
	Hosted hosted{"governance"};
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	REQUIRE(hosted.Provision("Bea") == Result::Succeeded);
	const entt::registry &registry = hosted.world.Registry();
	const auto region = [&](const std::string &regionId)
	{ return registry.get<World::Region>(hosted.Find(Kind::Region, regionId)); };
	const auto treasury = [&](const std::string &regionId)
	{ return registry.get<World::Account>(hosted.Find(Kind::PublicAccount, regionId)).balance; };
	const auto price = [&](const Actor &actor, const std::string &regionId)
	{
		const Snapshot snapshot = Manifest::Query::Observe(hosted.world, hosted.identities, actor);
		const auto view =
		    std::ranges::find(snapshot.regions, regionId, &Manifest::Query::RegionView::regionId);
		REQUIRE(view != snapshot.regions.end());
		return view->price;
	};
	const auto buy = [&](const Actor &actor, const std::string &regionId, const std::string &companyId,
	                     std::int64_t most)
	{ return hosted.Run(actor, kBuy, Buy{regionId, companyId, most}); };
	constexpr std::int64_t kAny = std::numeric_limits<std::int64_t>::max();
	const std::string east = "RegionGlaukosEast";
	const std::string west = "RegionGlaukosWest";

	// Five credits for each of Glaukos East's people at its one skill's rank 1, less a share as they
	// are unhappy; a region no one governs is founded, not bought.
	const World::Region seen = region(east);
	const Manifest::Content::RegionPriceTuning &tuning = hosted.content.tuning.company.regionPrice;
	CHECK(tuning.creditsPerPersonRank == 5.0);
	CHECK(
	    price(kAda, east) == std::llround(
	                             tuning.creditsPerPersonRank * seen.population *
	                             (1.0 - tuning.mostUnhappyDiscount * (1.0 - seen.happiness / 100.0))));
	CHECK_FALSE(price(kAda, "RegionGlaukosNorth"));

	// Refused, writing nothing.
	Credits(hosted, "Company1").balance = 1'000'000;
	CHECK(buy(kAda, "RegionNowhere", "Company1", kAny) == Result::UnknownTarget);
	CHECK(buy(kAda, east, "Company9", kAny) == Result::UnknownTarget);
	CHECK(buy(kBea, east, "Company1", kAny) == Result::NotAuthorised);
	CHECK(buy(kAda, "RegionGlaukosNorth", "Company1", kAny) == Result::NotForSale);
	CHECK(buy(kAda, east, "Company1", *price(kAda, east) - 1) == Result::InvalidPrice);
	CHECK(buy(kBea, east, "Company2", kAny) == Result::InsufficientFunds);
	CHECK(Credits(hosted, "Company1").balance == 1'000'000);
	CHECK(region(east).governorId == "OrganisationGlaukosEastCouncil");

	// Bought: the price into its treasury, and a polity she directs, named for her company, governing
	// it; the rest as it was.
	const std::int64_t paid = *price(kAda, east);
	const std::int64_t held = treasury(east);
	World::Region before = region(east);
	CHECK(buy(kAda, east, "Company1", paid) == Result::Succeeded);
	CHECK(Credits(hosted, "Company1").balance == 1'000'000 - paid);
	CHECK(treasury(east) == held + paid);
	const World::Organisation &polity =
	    registry.get<World::Organisation>(hosted.Find(Kind::Organisation, "Organisation1"));
	CHECK(polity.kind == Manifest::Content::OrganisationKind::Polity);
	CHECK(
	    polity.displayName ==
	    registry.get<World::Company>(hosted.Find(Kind::Company, "Company1")).displayName);
	CHECK(polity.principalId == "Ada");
	before.governorId = "Organisation1";
	CHECK(region(east) == before);
	CHECK_FALSE(price(kBea, east));
	CHECK(buy(kBea, east, "Company2", kAny) == Result::NotForSale);

	// Not another on the planet till its cooldown has passed (L87).
	CHECK(buy(kAda, west, "Company1", kAny) == Result::LimitReached);
	const std::uint64_t cooled =
	    hosted.world.Clock().Step() +
	    std::uint64_t{hosted.content.tuning.company.expansionCooldownDays} *
	        World::PeriodsOf(hosted.world.FixedStep(), hosted.content.tuning.economy.intervalSeconds)
	            .daySteps;
	while (hosted.world.Clock().Step() < cooled)
		if (hosted.world.FastForward(cooled) == 0)
			hosted.world.Step();

	// Her next costs her a quarter more than anyone else, and her polity governs it too; she founds no
	// homeworld after.
	const std::int64_t others = *price(kBea, west);
	const std::int64_t hers = *price(kAda, west);
	CHECK(
	    std::abs(static_cast<double>(hers) - tuning.portfolioGrowth * static_cast<double>(others)) <=
	    1.0);
	CHECK(buy(kAda, west, "Company1", hers) == Result::Succeeded);
	CHECK(region(west).governorId == "Organisation1");
	CHECK(hosted.identities.Find(Kind::Organisation, "Organisation2") == entt::null);
	CHECK(
	    hosted.Run(kAda, kFound, Found{"RegionGlaukosNorth", "Company1", "North"}) ==
	    Result::AlreadyFounded);

	// Two buyers of one region in one step: the first accepted buys it.
	Hosted race{"governance"};
	for (const char *principal : {"Ada", "Bea"})
		CHECK(race.Provision(principal) == Result::Succeeded);
	Credits(race, "Company1").balance = 1'000'000;
	Credits(race, "Company2").balance = 1'000'000;
	race.Admit(kBea, kBuy, Buy{east, "Company2", kAny});
	race.Admit(kAda, kBuy, Buy{east, "Company1", kAny});
	race.world.Step();
	CHECK(race.Outcome(kBea, 1) == Result::Succeeded);
	CHECK(race.Outcome(kAda, 1) == Result::NotForSale);
	CHECK(Credits(race, "Company1").balance == 1'000'000);
}


TEST_CASE(
    "What a region owes its buyer in default counts towards its price, and one a player governs never "
    "sells")
{
	Hosted hosted{"governance"};
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	REQUIRE(hosted.Provision("Bea") == Result::Succeeded);
	entt::registry &registry = hosted.world.Registry();
	const std::string east = "RegionGlaukosEast";
	const entt::entity region = hosted.Find(Kind::Region, east);
	World::Account &treasury = registry.get<World::Account>(hosted.Find(Kind::PublicAccount, east));
	const auto price = [&](const Actor &actor)
	{
		const Snapshot snapshot = Manifest::Query::Observe(hosted.world, hosted.identities, actor);
		return std::ranges::find(snapshot.regions, east, &Manifest::Query::RegionView::regionId)->price;
	};
	const auto buy = [&](const Actor &actor, const std::string &companyId, std::int64_t most)
	{ return hosted.Run(actor, kBuy, Buy{east, companyId, most}); };
	const std::int64_t full = *price(kAda);
	constexpr std::int64_t kOwed = 1'000;
	REQUIRE(full > kOwed);

	// Counted for the company it is owed to, and only once in default.
	registry.emplace<World::Borrowing>(
	    region, std::vector<World::CreditLine>{{.companyId = "Company1", .owed = kOwed, .since = 1}});
	CHECK(price(kAda) == full);
	registry.get<World::Borrowing>(region).lines[0].defaulted = true;
	CHECK(price(kAda) == full - kOwed);
	CHECK(price(kBea) == full);
	Credits(hosted, "Company1").balance = full - kOwed;
	const std::int64_t held = treasury.balance;
	CHECK(buy(kAda, "Company1", full - kOwed - 1) == Result::InvalidPrice);
	CHECK(buy(kAda, "Company1", full - kOwed) == Result::Succeeded);
	CHECK(Credits(hosted, "Company1").balance == 0);
	CHECK(treasury.balance == held + full - kOwed);
	CHECK_FALSE(registry.all_of<World::Borrowing>(region));

	// Hers now, it is no one's to buy, whatever it owes; and a debt past the price leaves its rest
	// owed.
	registry.emplace<World::Borrowing>(
	    region, std::vector<World::CreditLine>{
	                {.companyId = "Company2", .owed = 2 * full, .since = 1, .defaulted = true}});
	CHECK_FALSE(price(kBea));
	CHECK(buy(kBea, "Company2", full) == Result::NotForSale);

	Hosted deep{"governance"};
	REQUIRE(deep.Provision("Ada") == Result::Succeeded);
	const entt::entity owing = deep.Find(Kind::Region, east);
	deep.world.Registry().emplace<World::Borrowing>(
	    owing, std::vector<World::CreditLine>{
	               {.companyId = "Company1", .owed = 2 * full, .since = 1, .defaulted = true}});
	const std::int64_t balance = Credits(deep, "Company1").balance;
	CHECK(deep.Run(kAda, kBuy, Buy{east, "Company1", 0}) == Result::Succeeded);
	CHECK(Credits(deep, "Company1").balance == balance);
	const std::int64_t left = deep.world.Registry().get<World::Borrowing>(owing).lines.at(0).owed;
	CHECK(left > 0);
	CHECK(left < 2 * full);
}


TEST_CASE(
    "A company lobbies a government the AI runs to drive its people, till its term, resistance or a "
    "player ends it")
{
	Hosted hosted{"governance"};
	REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
	REQUIRE(hosted.Provision("Bea") == Result::Succeeded);
	entt::registry &registry = hosted.world.Registry();
	const auto region = [&](const std::string &regionId) -> World::Region &
	{ return registry.get<World::Region>(hosted.Find(Kind::Region, regionId)); };
	const auto lobbied = [&](const std::string &regionId)
	{ return registry.try_get<World::Lobbied>(hosted.Find(Kind::Region, regionId)); };
	const auto treasury = [&](const std::string &regionId)
	{ return registry.get<World::Account>(hosted.Find(Kind::PublicAccount, regionId)).balance; };
	const auto lobby =
	    [&](const Actor &actor, const std::string &regionId, const std::string &companyId, int quotaBps)
	{ return hosted.Run(actor, kLobby, Lobby{regionId, companyId, quotaBps}); };
	const std::uint64_t daySteps =
	    World::PeriodsOf(hosted.world.FixedStep(), hosted.content.tuning.economy.intervalSeconds)
	        .daySteps;
	const auto runTo = [&](std::uint64_t step)
	{
		while (hosted.world.Clock().Step() < step)
			if (hosted.world.FastForward(step) == 0)
				hosted.world.Step();
	};
	// To the end of the day the clock is in: its last step run.
	const auto endDay = [&] { runTo(World::LastStepOf(hosted.world.Clock().Step(), daySteps) + 1); };
	const Manifest::Content::LobbyTuning &tuning = hosted.content.tuning.company.lobby;
	const int most = hosted.content.tuning.overwork.maxBps;
	const std::string east = "RegionGlaukosEast";
	const std::string west = "RegionGlaukosWest";
	constexpr int kHalfPush = 12'500;

	// Refused, writing nothing: a region no one governs has no government to lobby.
	Credits(hosted, "Company1").balance = 1'000'000;
	Credits(hosted, "Company2").balance = 0;
	CHECK(lobby(kAda, "RegionNowhere", "Company1", kHalfPush) == Result::UnknownTarget);
	CHECK(lobby(kAda, east, "Company9", kHalfPush) == Result::UnknownTarget);
	CHECK(lobby(kBea, east, "Company1", kHalfPush) == Result::NotAuthorised);
	CHECK(lobby(kAda, "RegionGlaukosNorth", "Company1", kHalfPush) == Result::NotAuthorised);
	CHECK(lobby(kAda, east, "Company1", 10'000) == Result::InvalidQuantity);
	CHECK(lobby(kAda, east, "Company1", most + 1) == Result::RateTooHigh);
	CHECK(lobby(kBea, east, "Company2", kHalfPush) == Result::InsufficientFunds);
	CHECK(Credits(hosted, "Company1").balance == 1'000'000);
	CHECK(region(east).quotaBps == 10'000);
	CHECK_FALSE(lobbied(east));

	// Lobbied: the price, its share of the most push for the term, into the treasury; the people
	// driven at once, till the term's end.
	const double share = static_cast<double>(kHalfPush - 10'000) / static_cast<double>(most - 10'000);
	const auto price = static_cast<std::int64_t>(
	    std::ceil(tuning.perPersonDay * region(east).population * tuning.termDays * share));
	CHECK(price > 0);
	const std::int64_t held = treasury(east);
	const std::uint64_t now = hosted.world.Clock().Step();
	CHECK(lobby(kAda, east, "Company1", kHalfPush) == Result::Succeeded);
	CHECK(Credits(hosted, "Company1").balance == 1'000'000 - price);
	CHECK(treasury(east) == held + price);
	CHECK(region(east).quotaBps == kHalfPush);
	REQUIRE(lobbied(east));
	const std::uint64_t term = std::uint64_t{tuning.termDays} * daySteps;
	CHECK(lobbied(east)->companyId == "Company1");
	CHECK(lobbied(east)->quotaBps == kHalfPush);
	CHECK(lobbied(east)->endsStep >= now + term);
	CHECK(lobbied(east)->endsStep <= hosted.world.Clock().Step() + term);
	Credits(hosted, "Company2").balance = 1'000'000;
	CHECK(lobby(kBea, east, "Company2", most) == Result::LimitReached);

	// Saved and loaded, it stands; broken, it does not load.
	{
		Hosted loaded{"governance"};
		loaded.world.Load(hosted.world.Save());
		CHECK(loaded.world.StateHash() == hosted.world.StateHash());
		CHECK(
		    loaded.world.Registry().get<World::Lobbied>(loaded.Find(Kind::Region, east)) ==
		    *lobbied(east));
	}
	{
		Hosted broken{"governance"};
		broken.world.Load(hosted.world.Save());
		broken.world.Registry().get<World::Lobbied>(broken.Find(Kind::Region, east)).companyId =
		    "Company9";
		Hosted loaded{"governance"};
		CHECK_THROWS(loaded.world.Load(broken.world.Save()));
	}

	// Its people content, it holds through each day's end before its term's, and ends at the first
	// after, their quota back at the normal rate.
	const std::uint64_t ends = lobbied(east)->endsStep;
	while (World::LastStepOf(hosted.world.Clock().Step(), daySteps) < ends)
	{
		region(east).happiness = 100.0;
		endDay();
		REQUIRE(lobbied(east));
		CHECK(region(east).quotaBps == kHalfPush);
	}
	endDay();
	CHECK_FALSE(lobbied(east));
	CHECK(region(east).quotaBps == 10'000);

	// Driven too hard, its people resist at the next day's end, ending it early.
	REQUIRE(lobby(kBea, east, "Company2", most) == Result::Succeeded);
	const std::uint64_t early = lobbied(east)->endsStep;
	region(east).happiness = tuning.resistHappiness - 1.0;
	endDay();
	CHECK(hosted.world.Clock().Step() < early);
	CHECK_FALSE(lobbied(east));
	CHECK(region(east).quotaBps == 10'000);

	// A region a player comes to direct: the lobby ends at the day's end, its quota left to her, and
	// no one lobbies it after.
	REQUIRE(lobby(kBea, west, "Company2", kHalfPush) == Result::Succeeded);
	REQUIRE(
	    hosted.Run(kAda, kBuy, Buy{west, "Company1", std::numeric_limits<std::int64_t>::max()}) ==
	    Result::Succeeded);
	region(west).happiness = 100.0;
	endDay();
	CHECK_FALSE(lobbied(west));
	CHECK(region(west).quotaBps == kHalfPush);
	CHECK(lobby(kBea, west, "Company2", kHalfPush) == Result::NotAuthorised);
}
