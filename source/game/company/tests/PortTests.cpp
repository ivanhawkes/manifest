#include "TestHelpers.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <jettison/dock/Docks.h>
#include <jettison/host/Session.h>
#include <jettison/physics/Components.h>
#include <jettison/serialise/Archive.h>
#include <jettison/sim/SimWorld.h>
#include <manifest/space/Cruise.h>

#include <manifest/company/Company.h>
#include <manifest/content/Content.h>
#include <manifest/host/Start.h>
#include <manifest/query/Query.h>
#include <manifest/travel/Travel.h>
#include <manifest/world/Periods.h>
#include <manifest/world/State.h>
#include <manifest/world/World.h>

using Manifest::Command::Actor;
using Manifest::Command::ActorKind;
using Manifest::Command::Receipt;
using Manifest::Command::Result;
using Manifest::World::Kind;
using Manifest::World::PortPhase;
namespace Company = Manifest::Company;
namespace Dock = Jettison::Dock;
namespace Space = Manifest::Space;
namespace Travel = Manifest::Travel;
namespace World = Manifest::World;

namespace
{
const Actor kHost{ActorKind::Administrator, "Host"};
const Actor kAda{ActorKind::Principal, "Ada"};
const Actor kBea{ActorKind::Principal, "Bea"};
constexpr std::string_view kJorvik = "VenueJorvik";

// The governance scenario's port sites on Glaukos: North and South ungoverned, West the AI's.
constexpr std::string_view kNorth = "VenueGlaukosNorthPort";
constexpr std::string_view kSouth = "VenueGlaukosSouthPort";
constexpr std::string_view kWest = "VenueGlaukosWestPort";

// Enough to start a port and found or buy a region besides.
constexpr std::int64_t kWealth = 10'000'000;

// Steps at 1/60 s, as the host runs: bounds a journey round Glaukos's orbit with room to spare.
constexpr std::uint64_t kJourneySteps = std::uint64_t{60} * 60 * 12;


// The governance scenario as the host starts it, each player provisioned in order at Jorvik, so the
// n-th's company is Company<n> and ship Ship<n>, each cruising on its drive's time-compressed power
// law and as rich as kWealth, as bootstrap.
struct Hosted
{
	std::unique_ptr<Jettison::Host::Session> session;
	Jettison::Sim::SimWorld &world{session->World()};
	Manifest::Host::Services services{Manifest::Host::HostedServices(*session)};
	std::size_t provisioned{0};


	explicit Hosted(
	    std::vector<std::string> players = {"Ada", "Bea"}, const std::string &scenario = "governance")
	    : session{Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, scenario})}
	{
		for (const std::string &name : players)
			Provision(name);
	}


	// The next player's company and ship, as rich as kWealth.
	void Provision(const std::string &name)
	{
		const std::size_t at = provisioned++;
		REQUIRE(
		    Run(kHost, Company::kProvision, Company::kVersion,
		        Company::Provision{name, name, name + " Co", "Kestrel"}) == Result::Succeeded);
		world.Registry().get<Space::CruiseDrive>(Find(Kind::Ship, ShipOf(at))).profile.reset();
		Balance(CompanyOf(at)) = kWealth;
	}


	static std::string ShipOf(std::size_t at)
	{
		return "Ship" + std::to_string(at + 1);
	}


	static std::string CompanyOf(std::size_t at)
	{
		return "Company" + std::to_string(at + 1);
	}


	template <typename T> Result Run(const Actor &actor, std::string_view command, const T &payload)
	{
		const Manifest::Command::Submitted submitted =
		    services.requests.Submit(world, actor, command, Company::kVersion, payload);
		REQUIRE(submitted.receipt.status == Receipt::Status::Queued);
		Step();
		const auto completed = services.requests.Outcome(actor, submitted.sequence);
		REQUIRE(completed);
		return completed->result;
	}


	template <typename T>
	Result Run(const Actor &actor, std::string_view command, std::uint32_t version, const T &payload)
	{
		const Manifest::Command::Submitted submitted =
		    services.requests.Submit(world, actor, command, version, payload);
		REQUIRE(submitted.receipt.status == Receipt::Status::Queued);
		Step();
		const auto completed = services.requests.Outcome(actor, submitted.sequence);
		REQUIRE(completed);
		return completed->result;
	}


	Result Start(const Actor &actor, std::string_view venueId, const std::string &companyId)
	{
		return Run(actor, Company::kStartPort, Company::StartPort{std::string{venueId}, companyId});
	}


	Result Deliver(const Actor &actor, std::string_view venueId, const std::string &shipId)
	{
		return Run(actor, Company::kDeliverPort, Company::DeliverPort{std::string{venueId}, shipId});
	}


	Result Abandon(const Actor &actor, std::string_view venueId)
	{
		return Run(actor, Company::kAbandonPort, Company::AbandonPort{std::string{venueId}});
	}


	void Step()
	{
		world.Step();
		(void)world.Events().Take();
	}


	// Passes the steps before the one given, fast-forwarding where the world is quiet.
	void PassTo(std::uint64_t until)
	{
		while (world.Clock().Step() < until)
			if (world.FastForward(until) == 0)
				Step();
	}


	entt::entity Find(Kind kind, const std::string &id) const
	{
		const entt::entity found = services.identities.Find(kind, id);
		REQUIRE_MESSAGE(found != entt::null, id);
		return found;
	}


	entt::entity Market(std::string_view venueId) const
	{
		return Find(Kind::Market, std::string{venueId});
	}


	World::Construction *Construction(std::string_view venueId)
	{
		return world.Registry().try_get<World::Construction>(Market(venueId));
	}


	std::int64_t &Balance(const std::string &companyId)
	{
		return world.Registry().get<World::Account>(Find(Kind::CompanyAccount, companyId)).balance;
	}


	const Manifest::Content::PortTuning &Tuning() const
	{
		return services.fleet.Content().tuning.ports;
	}


	std::int64_t Charge() const
	{
		return Tuning().cost * Tuning().mobilisationBps / 10'000;
	}


	std::uint64_t DaySteps() const
	{
		return World::PeriodsOf(
		           world.FixedStep(), services.fleet.Content().tuning.economy.intervalSeconds)
		    .daySteps;
	}


	std::uint64_t WorkSteps() const
	{
		return DaySteps() * Tuning().workDays;
	}


	// Fixture bootstrap: the ship's hold holding the port's goods, each the share given of them.
	void Load(const std::string &shipId, std::uint64_t share = 1, std::uint64_t of = 1)
	{
		World::Cargo &cargo = world.Registry().get<World::Cargo>(Find(Kind::Ship, shipId));
		cargo.lots.clear();
		for (const Manifest::Content::ItemTotes &input : Tuning().inputs)
			cargo.lots.push_back({input.itemId, input.totes * share / of});
		std::ranges::sort(cargo.lots, {}, &World::Lot::itemId);
	}


	std::uint64_t Held(const std::string &companyId, std::string_view venueId, std::string_view itemId)
	{
		const World::Holding *pHolding = World::Find(
		    world.Registry().get<World::Stock>(Find(Kind::Company, companyId)).holdings, venueId,
		    itemId);
		return pHolding ? pHolding->available : 0;
	}


	// The stations made for the venue: one once it is built, however often.
	std::size_t Stations(std::string_view venueId) const
	{
		std::size_t made = 0;
		for (const auto [entity, platform, rails] :
		     world.Registry().view<const Dock::Platform, const Jettison::Physics::OnRails>().each())
			made += rails.body == venueId ? 1 : 0;
		return made;
	}


	// Starts the port with the company's ship at Jorvik and delivers all its goods, so it is worked.
	void StartWorking(std::string_view venueId, const Actor &actor = kAda, std::size_t at = 0)
	{
		REQUIRE(Start(actor, venueId, CompanyOf(at)) == Result::Succeeded);
		Load(ShipOf(at));
		REQUIRE(Deliver(actor, venueId, ShipOf(at)) == Result::Succeeded);
		REQUIRE(Construction(venueId)->phase == PortPhase::Working);
	}


	const World::Journey &Journey(const std::string &shipId) const
	{
		return world.Registry().get<World::Journey>(Find(Kind::Ship, shipId));
	}


	Result Go(const Actor &actor, const std::string &shipId, std::string_view venueId)
	{
		return Run(
		    actor, Travel::kTravel, Travel::kVersion, Travel::Travel{shipId, std::string{venueId}});
	}


	void RunJourney(const std::string &shipId)
	{
		for (std::uint64_t step = 0; step < kJourneySteps && !Journey(shipId).Ended(); ++step)
			Step();
		REQUIRE(Journey(shipId).Ended());
	}
};
} // namespace


TEST_CASE("A funded port is built, operated by its company's organisation, and docks other ships")
{
	Hosted hosted;
	const std::int64_t cost = hosted.Tuning().cost;

	// A request the company cannot pay for holds nothing.
	hosted.Balance("Company1") = cost - 1;
	CHECK(hosted.Start(kAda, kNorth, "Company1") == Result::InsufficientFunds);
	CHECK(hosted.Construction(kNorth) == nullptr);
	CHECK(hosted.Balance("Company1") == cost - 1);
	hosted.Balance("Company1") = kWealth;
	CHECK(hosted.Start(kBea, kNorth, "Company1") == Result::NotAuthorised);
	CHECK(hosted.Start(kAda, kJorvik, "Company1") == Result::UnknownTarget);

	// Started, it charges the mobilisation for good and holds the rest.
	const std::uint64_t started = hosted.world.Clock().Step();
	REQUIRE(hosted.Start(kAda, kNorth, "Company1") == Result::Succeeded);
	const World::Construction &construction = *hosted.Construction(kNorth);
	CHECK(construction.companyId == "Company1");
	CHECK(construction.phase == PortPhase::Gathering);
	CHECK(construction.reserved == cost - hosted.Charge());
	CHECK(
	    construction.deadline - construction.started ==
	    hosted.DaySteps() * hosted.Tuning().deadlineDays);
	CHECK(construction.started == started);
	CHECK(hosted.Balance("Company1") == kWealth - cost);

	// Its goods, delivered at Jorvik, which serves North; a site it holds nothing at takes none.
	CHECK(hosted.Deliver(kAda, kNorth, "Ship1") == Result::InsufficientStock);
	CHECK(hosted.Deliver(kAda, kWest, "Ship1") == Result::Closed);
	CHECK(hosted.Deliver(kBea, kNorth, "Ship1") == Result::NotAuthorised);
	hosted.Load("Ship1", 1, 2);
	REQUIRE(hosted.Deliver(kAda, kNorth, "Ship1") == Result::Succeeded);
	CHECK(hosted.Construction(kNorth)->phase == PortPhase::Gathering);
	hosted.Load("Ship1");
	REQUIRE(hosted.Deliver(kAda, kNorth, "Ship1") == Result::Succeeded);

	// The rest stays aboard: only what the port still needs is unloaded.
	for (const World::Lot &lot :
	     hosted.world.Registry().get<World::Cargo>(hosted.Find(Kind::Ship, "Ship1")).lots)
	{
		const auto input = std::ranges::find(
		    hosted.Tuning().inputs, lot.itemId, &Manifest::Content::ItemTotes::itemId);
		REQUIRE(input != hosted.Tuning().inputs.end());
		CHECK(lot.totes == input->totes / 2);
	}
	CHECK(hosted.Construction(kNorth)->phase == PortPhase::Working);
	CHECK_FALSE(hosted.world.Registry().all_of<World::Stock>(hosted.Market(kNorth)));
	CHECK(hosted.Stations(kNorth) == 0);

	// Worked its days, it is built, the credits held spent: a private station its company's
	// organisation operates. The berth fees Ship1 pays at Jorvik meanwhile fall due on other steps.
	hosted.PassTo(hosted.Construction(kNorth)->begun + hosted.WorkSteps() - 1);
	hosted.Step();
	CHECK(hosted.Construction(kNorth)->phase == PortPhase::Working);
	const std::int64_t before = hosted.Balance("Company1");
	hosted.Step();
	CHECK(hosted.Construction(kNorth)->phase == PortPhase::Built);
	CHECK(hosted.Construction(kNorth)->reserved == 0);
	CHECK(hosted.Balance("Company1") == before);
	CHECK(hosted.Stations(kNorth) == 1);
	const std::string &operatorId =
	    hosted.world.Registry()
	        .get<World::Broker>(hosted.Find(Kind::Broker, std::string{kNorth}))
	        .operatorId;
	const World::Organisation &runBy =
	    hosted.world.Registry().get<World::Organisation>(hosted.Find(Kind::Organisation, operatorId));
	CHECK(runBy.kind == Manifest::Content::OrganisationKind::Corporation);
	CHECK(runBy.principalId == "Ada");
	CHECK(runBy.displayName == "Ada Co");
	const World::Terms terms = World::TermsOf(
	    hosted.world.Registry(), hosted.services.identities, kNorth,
	    hosted.services.fleet.Content().tuning.bookings.priorityBps);
	CHECK(terms.priorityBps == 0);
	CHECK(terms.denied.empty());
	CHECK(hosted.Start(kBea, kNorth, "Company2") == Result::SiteTaken);
	CHECK(hosted.Abandon(kAda, kNorth) == Result::Closed);

	// Operated: another company's ship docks there, until its owner denies it.
	REQUIRE(hosted.Go(kBea, "Ship2", kNorth) == Result::Succeeded);
	hosted.RunJourney("Ship2");
	CHECK(
	    hosted.world.Registry().get<World::Ship>(hosted.Find(Kind::Ship, "Ship2")).dockedAt == kNorth);
	REQUIRE(
	    hosted.Run(
	        kAda, Travel::kSetTerms, Travel::kBookingVersion,
	        Travel::SetTerms{std::string{kNorth}, 0, {"Company2"}}) == Result::Succeeded);
	REQUIRE(hosted.Go(kBea, "Ship2", kJorvik) == Result::Succeeded);
	hosted.RunJourney("Ship2");
	CHECK(hosted.Go(kBea, "Ship2", kNorth) == Result::NotAuthorised);

	// Every player sees who holds it; only its own sees what it holds.
	const Manifest::Query::Snapshot seen =
	    Manifest::Query::Observe(hosted.world, hosted.services.identities, kBea);
	REQUIRE(seen.ports.size() == 1);
	CHECK(seen.ports[0].venueId == kNorth);
	CHECK(seen.ports[0].construction.companyId == "Company1");
}


TEST_CASE("Another player's region refuses an unsolicited port, and the first funded start wins a site")
{
	Hosted hosted;

	// Bea's homeworld is hers to build on; no one else's.
	REQUIRE(
	    hosted.Run(
	        kBea, Company::kFound,
	        Company::Found{"RegionGlaukosSouth", "Company2", "South Republic"}) == Result::Succeeded);
	CHECK(hosted.Start(kAda, kSouth, "Company1") == Result::NotAuthorised);
	CHECK(hosted.Construction(kSouth) == nullptr);
	CHECK(hosted.Balance("Company1") == kWealth);
	CHECK(hosted.Start(kBea, kSouth, "Company2") == Result::Succeeded);

	// Two starts in one step: the first accepted holds the AI's West, the second pays nothing.
	const std::int64_t beas = hosted.Balance("Company2");
	const auto first = hosted.services.requests.Submit(
	    hosted.world, kAda, Company::kStartPort, Company::kVersion,
	    Company::StartPort{std::string{kWest}, "Company1"});
	const auto second = hosted.services.requests.Submit(
	    hosted.world, kBea, Company::kStartPort, Company::kVersion,
	    Company::StartPort{std::string{kWest}, "Company2"});
	hosted.Step();
	CHECK(hosted.services.requests.Outcome(kAda, first.sequence)->result == Result::Succeeded);
	CHECK(hosted.services.requests.Outcome(kBea, second.sequence)->result == Result::SiteTaken);
	CHECK(hosted.Balance("Company2") == beas);
	CHECK(hosted.Construction(kWest)->companyId == "Company1");

	// A neighbour's port uses no other region's opportunity.
	CHECK(hosted.Start(kBea, kNorth, "Company2") == Result::Succeeded);
}


TEST_CASE("A port abandoned or past its deadline opens its site and returns what is unspent")
{
	Hosted hosted;
	const std::int64_t held = hosted.Tuning().cost - hosted.Charge();
	const std::string steel = "ItemSteel";

	SUBCASE("Abandoned while its goods are gathered: the held credits and the goods come back")
	{
		REQUIRE(hosted.Start(kAda, kNorth, "Company1") == Result::Succeeded);
		hosted.Load("Ship1", 1, 2);
		REQUIRE(hosted.Deliver(kAda, kNorth, "Ship1") == Result::Succeeded);
		CHECK(hosted.Abandon(kBea, kNorth) == Result::NotAuthorised);
		REQUIRE(hosted.Abandon(kAda, kNorth) == Result::Succeeded);
		CHECK(hosted.Construction(kNorth) == nullptr);
		CHECK_FALSE(hosted.world.Registry().all_of<World::Stock>(hosted.Market(kNorth)));
		CHECK(hosted.Balance("Company1") == kWealth - hosted.Charge());
		CHECK(hosted.Held("Company1", kJorvik, steel) == 200);
		CHECK(hosted.Abandon(kAda, kNorth) == Result::UnknownTarget);

		// Open again, to anyone, at the full charge.
		CHECK(hosted.Start(kBea, kNorth, "Company2") == Result::Succeeded);
	}
	SUBCASE("Abandoned half worked: half the held credits come back, the work and goods lost")
	{
		hosted.StartWorking(kNorth);
		hosted.PassTo(hosted.Construction(kNorth)->begun + hosted.WorkSteps() / 2);
		const std::int64_t before = hosted.Balance("Company1");
		REQUIRE(hosted.Abandon(kAda, kNorth) == Result::Succeeded);
		CHECK(hosted.Balance("Company1") == before + held - held / 2);
		CHECK(hosted.Held("Company1", kJorvik, steel) == 0);
		CHECK(hosted.Stations(kNorth) == 0);
	}
	SUBCASE("Past its deadline, which no token delivery extends")
	{
		REQUIRE(hosted.Start(kAda, kNorth, "Company1") == Result::Succeeded);
		const std::uint64_t deadline = hosted.Construction(kNorth)->deadline;
		hosted.PassTo(deadline - 1);
		World::Cargo &cargo =
		    hosted.world.Registry().get<World::Cargo>(hosted.Find(Kind::Ship, "Ship1"));
		cargo.lots = {{steel, 1}};
		REQUIRE(hosted.Deliver(kAda, kNorth, "Ship1") == Result::Succeeded);
		REQUIRE(hosted.Construction(kNorth) != nullptr);
		CHECK(hosted.Construction(kNorth)->deadline == deadline);
		const std::int64_t before = hosted.Balance("Company1");
		hosted.Step();
		CHECK(hosted.Construction(kNorth) == nullptr);
		CHECK(hosted.Balance("Company1") == before + held);
		CHECK(hosted.Held("Company1", kJorvik, steel) == 1);
		CHECK(hosted.Start(kAda, kNorth, "Company1") == Result::Succeeded);
	}
}


TEST_CASE("A governor who takes the region during the build leaves the port to be built")
{
	Hosted hosted;
	hosted.StartWorking(kWest);
	const std::optional<std::int64_t> price = World::RegionPrice(
	    hosted.world.Registry(), hosted.services.identities,
	    hosted.Find(Kind::Region, "RegionGlaukosWest"), 0);
	REQUIRE(price);
	REQUIRE(
	    hosted.Run(kBea, Company::kBuy, Company::Buy{"RegionGlaukosWest", "Company2", *price}) ==
	    Result::Succeeded);
	hosted.PassTo(hosted.Construction(kWest)->begun + hosted.WorkSteps() + 1);
	CHECK(hosted.Construction(kWest)->phase == PortPhase::Built);
	CHECK(hosted.Stations(kWest) == 1);
	const std::string &operatorId =
	    hosted.world.Registry()
	        .get<World::Broker>(hosted.Find(Kind::Broker, std::string{kWest}))
	        .operatorId;
	CHECK(
	    hosted.world.Registry()
	        .get<World::Organisation>(hosted.Find(Kind::Organisation, operatorId))
	        .principalId == "Ada");
}


TEST_CASE("A port saved either side of its start and of its building loads as it was, built once")
{
	Hosted hosted;
	const auto submitted = hosted.services.requests.Submit(
	    hosted.world, kAda, Company::kStartPort, Company::kVersion,
	    Company::StartPort{std::string{kNorth}, "Company1"});
	const std::vector<std::byte> pending = hosted.world.Save();
	hosted.Step();
	REQUIRE(hosted.Construction(kNorth) != nullptr);
	const std::vector<std::byte> started = hosted.world.Save();
	const std::int64_t charged = kWealth - hosted.Tuning().cost;

	// Loaded before it started, it starts the same, and charges once.
	Hosted early;
	early.world.Load(pending);
	early.Step();
	CHECK(early.world.StateHash() == hosted.world.StateHash());
	CHECK(early.Balance("Company1") == charged);

	// The start retried is answered from the ledger, and another holds nothing more.
	const Receipt retried = early.services.requests.Admit(
	    early.world, kAda, submitted.sequence, std::string{Company::kStartPort}, Company::kVersion,
	    Jettison::Serialise::BinaryArchive::Write(
	        Company::StartPort{std::string{kNorth}, "Company1"},
	        Jettison::Serialise::FormatVersion{Company::kVersion}));
	CHECK(retried.status == Receipt::Status::Completed);
	CHECK(retried.result == Result::Succeeded);
	early.Step();
	CHECK(early.Start(kAda, kNorth, "Company1") == Result::SiteTaken);
	CHECK(early.Balance("Company1") == charged);

	// Loaded after, it is the same port.
	Hosted late;
	late.world.Load(started);
	CHECK(*late.Construction(kNorth) == *hosted.Construction(kNorth));

	// Worked, saved before and after it is built: building, replayed, makes one station.
	for (Hosted *pEach : {&hosted, &late})
	{
		pEach->Load("Ship1");
		REQUIRE(pEach->Deliver(kAda, kNorth, "Ship1") == Result::Succeeded);
	}
	CHECK(late.world.StateHash() == hosted.world.StateHash());
	const std::uint64_t built = hosted.Construction(kNorth)->begun + hosted.WorkSteps();
	hosted.PassTo(built - 1);
	const std::vector<std::byte> working = hosted.world.Save();
	hosted.PassTo(built + 1);
	REQUIRE(hosted.Construction(kNorth)->phase == PortPhase::Built);
	const std::vector<std::byte> done = hosted.world.Save();
	Hosted replayed;
	replayed.world.Load(working);
	replayed.PassTo(built + 1);
	CHECK(replayed.world.StateHash() == hosted.world.StateHash());
	CHECK(replayed.Stations(kNorth) == 1);
	Hosted after;
	after.world.Load(done);
	after.PassTo(built + 1 + hosted.WorkSteps());
	CHECK(after.Stations(kNorth) == 1);
	CHECK(after.Construction(kNorth)->phase == PortPhase::Built);
}


TEST_CASE("A save whose port breaks its rules does not load")
{
	Hosted hosted;
	REQUIRE(hosted.Start(kAda, kNorth, "Company1") == Result::Succeeded);
	World::Construction &construction = *hosted.Construction(kNorth);
	const World::Construction kept = construction;
	const auto refused = [&]
	{
		Hosted loaded;
		CHECK_THROWS(loaded.world.Load(hosted.world.Save()));
	};
	construction.reserved = -1;
	refused();
	construction = kept;
	construction.companyId = "Company9";
	refused();
	construction = kept;
	construction.deadline = construction.started;
	refused();
	construction = kept;
	construction.phase = PortPhase::Working;
	construction.begun = construction.started;
	refused();
	construction = kept;
	hosted.world.Registry().remove<World::Stock>(hosted.Market(kNorth));
	refused();
}


TEST_CASE("Each region the stargates world's sites serve can have a port built there by a company")
{
	Hosted hosted{{}, "stargates"};
	const Manifest::Content::ScenarioDefinition &scenario =
	    hosted.services.fleet.Content().scenarios.at("stargates");

	// One site a region of the added systems, its market as authored: it makes, wants and holds nothing.
	std::size_t sites = 0;
	for (const Manifest::Content::VenueDefinition &venue : scenario.venues)
		if (!venue.site.empty())
		{
			++sites;
			CHECK(std::ranges::all_of(
			    venue.market, [](const Manifest::Content::MarketEntry &entry)
			    { return entry.production == 0.0 && entry.demand == 0.0 && entry.stock == 0; }));
		}
	CHECK(sites == 12);

	// Players start farther out as the hub fills; one starts where a site's region is served.
	constexpr std::size_t kGuild = 60;
	const Manifest::Content::VenueDefinition *pSite = nullptr;
	std::size_t at = 0;
	for (; at < kGuild && !pSite; ++at)
	{
		hosted.Provision("Player" + std::to_string(at));
		const std::string &dockedAt =
		    hosted.world.Registry().get<World::Ship>(hosted.Find(Kind::Ship, Hosted::ShipOf(at))).dockedAt;
		const auto here = std::ranges::find(
		    scenario.venues, dockedAt, &Manifest::Content::VenueDefinition::venueId);
		REQUIRE(here != scenario.venues.end());
		for (const Manifest::Content::VenueDefinition &venue : scenario.venues)
			if (!pSite && !venue.site.empty() &&
			    std::ranges::any_of(
			        here->regions, [&venue](const Manifest::Content::RegionSelection &selection)
			        { return selection.regionId == venue.site; }))
				pSite = &venue;
	}
	REQUIRE(pSite != nullptr);
	--at;

	const Actor player{ActorKind::Principal, "Player" + std::to_string(at)};
	hosted.StartWorking(pSite->venueId, player, at);
	hosted.PassTo(hosted.Construction(pSite->venueId)->begun + hosted.WorkSteps());
	hosted.Step();
	CHECK(hosted.Construction(pSite->venueId)->phase == PortPhase::Built);
	CHECK(hosted.Stations(pSite->venueId) == 1);
}
