#include "TestHelpers.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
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
#include <manifest/policy/Policy.h>
#include <manifest/procurement/Procurement.h>
#include <manifest/query/Query.h>
#include <manifest/travel/Travel.h>
#include <manifest/world/Haulage.h>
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

		// Jorvik's handling of the half delivered, each good's on its own (L49), is spent.
		const Manifest::Content::ContentSet &content = hosted.services.fleet.Content();
		std::int64_t handled = 0;
		for (const Manifest::Content::ItemTotes &input : hosted.Tuning().inputs)
			handled += World::ChargeOf(
			    World::BaseWorth(content, input.itemId, input.totes / 2),
			    content.tuning.haulage.handlingBps);
		CHECK(hosted.Balance("Company1") == kWealth - hosted.Charge() - handled);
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


TEST_CASE(
    "A port whose builder's account is deleted is built still, run by the organisation it started with")
{
	Hosted hosted;
	hosted.StartWorking(kNorth);
	REQUIRE(
	    hosted.Run(
	        kHost, Manifest::Policy::kRetire, Manifest::Policy::kVersion,
	        Manifest::Policy::Retire{"Ada"}) == Result::Succeeded);
	const std::uint64_t built = hosted.Construction(kNorth)->begun + hosted.WorkSteps();
	Hosted loaded;
	loaded.world.Load(hosted.world.Save());
	for (Hosted *pEach : {&hosted, &loaded})
	{
		pEach->PassTo(built + 1);
		CHECK(pEach->Construction(kNorth)->phase == PortPhase::Built);
		CHECK(pEach->Stations(kNorth) == 1);
		const std::string &operatorId =
		    pEach->world.Registry()
		        .get<World::Broker>(pEach->Find(Kind::Broker, std::string{kNorth}))
		        .operatorId;
		CHECK(
		    pEach->world.Registry()
		        .get<World::Organisation>(pEach->Find(Kind::Organisation, operatorId))
		        .displayName == "Ada Co");
	}
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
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
	construction.operatorId = "OrganisationGlaukosEastCouncil";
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

	// One site a region of the added systems, its market as authored: it makes, wants and holds
	// nothing.
	std::size_t sites = 0;
	for (const Manifest::Content::VenueDefinition &venue : scenario.venues)
		if (!venue.site.empty())
		{
			++sites;
			CHECK(
			    std::ranges::all_of(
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
		const std::string &dockedAt = hosted.world.Registry()
		                                  .get<World::Ship>(hosted.Find(Kind::Ship, Hosted::ShipOf(at)))
		                                  .dockedAt;
		const auto here =
		    std::ranges::find(scenario.venues, dockedAt, &Manifest::Content::VenueDefinition::venueId);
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
	const std::string site = pSite->venueId;
	hosted.StartWorking(site, player, at);
	hosted.PassTo(hosted.Construction(site)->begun + hosted.WorkSteps());
	hosted.Step();
	CHECK(hosted.Construction(site)->phase == PortPhase::Built);
	CHECK(hosted.Stations(site) == 1);

	// Fixture bootstrap: the player's ship docked at the port. Others still join.
	hosted.world.Registry().get<World::Ship>(hosted.Find(Kind::Ship, Hosted::ShipOf(at))).dockedAt =
	    site;
	hosted.Provision("Late");
}


namespace
{
namespace Procurement = Manifest::Procurement;
constexpr std::string_view kPublicPort = "ProjectPublicPort";
constexpr std::string_view kNorthRegion = "RegionGlaukosNorth";

// A day's fees at the port, as a ship docked there would pay them: fixture bootstrap.
constexpr std::int64_t kTakings = 10'001;


// Steps once: the activities the step raised.
std::vector<World::Activity> Stepped(Hosted &hosted)
{
	hosted.world.Step();
	std::vector<World::Activity> raised;
	for (const auto &each : hosted.world.Events().Take())
		if (const auto *pActivity = each.event.try_cast<const World::Activity>())
			raised.push_back(*pActivity);
	return raised;
}


// The credits of the step's one activity of the kind, which must be there.
std::int64_t CreditsOf(const std::vector<World::Activity> &raised, std::string_view what)
{
	const auto found = std::ranges::find(raised, what, &World::Activity::what);
	REQUIRE_MESSAGE(found != raised.end(), what);
	return found->credits;
}


World::Project &PublicProject(Hosted &hosted, std::string_view regionId = kNorthRegion)
{
	return hosted.world.Registry().get<World::Project>(
	    hosted.Find(Kind::Project, World::ProjectId(regionId, kPublicPort)));
}


World::Operation *Operation(Hosted &hosted, std::string_view venueId = kNorth)
{
	return hosted.world.Registry().try_get<World::Operation>(hosted.Market(venueId));
}


std::vector<World::Fitting> Upgrades(Hosted &hosted, std::string_view venueId)
{
	const auto *pUpgrades = hosted.world.Registry().try_get<World::Systems>(hosted.Market(venueId));
	return pUpgrades ? pUpgrades->fitted : std::vector<World::Fitting>{};
}


Result Upgrade(
    Hosted &hosted, const Actor &actor, std::string_view venueId, const std::string &offerId,
    std::uint32_t tier = 1)
{
	return hosted.Run(
	    actor, Company::kUpgradeStation, Company::UpgradeStation{std::string{venueId}, offerId, tier});
}


// Fixture bootstrap: the company holds, at the venue, a tier's goods of the station's offer and nothing
// else anywhere.
void Stocked(
    Hosted &hosted, const std::string &companyId, std::string_view venueId, std::string_view offerId)
{
	const auto &offers = hosted.services.fleet.Content().offers;
	const auto offer = std::ranges::find(offers, offerId, &Manifest::Content::OfferDefinition::offerId);
	REQUIRE(offer != offers.end());
	std::vector<World::Holding> &holdings =
	    hosted.world.Registry().get<World::Stock>(hosted.Find(Kind::Company, companyId)).holdings;
	holdings.clear();
	for (const Manifest::Content::ItemTotes &good : offer->goods)
		holdings.push_back({std::string{venueId}, good.itemId, good.totes, 0});
	std::ranges::sort(holdings, {}, World::KeyOf);
}


std::int64_t &Funds(Hosted &hosted, Kind kind, std::string_view id)
{
	return hosted.world.Registry().get<World::Account>(hosted.Find(kind, std::string{id})).balance;
}


std::int64_t &Treasury(Hosted &hosted)
{
	return Funds(hosted, Kind::PublicAccount, kNorthRegion);
}


std::int64_t &Till(Hosted &hosted)
{
	return Funds(hosted, Kind::VenueAccount, kNorth);
}


const std::string &OperatorOf(Hosted &hosted, std::string_view venueId = kNorth)
{
	return hosted.world.Registry()
	    .get<World::Broker>(hosted.Find(Kind::Broker, std::string{venueId}))
	    .operatorId;
}


// Steps, fast-forwarding where the world is quiet, until the condition holds, within the days given.
template <typename Condition> void RunUntil(Hosted &hosted, Condition condition, std::uint64_t days)
{
	const std::uint64_t until = hosted.world.Clock().Step() + days * hosted.DaySteps();
	while (!condition())
	{
		REQUIRE(hosted.world.Clock().Step() < until);
		if (hosted.world.FastForward(until) == 0)
			hosted.Step();
	}
}


// Ada founds Glaukos North and queues its public port there.
void QueuePublic(Hosted &hosted)
{
	REQUIRE(
	    hosted.Run(
	        kAda, Company::kFound,
	        Company::Found{std::string{kNorthRegion}, "Company1", "North Republic"}) ==
	    Result::Succeeded);
	REQUIRE(
	    hosted.Run(
	        kAda, Procurement::kQueue, Procurement::kVersion,
	        Procurement::Queue{std::string{kNorthRegion}, std::string{kPublicPort}}) ==
	    Result::Succeeded);
}


// Fixture bootstrap: the queued port holding its goods at Jorvik, so it is worked and built.
void BuildPublic(Hosted &hosted)
{
	QueuePublic(hosted);
	World::Stock &stock = hosted.world.Registry().get<World::Stock>(
	    hosted.Find(Kind::Project, World::ProjectId(kNorthRegion, kPublicPort)));
	stock.holdings.clear();
	for (const Manifest::Content::ItemTotes &input : hosted.Tuning().inputs)
		stock.holdings.push_back({std::string{kJorvik}, input.itemId, input.totes, 0});
	std::ranges::sort(stock.holdings, {}, World::KeyOf);

	// No wage tax, so the treasury moves only with the port.
	hosted.world.Registry()
	    .get<World::Region>(hosted.Find(Kind::Region, std::string{kNorthRegion}))
	    .wageTaxBps = 0;
	RunUntil(hosted, [&] { return Operation(hosted) != nullptr; }, hosted.Tuning().workDays + 1);
}


// Built, until its operation's tender is open.
void Tendered(Hosted &hosted)
{
	BuildPublic(hosted);
	RunUntil(hosted, [&] { return Operation(hosted)->bidClose != 0; }, 1);
}


Result BidFor(Hosted &hosted, const Actor &actor, const std::string &companyId, std::int64_t shareBps)
{
	return hosted.Run(
	    actor, Company::kBidOperation, Company::BidOperation{std::string{kNorth}, companyId, shareBps});
}


// Tendered and awarded to Bea's company at the share; the step it was awarded at.
std::uint64_t Awarded(Hosted &hosted, std::int64_t shareBps)
{
	Tendered(hosted);
	REQUIRE(BidFor(hosted, kBea, "Company2", shareBps) == Result::Succeeded);
	hosted.PassTo(Operation(hosted)->bidClose);
	hosted.Step();
	REQUIRE(Operation(hosted)->companyId == "Company2");
	return Operation(hosted)->awarded;
}


// The company wins every tender for the region's public port at its budget and delivers its goods from
// its ship, bootstrapped aboard, docked where they are tendered, until the port is worked: what its
// contracts were paid in all.
std::int64_t SupplyByTender(
    Hosted &hosted, const Actor &actor, const std::string &companyId, const std::string &shipId,
    std::string_view regionId)
{
	entt::registry &registry = hosted.world.Registry();
	const std::string &dockedAt = registry.get<World::Ship>(hosted.Find(Kind::Ship, shipId)).dockedAt;
	const auto ours = [&](const World::Tender &tender)
	{
		return tender.state == World::TenderState::Open && tender.projectId == kPublicPort &&
		       tender.regionId == regionId;
	};
	std::int64_t paid = 0;
	while (PublicProject(hosted, regionId).phase == World::ProjectPhase::Tendering)
	{
		std::vector<std::pair<std::string, std::int64_t>> open;
		std::uint64_t close = 0;
		for (const auto [entity, identity, tender] :
		     registry.view<const World::Identity, const World::Tender>().each())
			if (ours(tender))
			{
				CHECK(tender.venueId == dockedAt);
				open.emplace_back(identity.id, tender.budget);
				close = std::max(close, tender.bidClose);
			}
		if (open.empty())
		{
			// The next lots called for, or the last ones brought down to the port and its work begun
			// (L128).
			RunUntil(
			    hosted,
			    [&]
			    {
				    if (PublicProject(hosted, regionId).phase != World::ProjectPhase::Tendering)
					    return true;
				    for (const auto [entity, tender] : registry.view<const World::Tender>().each())
					    if (ours(tender))
						    return true;
				    return false;
			    },
			    1);
			continue;
		}
		std::ranges::sort(open);
		for (const auto &[id, budget] : open)
			REQUIRE(
			    hosted.Run(
			        actor, Procurement::kBid, Procurement::kVersion,
			        Procurement::Bid{id, companyId, budget, 0, 0}) == Result::Succeeded);
		hosted.PassTo(close);
		hosted.Step();
		for (const auto &[id, budget] : open)
		{
			const auto tender = [&]() -> const World::Tender &
			{ return registry.get<const World::Tender>(hosted.Find(Kind::Tender, id)); };
			REQUIRE(tender().state == World::TenderState::Awarded);
			REQUIRE(tender().companyId == companyId);
			registry.get<World::Cargo>(hosted.Find(Kind::Ship, shipId)).lots = {
			    {tender().itemId, tender().totes}};
			REQUIRE(
			    hosted.Run(
			        actor, Procurement::kDeliver, Procurement::kVersion,
			        Procurement::Deliver{id, shipId}) == Result::Succeeded);
			CHECK(tender().state == World::TenderState::Fulfilled);
			paid += tender().price;
		}
	}
	return paid;
}


// The stargates world's first player to start where a port site's region is served: their index and
// that site, which dangles once the map grows (L12).
std::pair<std::size_t, const Manifest::Content::VenueDefinition *> SitedPlayer(Hosted &hosted)
{
	const Manifest::Content::ScenarioDefinition &scenario =
	    hosted.services.fleet.Content().scenarios.at("stargates");
	constexpr std::size_t kGuild = 60;
	for (std::size_t at = 0; at < kGuild; ++at)
	{
		hosted.Provision("Player" + std::to_string(at));
		const std::string &dockedAt = hosted.world.Registry()
		                                  .get<World::Ship>(hosted.Find(Kind::Ship, Hosted::ShipOf(at)))
		                                  .dockedAt;
		const auto here =
		    std::ranges::find(scenario.venues, dockedAt, &Manifest::Content::VenueDefinition::venueId);
		REQUIRE(here != scenario.venues.end());
		for (const Manifest::Content::VenueDefinition &venue : scenario.venues)
			if (!venue.site.empty() &&
			    std::ranges::find(
			        here->regions, venue.site, &Manifest::Content::RegionSelection::regionId) !=
			        here->regions.end())
				return {at, &venue};
	}
	FAIL("no player starts where a site's region is served");
	return {0, nullptr};
}
} // namespace


TEST_CASE("A region's public port is supplied by tender, built with public money and is the region's")
{
	// In the stargates world, whose venues price the port's goods; bought by a player who governs it.
	Hosted hosted{{}, "stargates"};
	const auto [at, pSite] = SitedPlayer(hosted);
	const Actor player{ActorKind::Principal, "Player" + std::to_string(at)};
	const std::string companyId = Hosted::CompanyOf(at);
	const std::string regionId = pSite->site;
	const std::string venueId = pSite->venueId;
	const Procurement::Queue queue{regionId, std::string{kPublicPort}};
	CHECK(
	    hosted.Run(player, Procurement::kQueue, Procurement::kVersion, queue) == Result::NotAuthorised);
	const std::optional<std::int64_t> price = World::RegionPrice(
	    hosted.world.Registry(), hosted.services.identities, hosted.Find(Kind::Region, regionId), 0);
	REQUIRE(price);
	REQUIRE(
	    hosted.Run(player, Company::kBuy, Company::Buy{regionId, companyId, *price}) ==
	    Result::Succeeded);

	// Fixture bootstrap: nothing under way there, so the port is its head once queued.
	for (const auto [entity, project] : hosted.world.Registry().view<World::Project>().each())
		if (project.regionId == regionId)
			project.phase = World::ProjectPhase::Cancelled;

	// Only the region's governor queues it, on its own site, which no company may then start.
	REQUIRE(hosted.Run(player, Procurement::kQueue, Procurement::kVersion, queue) == Result::Succeeded);
	CHECK(hosted.Start(player, venueId, companyId) == Result::SiteTaken);
	CHECK(
	    hosted.Run(player, Procurement::kQueue, Procurement::kVersion, queue) == Result::AlreadyQueued);

	// Its goods tendered from the treasury under the governor's policy, as a rank's are, and delivered
	// by the company that wins them: the governor's own here, bidding like anyone else.
	std::int64_t &treasury = Funds(hosted, Kind::PublicAccount, regionId);
	treasury = 100'000'000;
	REQUIRE(
	    hosted.Run(
	        player, Procurement::kSetDevelopment, Procurement::kVersion,
	        Procurement::SetDevelopment{regionId, true, treasury}) == Result::Succeeded);
	const std::int64_t paid = SupplyByTender(hosted, player, companyId, Hosted::ShipOf(at), regionId);
	MESSAGE("the public port's goods were tendered for ", paid, " credits");
	CHECK(paid > 0);
	CHECK(PublicProject(hosted, regionId).phase == World::ProjectPhase::Working);
	CHECK(Operation(hosted, venueId) == nullptr);

	// Worked its days, it is built once: the region's, its government running it on open terms.
	RunUntil(
	    hosted, [&] { return Operation(hosted, venueId) != nullptr; }, hosted.Tuning().workDays + 1);
	CHECK(PublicProject(hosted, regionId).phase == World::ProjectPhase::Done);
	CHECK(Operation(hosted, venueId)->companyId.empty());
	CHECK(hosted.Construction(venueId) == nullptr);
	CHECK(hosted.Stations(venueId) == 1);
	CHECK(
	    OperatorOf(hosted, venueId) ==
	    hosted.world.Registry().get<World::Region>(hosted.Find(Kind::Region, regionId)).governorId);
	CHECK(hosted.Start(player, venueId, companyId) == Result::SiteTaken);
	CHECK(
	    hosted.Run(player, Procurement::kQueue, Procurement::kVersion, queue) == Result::AlreadyQueued);
	hosted.PassTo(hosted.world.Clock().Step() + hosted.WorkSteps());
	CHECK(hosted.Stations(venueId) == 1);
}


TEST_CASE("A public port is queued only on its region's open site")
{
	Hosted hosted;
	REQUIRE(
	    hosted.Run(
	        kBea, Company::kFound,
	        Company::Found{"RegionGlaukosSouth", "Company2", "South Republic"}) == Result::Succeeded);
	REQUIRE(hosted.Start(kBea, kSouth, "Company2") == Result::Succeeded);
	CHECK(
	    hosted.Run(
	        kBea, Procurement::kQueue, Procurement::kVersion,
	        Procurement::Queue{"RegionGlaukosSouth", std::string{kPublicPort}}) == Result::SiteTaken);
	const std::string lowlands = "RegionCassiopeaLowlands";
	const std::optional<std::int64_t> price = World::RegionPrice(
	    hosted.world.Registry(), hosted.services.identities, hosted.Find(Kind::Region, lowlands), 0);
	REQUIRE(price);
	REQUIRE(
	    hosted.Run(kAda, Company::kBuy, Company::Buy{lowlands, "Company1", *price}) ==
	    Result::Succeeded);
	CHECK(
	    hosted.Run(
	        kAda, Procurement::kQueue, Procurement::kVersion,
	        Procurement::Queue{"RegionCassiopeaLowlands", std::string{kPublicPort}}) ==
	    Result::UnknownTarget);
}


TEST_CASE("A public port's operation goes to the highest share whose company can lock the security")
{
	Hosted hosted{{"Ada", "Bea", "Cy"}};
	const Actor cy{ActorKind::Principal, "Cy"};
	const std::int64_t security = hosted.Tuning().operation.security;

	// Built, it takes no bids until its tender opens as the day ends.
	BuildPublic(hosted);
	CHECK(BidFor(hosted, kBea, "Company2", 5000) == Result::Closed);
	RunUntil(hosted, [&] { return Operation(hosted)->bidClose != 0; }, 1);
	const std::uint64_t close = Operation(hosted)->bidClose;
	CHECK(
	    close ==
	    hosted.world.Clock().Step() - 1 + hosted.DaySteps() * hosted.Tuning().operation.bidDays);

	// Refused, writing nothing.
	CHECK(
	    hosted.Run(
	        kBea, Company::kBidOperation, Company::BidOperation{std::string{kJorvik}, "Company2", 1}) ==
	    Result::UnknownTarget);
	CHECK(BidFor(hosted, kAda, "Company2", 5000) == Result::NotAuthorised);
	CHECK(BidFor(hosted, kBea, "Company2", 0) == Result::InvalidPrice);
	CHECK(BidFor(hosted, kBea, "Company2", 10'001) == Result::InvalidPrice);
	CHECK(Operation(hosted)->bids.empty());

	// Cy's 6,000 first, then Ada's and Bea's 5,000, Bea's replaced to its tie.
	REQUIRE(BidFor(hosted, cy, "Company3", 6000) == Result::Succeeded);
	REQUIRE(BidFor(hosted, kAda, "Company1", 5000) == Result::Succeeded);
	REQUIRE(BidFor(hosted, kBea, "Company2", 4000) == Result::Succeeded);
	REQUIRE(BidFor(hosted, kBea, "Company2", 5000) == Result::Succeeded);
	CHECK(Operation(hosted)->bids.size() == 3);

	SUBCASE("The highest share wins and locks its security; its Corporation runs the port")
	{
		hosted.PassTo(close);
		const auto bid = hosted.services.requests.Submit(
		    hosted.world, kBea, Company::kBidOperation, Company::kVersion,
		    Company::BidOperation{std::string{kNorth}, "Company2", 9000});
		const std::vector<World::Activity> raised = Stepped(hosted);
		CHECK(hosted.services.requests.Outcome(kBea, bid.sequence)->result == Result::Closed);
		CHECK(CreditsOf(raised, "operation-awarded") == -security);
		const World::Operation &operation = *Operation(hosted);
		CHECK(operation.companyId == "Company3");
		CHECK(operation.shareBps == 6000);
		CHECK(operation.security == security);
		CHECK(operation.bids.empty());
		CHECK(operation.bidClose == 0);
		CHECK(
		    operation.termEnd - operation.awarded ==
		    hosted.DaySteps() * hosted.Tuning().operation.termDays);
		CHECK(
		    hosted.world.Registry()
		        .get<World::Organisation>(hosted.Find(Kind::Organisation, OperatorOf(hosted)))
		        .principalId == "Cy");

		// It sets a premium, but denies no one: the port is public.
		CHECK(
		    hosted.Run(
		        cy, Travel::kSetTerms, Travel::kBookingVersion,
		        Travel::SetTerms{std::string{kNorth}, 2000, {"Company1"}}) == Result::NotAuthorised);
		CHECK(
		    hosted.Run(
		        cy, Travel::kSetTerms, Travel::kBookingVersion,
		        Travel::SetTerms{std::string{kNorth}, 2000, {}}) == Result::Succeeded);
	}
	SUBCASE("One that cannot fund it is passed over; of equal shares the earlier accepted wins")
	{
		hosted.Balance("Company3") = security - 1;
		hosted.PassTo(close);
		hosted.Step();
		CHECK(Operation(hosted)->companyId == "Company1");
		CHECK(Operation(hosted)->shareBps == 5000);
	}
	SUBCASE("With none fundable it is tendered again")
	{
		for (const char *companyId : {"Company1", "Company2", "Company3"})
			hosted.Balance(companyId) = 0;
		hosted.PassTo(close);
		hosted.Step();
		CHECK(Operation(hosted)->companyId.empty());
		CHECK(Operation(hosted)->bids.empty());
		CHECK(
		    Operation(hosted)->bidClose ==
		    close + hosted.DaySteps() * hosted.Tuning().operation.bidDays);
	}
}


TEST_CASE("A bidder whose account is deleted before the close is awarded the operation still")
{
	Hosted hosted;
	Tendered(hosted);
	REQUIRE(BidFor(hosted, kBea, "Company2", 5000) == Result::Succeeded);
	REQUIRE(
	    hosted.Run(
	        kHost, Manifest::Policy::kRetire, Manifest::Policy::kVersion,
	        Manifest::Policy::Retire{"Bea"}) == Result::Succeeded);
	hosted.PassTo(Operation(hosted)->bidClose);
	CHECK(
	    CreditsOf(Stepped(hosted), "operation-awarded") ==
	    -std::int64_t{hosted.Tuning().operation.security});
	CHECK(Operation(hosted)->companyId == "Company2");
	CHECK(
	    hosted.world.Registry()
	        .get<World::Organisation>(hosted.Find(Kind::Organisation, OperatorOf(hosted)))
	        .displayName == "Bea Co");
}


TEST_CASE("A region sold while its government runs its public port takes the port's operation with it")
{
	Hosted hosted;
	BuildPublic(hosted);
	REQUIRE(
	    hosted.Run(
	        kHost, Manifest::Policy::kRetire, Manifest::Policy::kVersion,
	        Manifest::Policy::Retire{"Ada"}) == Result::Succeeded);
	REQUIRE(
	    hosted.Run(
	        kBea, Company::kBuy,
	        Company::Buy{
	            std::string{kNorthRegion}, "Company2", std::numeric_limits<std::int64_t>::max()}) ==
	    Result::Succeeded);
	const std::string &governorId =
	    hosted.world.Registry()
	        .get<World::Region>(hosted.Find(Kind::Region, std::string{kNorthRegion}))
	        .governorId;
	CHECK(OperatorOf(hosted) == governorId);

	// One a company runs for its term stays that company's until it ends.
	RunUntil(hosted, [&] { return Operation(hosted)->bidClose != 0; }, 1);
	REQUIRE(BidFor(hosted, kBea, "Company2", 5000) == Result::Succeeded);
	hosted.PassTo(Operation(hosted)->bidClose);
	hosted.Step();
	CHECK(OperatorOf(hosted) != governorId);
}


TEST_CASE(
    "A booking a public port breaches as the day ends is refunded its docking fee before its takings")
{
	constexpr std::int64_t kDocking = 500;
	constexpr std::int64_t kHeld = 240;
	Hosted hosted;
	BuildPublic(hosted);
	hosted.PassTo(World::LastStepOf(hosted.world.Clock().Step(), hosted.DaySteps()));

	// Fixture bootstrap: Bea's ship docked there in the day's last hour, its booking's docking fee in
	// the till and no life support connected, as at a port whose connections are all taken.
	entt::registry &registry = hosted.world.Registry();
	const entt::entity ship = hosted.Find(Kind::Ship, "Ship2");
	registry.get<World::Ship>(ship).dockedAt = kNorth;
	registry.remove<World::LifeSupport>(ship);
	World::Booking booking;
	booking.venueId = kNorth;
	booking.companyId = "Company2";
	booking.state = World::BookingState::Visit;
	booking.lifeSupport = true;
	booking.hours = 24;
	booking.docked = true;
	booking.docking = kDocking;
	booking.perHour = kHeld / 24;
	booking.cap = kDocking + kHeld;
	booking.taken = kDocking;
	registry.emplace<World::Booking>(ship, booking);
	Till(hosted) = kDocking + kTakings;
	const std::int64_t treasury = Treasury(hosted);
	const std::int64_t beas = hosted.Balance("Company2");
	const World::ClassFees *pFees = World::Find(
	    registry.get<World::Fees>(hosted.Market(kNorth)),
	    Manifest::Content::FeeClass(
	        hosted.services.fleet.Content(), registry.get<World::Ship>(ship).hullId));
	REQUIRE(pFees != nullptr);
	hosted.Step();
	CHECK(registry.get<World::Booking>(ship).outcome == World::BookingOutcome::Breached);
	CHECK(registry.get<World::Booking>(ship).taken == 0);
	CHECK(hosted.Balance("Company2") == beas + kDocking + kHeld - pFees->berthPerHour);
	CHECK(Till(hosted) == pFees->berthPerHour);
	CHECK(Treasury(hosted) == treasury + kTakings);
}


TEST_CASE("A private port's takings are its company's as each day ends, passed over or stepped alike")
{
	constexpr std::int64_t kDocking = 500;
	Hosted hosted;
	hosted.StartWorking(kWest);

	// Bought by Bea during the build: the port, and so its takings, stay Ada's company's.
	REQUIRE(
	    hosted.Run(
	        kBea, Company::kBuy,
	        Company::Buy{"RegionGlaukosWest", "Company2", std::numeric_limits<std::int64_t>::max()}) ==
	    Result::Succeeded);
	RunUntil(
	    hosted, [&] { return hosted.Construction(kWest)->phase == PortPhase::Built; },
	    hosted.Tuning().workDays + 1);
	entt::registry &registry = hosted.world.Registry();
	registry.get<World::Ship>(hosted.Find(Kind::Ship, "Ship1")).dockedAt.clear();
	const std::uint64_t dayEnd = World::LastStepOf(hosted.world.Clock().Step(), hosted.DaySteps());
	constexpr std::uint64_t kBefore = 100;
	hosted.PassTo(dayEnd - kBefore);

	// Fixture bootstrap: the day's fees, among them the docking fee of a booking whose first hour is
	// not charged yet, which a breach would refund.
	const entt::entity ship = hosted.Find(Kind::Ship, "Ship2");
	World::Booking booking;
	booking.venueId = kWest;
	booking.companyId = "Company2";
	booking.state = World::BookingState::Visit;
	booking.lifeSupport = true;
	booking.hours = 24;
	booking.docking = kDocking;
	booking.cap = kDocking;
	booking.taken = kDocking;
	registry.emplace<World::Booking>(ship, booking);
	Funds(hosted, Kind::VenueAccount, kWest) = kDocking + kTakings;
	const std::vector<std::byte> saved = hosted.world.Save();
	const std::int64_t adas = hosted.Balance("Company1");
	hosted.PassTo(dayEnd);
	CHECK(hosted.Balance("Company1") == adas);
	CHECK(CreditsOf(Stepped(hosted), "port-takings") == kTakings);
	CHECK(hosted.Balance("Company1") == adas + kTakings);
	CHECK(Funds(hosted, Kind::VenueAccount, kWest) == kDocking);

	// Loaded, stepped the whole way and passed over: the same world.
	Hosted stepped;
	stepped.world.Load(saved);
	while (stepped.world.Clock().Step() <= dayEnd)
		stepped.Step();
	CHECK(stepped.world.StateHash() == hosted.world.StateHash());

	// Another day with nothing taken pays nothing.
	registry.remove<World::Booking>(ship);
	Funds(hosted, Kind::VenueAccount, kWest) = 0;
	hosted.PassTo(dayEnd + hosted.DaySteps());
	const std::vector<World::Activity> raised = Stepped(hosted);
	CHECK(std::ranges::find(raised, "port-takings", &World::Activity::what) == raised.end());
}


TEST_CASE("A port's owner who governs nothing upgrades its station with goods from its warehouse there")
{
	Hosted hosted;
	hosted.StartWorking(kWest);

	// Bea governs the region, and the port is Ada's company's.
	REQUIRE(
	    hosted.Run(
	        kBea, Company::kBuy,
	        Company::Buy{"RegionGlaukosWest", "Company2", std::numeric_limits<std::int64_t>::max()}) ==
	    Result::Succeeded);
	const Company::UpgradeStation lines{std::string{kWest}, "OfferOutfittingLines", 1};
	CHECK(hosted.Run(kAda, Company::kUpgradeStation, lines) == Result::NotAuthorised);
	RunUntil(
	    hosted, [&] { return hosted.Construction(kWest)->phase == PortPhase::Built; },
	    hosted.Tuning().workDays + 1);
	CHECK(Upgrades(hosted, kWest).empty());

	// Refused, writing nothing.
	CHECK(
	    hosted.Run(
	        kAda, Company::kUpgradeStation,
	        Company::UpgradeStation{"VenueNowhere", "OfferOutfittingLines", 1}) ==
	    Result::UnknownTarget);
	CHECK(Upgrade(hosted, kAda, kWest, "OfferNothing") == Result::UnknownTarget);
	CHECK(Upgrade(hosted, kAda, kWest, "OfferCargoHolds") == Result::UnknownTarget);
	CHECK(Upgrade(hosted, kBea, kWest, "OfferOutfittingLines") == Result::NotAuthorised);
	CHECK(Upgrade(hosted, kAda, kJorvik, "OfferWarehousing") == Result::NotAuthorised);
	CHECK(Upgrade(hosted, kAda, kWest, "OfferOutfittingLines", 0) == Result::InvalidQuantity);
	CHECK(Upgrade(hosted, kAda, kWest, "OfferOutfittingLines", 2) == Result::NotFittable);
	CHECK(Upgrade(hosted, kAda, kWest, "OfferDryDock") == Result::NotFittable);
	CHECK(Upgrade(hosted, kAda, kWest, "OfferOutfittingLines") == Result::InsufficientStock);

	// A tote short of one good, one of it being reserved: all the goods stay.
	Stocked(hosted, "Company1", kWest, "OfferOutfittingLines");
	World::Holding &steel = *std::ranges::find(
	    hosted.world.Registry().get<World::Stock>(hosted.Find(Kind::Company, "Company1")).holdings,
	    "ItemSteel", &World::Holding::itemId);
	const std::uint64_t needed = steel.available;
	steel.available = needed - 1;
	steel.reserved = 1;
	CHECK(Upgrade(hosted, kAda, kWest, "OfferOutfittingLines") == Result::InsufficientStock);
	CHECK(hosted.Held("Company1", kWest, "ItemSteel") == needed - 1);
	CHECK(hosted.Held("Company1", kWest, "ItemMachinery") > 0);
	CHECK(Upgrades(hosted, kWest).empty());

	// Fitted, the goods are used up, what is over staying, and no credits move. Loaded with the request
	// pending, it is fitted once, and the retry is answered from the ledger.
	steel.available = needed + 1;
	steel.reserved = 0;
	const std::int64_t before = hosted.Balance("Company1");
	const auto submitted = hosted.services.requests.Submit(
	    hosted.world, kAda, Company::kUpgradeStation, Company::kVersion, lines);
	const std::vector<std::byte> pending = hosted.world.Save();
	const std::vector<World::Activity> raised = Stepped(hosted);
	CHECK(hosted.services.requests.Outcome(kAda, submitted.sequence)->result == Result::Succeeded);
	CHECK(CreditsOf(raised, "station-fitting") == 0);
	CHECK(Upgrades(hosted, kWest) == std::vector<World::Fitting>{{"SkillYardOutfitting", 1}});
	CHECK(hosted.Held("Company1", kWest, "ItemSteel") == 1);
	CHECK(hosted.Held("Company1", kWest, "ItemMachinery") == 0);
	CHECK(hosted.Balance("Company1") == before);
	Hosted retried;
	retried.world.Load(pending);
	retried.Step();
	CHECK(retried.world.StateHash() == hosted.world.StateHash());
	const Receipt again = retried.services.requests.Admit(
	    retried.world, kAda, submitted.sequence, std::string{Company::kUpgradeStation},
	    Company::kVersion,
	    Jettison::Serialise::BinaryArchive::Write(
	        lines, Jettison::Serialise::FormatVersion{Company::kVersion}));
	CHECK(again.status == Receipt::Status::Completed);
	CHECK(again.result == Result::Succeeded);
	CHECK(Upgrade(hosted, kAda, kWest, "OfferOutfittingLines") == Result::AlreadyFitted);

	// What it opens, each tier at its goods.
	for (const std::uint32_t tier : {1U, 2U, 3U})
	{
		Stocked(hosted, "Company1", kWest, "OfferWarehousing");
		CHECK(Upgrade(hosted, kAda, kWest, "OfferWarehousing", tier) == Result::Succeeded);
	}
	CHECK(Upgrade(hosted, kAda, kWest, "OfferWarehousing", 4) == Result::NotFittable);
	CHECK(
	    Upgrades(hosted, kWest) ==
	    std::vector<World::Fitting>{{"SkillYardOutfitting", 1}, {"SkillYardWarehousing", 3}});

	// Saved, loaded and stepped or passed over a day alike.
	Hosted stepped;
	stepped.world.Load(hosted.world.Save());
	CHECK(Upgrades(stepped, kWest) == Upgrades(hosted, kWest));
	const std::uint64_t until = hosted.world.Clock().Step() + hosted.DaySteps();
	hosted.PassTo(until);
	while (stepped.world.Clock().Step() < until)
		stepped.Step();
	CHECK(stepped.world.StateHash() == hosted.world.StateHash());

	// Every player sees them, and a station that has none is in no view.
	const Manifest::Query::Snapshot seen =
	    Manifest::Query::Observe(hosted.world, hosted.services.identities, kBea);
	const auto view = std::ranges::find(seen.stations, kWest, &Manifest::Query::StationView::venueId);
	REQUIRE(view != seen.stations.end());
	CHECK(view->upgrades == Upgrades(hosted, kWest));
	CHECK(
	    std::ranges::find(seen.stations, kNorth, &Manifest::Query::StationView::venueId) ==
	    seen.stations.end());
}


TEST_CASE(
    "A contractor's upgrades stay with the public port as its operation ends, for who runs it next")
{
	Hosted hosted;
	const std::uint64_t awarded = Awarded(hosted, 5000);
	Stocked(hosted, "Company1", kNorth, "OfferOutfittingLines");
	Stocked(hosted, "Company2", kNorth, "OfferOutfittingLines");

	// During the term the port is its contractor's to upgrade, and not its region's governor's.
	CHECK(Upgrade(hosted, kAda, kNorth, "OfferOutfittingLines") == Result::NotAuthorised);
	REQUIRE(Upgrade(hosted, kBea, kNorth, "OfferOutfittingLines") == Result::Succeeded);
	SUBCASE("In default mid-term")
	{
		const std::uint64_t day = hosted.DaySteps();
		Till(hosted) = kTakings;
		hosted.PassTo(awarded + day);
		hosted.Step();
		hosted.Balance("Company2") = 0;
		hosted.PassTo(awarded + 2 * day);
		hosted.Step();
	}
	SUBCASE("At the end of its term")
	{
		hosted.PassTo(Operation(hosted)->termEnd);
		hosted.Step();
	}
	REQUIRE(Operation(hosted)->companyId.empty());
	CHECK(Upgrades(hosted, kNorth) == std::vector<World::Fitting>{{"SkillYardOutfitting", 1}});

	// The former contractor's goods there are still its own, and buy the port nothing.
	Stocked(hosted, "Company2", kNorth, "OfferRefitDocks");
	Stocked(hosted, "Company1", kNorth, "OfferRefitDocks");
	CHECK(Upgrade(hosted, kBea, kNorth, "OfferRefitDocks") == Result::NotAuthorised);
	CHECK(Upgrade(hosted, kAda, kNorth, "OfferOutfittingLines") == Result::AlreadyFitted);
	CHECK(Upgrade(hosted, kAda, kNorth, "OfferRefitDocks") == Result::Succeeded);
	CHECK(
	    Upgrades(hosted, kNorth) ==
	    std::vector<World::Fitting>{{"SkillYardOutfitting", 1}, {"SkillYardRefitDocks", 1}});
	CHECK(hosted.Held("Company2", kNorth, "ItemSteel") > 0);
}


TEST_CASE("A save whose station has upgrades it may not hold does not load")
{
	Hosted hosted;
	const auto refused = [&](std::vector<World::Fitting> upgrades)
	{
		hosted.world.Registry().emplace_or_replace<World::Systems>(
		    hosted.Market(kJorvik), std::move(upgrades));
		Hosted loaded;
		CHECK_THROWS(loaded.world.Load(hosted.world.Save()));
	};
	refused({{"SkillShipCargoHolds", 1}});
	refused({{"SkillYardNothing", 1}});
	refused({{"SkillYardDrydock", 1}});
	refused({{"SkillYardOutfitting", 9}});
}


TEST_CASE("A public port's operation is in the snapshot, each sealed bid its company's alone")
{
	Hosted hosted{{"Ada", "Bea", "Cy"}};
	const Actor cy{ActorKind::Principal, "Cy"};
	const auto seen = [&](const Actor &actor)
	{ return Manifest::Query::Observe(hosted.world, hosted.services.identities, actor); };
	CHECK(seen(kAda).operations.empty());
	Tendered(hosted);
	const std::uint64_t close = Operation(hosted)->bidClose;
	REQUIRE(BidFor(hosted, kAda, "Company1", 4000) == Result::Succeeded);
	REQUIRE(BidFor(hosted, kBea, "Company2", 5000) == Result::Succeeded);

	// Every player sees that it is tendered and until when, and their own bids, the host every bid.
	const auto bids = [](const Manifest::Query::Snapshot &snapshot)
	{
		REQUIRE(snapshot.operations.size() == 1);
		CHECK(snapshot.operations.front().venueId == kNorth);
		return snapshot.operations.front().operation.bids;
	};
	CHECK(seen(kAda).operations.front().operation.bidClose == close);
	const std::vector<World::OperatingBid> ada = bids(seen(kAda));
	REQUIRE(ada.size() == 1);
	CHECK(ada.front().companyId == "Company1");
	CHECK(ada.front().shareBps == 4000);
	REQUIRE(bids(seen(kBea)).size() == 1);
	CHECK(bids(seen(kBea)).front().shareBps == 5000);
	CHECK(bids(seen(cy)).empty());
	CHECK(bids(seen(kHost)).size() == 2);

	// Awarded, the operator and its share are public and the bids gone.
	hosted.PassTo(close);
	hosted.Step();
	// A copy: the snapshot seen() returns is a temporary.
	const World::Operation run = seen(cy).operations.front().operation;
	CHECK(run.companyId == "Company2");
	CHECK(run.shareBps == 5000);
	CHECK(run.security == hosted.Tuning().operation.security);
	CHECK(run.bids.empty());
}


TEST_CASE("A public port's operator collects its takings and pays the region its share the day after")
{
	Hosted hosted;
	const std::uint64_t awarded = Awarded(hosted, 5000);
	const std::uint64_t day = hosted.DaySteps();

	// The day it is awarded the region took the takings; from then they are the operator's.
	Till(hosted) = kTakings;
	const std::int64_t treasury = Treasury(hosted);
	hosted.PassTo(awarded + day);
	CHECK(CreditsOf(Stepped(hosted), "operation-takings") == kTakings);
	CHECK(Till(hosted) == 0);
	CHECK(Treasury(hosted) == treasury);
	CHECK(Operation(hosted)->due == 5001);

	// Paid as the next day ends, from whatever its account holds.
	hosted.PassTo(awarded + 2 * day);
	CHECK(CreditsOf(Stepped(hosted), "operation-share") == -5001);
	CHECK(Treasury(hosted) == treasury + 5001);
	CHECK(Operation(hosted)->due == 0);
	CHECK(Operation(hosted)->companyId == "Company2");
}


TEST_CASE(
    "An operator that cannot pay its share is in default, and the port is the region's to run again")
{
	Hosted hosted;
	const std::uint64_t awarded = Awarded(hosted, 5000);
	const std::uint64_t day = hosted.DaySteps();
	const World::Operation contract = *Operation(hosted);
	Till(hosted) = kTakings;
	hosted.PassTo(awarded + day);
	hosted.Step();
	REQUIRE(Operation(hosted)->due == 5001);

	// Short a credit of it: the security forfeit for the term left, the rest returned.
	hosted.PassTo(awarded + 2 * day);
	hosted.Balance("Company2") = 5000;
	Till(hosted) = 7;
	const std::int64_t treasury = Treasury(hosted);
	const std::vector<World::Activity> raised = Stepped(hosted);
	const std::uint64_t now = awarded + 2 * day;
	const std::int64_t forfeit = contract.security * static_cast<std::int64_t>(contract.termEnd - now) /
	                             static_cast<std::int64_t>(contract.termEnd - contract.awarded);
	CHECK(forfeit > 0);
	CHECK(Treasury(hosted) == treasury + forfeit + 7);
	CHECK(CreditsOf(raised, "operation-defaulted") == contract.security - forfeit);
	CHECK(std::ranges::find(raised, "operation-share", &World::Activity::what) == raised.end());

	// Run by the region again, its operation tendered once more.
	CHECK(Operation(hosted)->companyId.empty());
	CHECK(Operation(hosted)->due == 0);
	CHECK(Operation(hosted)->bidClose == now + day * hosted.Tuning().operation.bidDays);
	CHECK(
	    OperatorOf(hosted) ==
	    hosted.world.Registry()
	        .get<World::Region>(hosted.Find(Kind::Region, std::string{kNorthRegion}))
	        .governorId);
	Till(hosted) = 11;
	hosted.PassTo(now + day);
	hosted.Step();
	CHECK(Treasury(hosted) == treasury + forfeit + 7 + 11);
}


TEST_CASE("A public port's operation is tendered again at the end of its term, its security returned")
{
	Hosted hosted;
	Awarded(hosted, 2500);
	const World::Operation contract = *Operation(hosted);
	hosted.PassTo(contract.termEnd);
	CHECK(Operation(hosted)->companyId == "Company2");
	CHECK(CreditsOf(Stepped(hosted), "operation-ended") == contract.security);
	CHECK(Operation(hosted)->companyId.empty());
	CHECK(
	    Operation(hosted)->bidClose ==
	    contract.termEnd + hosted.DaySteps() * hosted.Tuning().operation.bidDays);

	// Won again by whoever bids most then.
	REQUIRE(BidFor(hosted, kAda, "Company1", 100) == Result::Succeeded);
	hosted.PassTo(Operation(hosted)->bidClose);
	hosted.Step();
	CHECK(Operation(hosted)->companyId == "Company1");
}


TEST_CASE(
    "A public port saved either side of its award and its default loads as it was, a retry paying once")
{
	Hosted hosted;
	Tendered(hosted);
	const Company::BidOperation bid{std::string{kNorth}, "Company2", 5000};
	const auto submitted = hosted.services.requests.Submit(
	    hosted.world, kBea, Company::kBidOperation, Company::kVersion, bid);
	const std::vector<std::byte> pending = hosted.world.Save();
	hosted.Step();
	REQUIRE(Operation(hosted)->bids.size() == 1);

	// The bid retried is answered from the ledger: one bid.
	Hosted retried;
	retried.world.Load(pending);
	retried.Step();
	CHECK(retried.world.StateHash() == hosted.world.StateHash());
	const Receipt again = retried.services.requests.Admit(
	    retried.world, kBea, submitted.sequence, std::string{Company::kBidOperation}, Company::kVersion,
	    Jettison::Serialise::BinaryArchive::Write(
	        bid, Jettison::Serialise::FormatVersion{Company::kVersion}));
	CHECK(again.status == Receipt::Status::Completed);
	CHECK(again.result == Result::Succeeded);
	retried.Step();
	CHECK(Operation(retried)->bids.size() == 1);

	// Saved the step before its award, and after: the same contract, the security locked once.
	const std::uint64_t close = Operation(hosted)->bidClose;
	hosted.PassTo(close);
	const std::vector<std::byte> before = hosted.world.Save();
	hosted.Step();
	REQUIRE(Operation(hosted)->companyId == "Company2");
	const std::vector<std::byte> after = hosted.world.Save();
	Hosted early;
	early.world.Load(before);
	early.Step();
	CHECK(early.world.StateHash() == hosted.world.StateHash());
	Hosted late;
	late.world.Load(after);
	CHECK(*Operation(late) == *Operation(hosted));
	CHECK(late.Balance("Company2") == hosted.Balance("Company2"));

	// In default: saved the step before and after, the security forfeit once.
	Till(hosted) = kTakings;
	const std::uint64_t day = hosted.DaySteps();
	hosted.PassTo(close + day);
	hosted.Step();
	hosted.Balance("Company2") = 0;
	hosted.PassTo(close + 2 * day);
	const std::vector<std::byte> owing = hosted.world.Save();
	hosted.Step();
	REQUIRE(Operation(hosted)->companyId.empty());
	const std::vector<std::byte> reverted = hosted.world.Save();
	Hosted replayed;
	replayed.world.Load(owing);
	replayed.Step();
	CHECK(replayed.world.StateHash() == hosted.world.StateHash());
	CHECK(replayed.Balance("Company2") == hosted.Balance("Company2"));
	Hosted loaded;
	loaded.world.Load(reverted);
	CHECK(*Operation(loaded) == *Operation(hosted));
	CHECK(Treasury(loaded) == Treasury(hosted));
}


TEST_CASE("A save whose public port breaks its rules does not load")
{
	Hosted hosted;
	Awarded(hosted, 5000);
	World::Operation &operation = *Operation(hosted);
	const World::Operation kept = operation;
	const auto refused = [&]
	{
		Hosted loaded;
		CHECK_THROWS(loaded.world.Load(hosted.world.Save()));
	};
	operation.companyId = "Company9";
	refused();
	operation = kept;
	operation.shareBps = 0;
	refused();
	operation = kept;
	operation.termEnd = operation.awarded;
	refused();
	operation = kept;
	operation.bidClose = operation.awarded;
	refused();
	operation = World::Operation{};
	operation.bids = {{"Company1", OperatorOf(hosted), 100, 0, 0}};
	refused();
	operation.bidClose = 1;
	operation.bids = {
	    {"Company2", OperatorOf(hosted), 100, 0, 0}, {"Company1", OperatorOf(hosted), 100, 0, 0}};
	refused();
	operation.bids = {{"Company1", "Organisation99", 100, 0, 0}};
	refused();
}


TEST_CASE(
    "An AI-run region starts its public port once its site has stood open and its treasury can fund it")
{
	// In the stargates world, whose venues price the port's goods.
	Hosted hosted{{"Ada"}, "stargates"};
	const std::string region = "RegionAriadneBifrost";
	entt::registry &registry = hosted.world.Registry();
	const auto queued = [&]
	{
		return hosted.services.identities.Find(Kind::Project, World::ProjectId(region, kPublicPort)) !=
		       entt::null;
	};

	// Fixture bootstrap: nothing under way there, so its next project is the AI's to choose.
	const auto idle = [&]
	{
		for (const auto [entity, project] : registry.view<World::Project>().each())
			if (project.regionId == region)
				project.phase = World::ProjectPhase::Cancelled;
	};
	const std::uint64_t day = hosted.DaySteps();
	const std::uint64_t from = day * hosted.Tuning().publicAfterDays;

	// Rich from the start, it leaves its site to the companies' race until the window ends.
	Funds(hosted, Kind::PublicAccount, region) = 1'000'000'000;
	hosted.PassTo(from - day);
	CHECK_FALSE(queued());

	// Then a treasury short of the goods' tenders starts nothing; one that holds them starts the port.
	idle();
	Funds(hosted, Kind::PublicAccount, region) = 0;
	hosted.PassTo(from + day);
	CHECK_FALSE(queued());
	idle();
	Funds(hosted, Kind::PublicAccount, region) = 1'000'000'000;
	hosted.PassTo(from + 2 * day);
	REQUIRE(queued());
	CHECK(PublicProject(hosted, region).phase == World::ProjectPhase::Tendering);
	CHECK(hosted.Start(kAda, "VenueBifrostPort", "Company1") == Result::SiteTaken);
}


namespace
{
// What a run of days at a venue took: its fees, by its account's gain, and the ships docked there as
// each day ended, summed over the days.
struct Taken
{
	std::int64_t fees{0};
	std::size_t docked{0};
};


// Runs the days from the day's end given, fast-forwarding where the world is quiet, a public port's
// takings read as each day ends, before they are swept: what the venues took.
std::vector<Taken> RunDays(
    Hosted &hosted, std::uint64_t from, std::uint64_t days, const std::vector<std::string> &venues)
{
	std::vector<Taken> taken(venues.size());
	std::vector<std::int64_t> before;
	before.reserve(venues.size());
	for (const std::string &venueId : venues)
		before.push_back(Funds(hosted, Kind::VenueAccount, venueId));
	for (std::uint64_t day = 1; day <= days; ++day)
	{
		hosted.PassTo(from + day * hosted.DaySteps());
		for (std::size_t at = 0; at < venues.size(); ++at)
		{
			for (const auto [entity, ship] : hosted.world.Registry().view<const World::Ship>().each())
				taken[at].docked += ship.dockedAt == venues[at] ? 1 : 0;
			taken[at].fees += Funds(hosted, Kind::VenueAccount, venues[at]) - before[at];
		}
		hosted.Step();
		for (std::size_t at = 0; at < venues.size(); ++at)
			before[at] = Funds(hosted, Kind::VenueAccount, venues[at]);
	}
	return taken;
}
} // namespace


// Two stargates worlds for some 23 days each, minutes in a Debug build: run by name with --no-skip when
// the pilot's balance is next looked at, not in the suite.
TEST_CASE(
    "Measure: a public port's pilot in the stargates world against the same world without it" *
    doctest::skip())
{
	// Two worlds alike: a player buys a sited region, nothing under way there and its treasury topped
	// up to fund the port's goods; in one the governor queues the public port, in the other nothing.
	constexpr std::int64_t kTreasury = 5'000'000;
	constexpr std::uint64_t kOperatingDays = 10;
	constexpr std::int64_t kShareBps = 2500;
	struct Run
	{
		Hosted hosted{{}, "stargates"};
		std::size_t at{0};
		const Manifest::Content::VenueDefinition *pSite{nullptr};
		Actor player{};
	};
	const auto prepare = [](Run &run)
	{
		std::tie(run.at, run.pSite) = SitedPlayer(run.hosted);
		run.player = {ActorKind::Principal, "Player" + std::to_string(run.at)};
		const std::string &regionId = run.pSite->site;
		const std::optional<std::int64_t> price = World::RegionPrice(
		    run.hosted.world.Registry(), run.hosted.services.identities,
		    run.hosted.Find(Kind::Region, regionId), 0);
		REQUIRE(price);
		REQUIRE(
		    run.hosted.Run(
		        run.player, Company::kBuy, Company::Buy{regionId, Hosted::CompanyOf(run.at), *price}) ==
		    Result::Succeeded);
		for (const auto [entity, project] : run.hosted.world.Registry().view<World::Project>().each())
			if (project.regionId == regionId)
				project.phase = World::ProjectPhase::Cancelled;
		Funds(run.hosted, Kind::PublicAccount, regionId) = kTreasury;

		// The operator to be: a player with no ship trading meanwhile.
		run.hosted.Provision("Operator");
	};
	Run pilot;
	Run plain;
	prepare(pilot);
	prepare(plain);
	REQUIRE(pilot.pSite->venueId == plain.pSite->venueId);
	const std::string regionId = pilot.pSite->site;
	const std::string venueId = pilot.pSite->venueId;
	Hosted &hosted = pilot.hosted;
	const std::string operatorId = Hosted::CompanyOf(pilot.at + 1);
	const Actor operating{ActorKind::Principal, "Operator"};
	const std::uint64_t started = hosted.world.Clock().Step();

	REQUIRE(
	    hosted.Run(
	        pilot.player, Procurement::kQueue, Procurement::kVersion,
	        Procurement::Queue{regionId, std::string{kPublicPort}}) == Result::Succeeded);
	REQUIRE(
	    hosted.Run(
	        pilot.player, Procurement::kSetDevelopment, Procurement::kVersion,
	        Procurement::SetDevelopment{regionId, true, kTreasury}) == Result::Succeeded);
	const std::int64_t paid = SupplyByTender(
	    hosted, pilot.player, Hosted::CompanyOf(pilot.at), Hosted::ShipOf(pilot.at), regionId);
	RunUntil(
	    hosted, [&] { return Operation(hosted, venueId) != nullptr; }, hosted.Tuning().workDays + 1);
	const std::uint64_t built = hosted.world.Clock().Step();
	RunUntil(hosted, [&] { return Operation(hosted, venueId)->bidClose != 0; }, 1);
	REQUIRE(
	    hosted.Run(
	        operating, Company::kBidOperation, Company::BidOperation{venueId, operatorId, kShareBps}) ==
	    Result::Succeeded);
	const std::int64_t operatorBefore = hosted.Balance(operatorId);
	hosted.PassTo(Operation(hosted, venueId)->bidClose + 1);
	REQUIRE(Operation(hosted, venueId)->companyId == operatorId);
	const std::uint64_t awarded = Operation(hosted, venueId)->awarded;

	const std::string firstVenue = [&]
	{
		for (const Manifest::Content::VenueDefinition &venue :
		     hosted.services.fleet.Content().scenarios.at("stargates").venues)
			if (venue.site.empty() &&
			    std::ranges::find(
			        venue.regions, regionId, &Manifest::Content::RegionSelection::regionId) !=
			        venue.regions.end())
				return venue.venueId;
		FAIL("no venue serves the region");
		return venueId;
	}();
	const std::int64_t share0 = Funds(hosted, Kind::PublicAccount, regionId);
	const std::vector<Taken> taken = RunDays(hosted, awarded, kOperatingDays, {venueId, firstVenue});
	plain.hosted.PassTo(awarded + 1);
	const std::vector<Taken> plainTaken = RunDays(plain.hosted, awarded, kOperatingDays, {firstVenue});
	const auto day = static_cast<double>(hosted.DaySteps());
	MESSAGE(
	    regionId, ": goods tendered for ", paid, " credits, built in ",
	    static_cast<double>(built - started) / day, " days, operation awarded ",
	    static_cast<double>(awarded - built) / day, " days later at ", kShareBps, " bps; over ",
	    kOperatingDays, " days the port took ", taken[0].fees, " credits in fees with ",
	    taken[0].docked, " ship-days docked, ", firstVenue, " ", taken[1].fees, " with ",
	    taken[1].docked, " (", plainTaken[0].fees, " with ", plainTaken[0].docked,
	    " without the pilot); the region's treasury ", Funds(hosted, Kind::PublicAccount, regionId),
	    " with the pilot (", share0, " at the award) and ",
	    Funds(plain.hosted, Kind::PublicAccount, regionId), " without; the operator's account ",
	    hosted.Balance(operatorId) - operatorBefore, " since it bid, its security ",
	    Operation(hosted, venueId)->security, " held");
	CHECK(paid > 0);
	CHECK(Operation(hosted, venueId)->companyId == operatorId);
}
