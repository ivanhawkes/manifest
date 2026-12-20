#include "TestHelpers.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <jettison/host/Session.h>
#include <jettison/serialise/Archive.h>
#include <jettison/sim/SimWorld.h>
#include <manifest/space/Cruise.h>

#include <manifest/company/Company.h>
#include <manifest/content/Content.h>
#include <manifest/host/Start.h>
#include <manifest/policy/Policy.h>
#include <manifest/query/Query.h>
#include <manifest/trade/Trade.h>
#include <manifest/types/Pricing.h>
#include <manifest/world/Periods.h>
#include <manifest/world/State.h>
#include <manifest/world/World.h>

using Manifest::Command::Actor;
using Manifest::Command::ActorKind;
using Manifest::Command::Receipt;
using Manifest::Command::Result;
using Manifest::World::ExtractionPhase;
using Manifest::World::Kind;
namespace Company = Manifest::Company;
namespace Content = Manifest::Content;
namespace Query = Manifest::Query;
namespace Space = Manifest::Space;
namespace World = Manifest::World;

namespace
{
const Actor kHost{ActorKind::Administrator, "Host"};
const Actor kAda{ActorKind::Principal, "Ada"};
const Actor kBea{ActorKind::Principal, "Bea"};
constexpr std::string_view kJorvik = "VenueJorvik";
constexpr std::string_view kNorth = "VenueGlaukosNorthPort";
constexpr std::string_view kSouth = "VenueGlaukosSouthPort";

// The governance scenario's frontier region, its tin authored in its ground, and the core's.
const std::string kFrontier = "RegionGlaukosSouth";
const std::string kCore = "RegionCassiopeaLowlands";
const std::string kTin = "ItemTin";

constexpr std::int64_t kWealth = 10'000'000;
constexpr std::uint64_t kHour = 3'600'000;
constexpr std::uint64_t kTerm = 72 * kHour;


// The governance scenario as the host starts it, each player provisioned in order at Jorvik, which
// serves the frontier, so the n-th's company is Company<n> and ship Ship<n>, as rich as kWealth.
struct Hosted
{
	std::unique_ptr<Jettison::Host::Session> session;
	Jettison::Sim::SimWorld &world{session->World()};
	Manifest::Host::Services services{Manifest::Host::HostedServices(*session)};

	// What the world has raised for the activity log, in order.
	std::vector<World::Activity> raised{};


	explicit Hosted(std::vector<std::string> players = {"Ada", "Bea"})
	    : session{Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "governance"})}
	{
		for (std::size_t at = 0; at < players.size(); ++at)
		{
			const std::string &name = players[at];
			REQUIRE(
			    Run(kHost, Company::kProvision,
			        Company::Provision{name, name, name + " Co", "Kestrel"}) == Result::Succeeded);
			world.Registry().get<Space::CruiseDrive>(Find(Kind::Ship, ShipOf(at))).profile.reset();
			Balance(CompanyOf(at)) = kWealth;
		}
	}


	static std::string ShipOf(std::size_t at)
	{
		return "Ship" + std::to_string(at + 1);
	}


	static std::string CompanyOf(std::size_t at)
	{
		return "Company" + std::to_string(at + 1);
	}


	template <typename T>
	Result Run(
	    const Actor &actor, std::string_view command, const T &payload,
	    std::uint32_t version = Company::kVersion)
	{
		const Manifest::Command::Submitted submitted =
		    services.requests.Submit(world, actor, command, version, payload);
		REQUIRE(submitted.receipt.status == Receipt::Status::Queued);
		Step();
		const auto completed = services.requests.Outcome(actor, submitted.sequence);
		REQUIRE(completed);
		return completed->result;
	}


	Result Observe(std::uint64_t milliseconds)
	{
		return Run(kHost, Company::kObserveRunning, Company::ObserveRunning{milliseconds});
	}


	Result Extract(const Actor &actor, const std::string &companyId, std::string_view venueId)
	{
		return Run(
		    actor, Company::kStartExtraction,
		    Company::StartExtraction{kFrontier, companyId, std::string{venueId}});
	}


	Result Equip(const Actor &actor, const std::string &extractionId, const std::string &shipId)
	{
		return Run(
		    actor, Company::kDeliverExtraction, Company::DeliverExtraction{extractionId, shipId});
	}


	void Step()
	{
		world.Step();
		for (const Jettison::Sim::SimEvent &event : world.Events().Take())
			if (const auto *pActivity = event.event.try_cast<const World::Activity>())
				raised.push_back(*pActivity);
	}


	// The credits the company has paid in upkeep, or of what is named, all told.
	std::int64_t Upkeep(std::string_view companyId, std::string_view what = "extraction-upkeep") const
	{
		std::int64_t paid = 0;
		for (const World::Activity &activity : raised)
			paid -= activity.what == what && activity.companyId == companyId ? activity.credits : 0;
		return paid;
	}


	// Passes the steps before the one given, fast-forwarding where the world is quiet.
	void PassTo(std::uint64_t until)
	{
		while (world.Clock().Step() < until)
			if (world.FastForward(until) == 0)
				Step();
	}


	// Through the end of the simulation hour under way, and so its extraction.
	void PassHour()
	{
		PassTo(World::LastStepOf(world.Clock().Step(), Periods().hourSteps) + 1);
	}


	entt::entity Find(Kind kind, const std::string &id) const
	{
		const entt::entity found = services.identities.Find(kind, id);
		REQUIRE_MESSAGE(found != entt::null, id);
		return found;
	}


	std::int64_t &Balance(const std::string &companyId)
	{
		return world.Registry().get<World::Account>(Find(Kind::CompanyAccount, companyId)).balance;
	}


	const Content::ContentSet &Contents() const
	{
		return services.fleet.Content();
	}


	World::Periods Periods() const
	{
		return World::PeriodsOf(world.FixedStep(), Contents().tuning.economy.intervalSeconds);
	}


	World::Concession *Concession(const std::string &regionId = kFrontier)
	{
		return world.Registry().try_get<World::Concession>(Find(Kind::Region, regionId));
	}


	World::Deposits &Deposits(const std::string &regionId = kFrontier)
	{
		return world.Registry().get<World::Deposits>(Find(Kind::Region, regionId));
	}


	World::Extraction &Extraction(const std::string &extractionId)
	{
		return world.Registry().get<World::Extraction>(Find(Kind::Extraction, extractionId));
	}


	World::Colony &Colony(const std::string &colonyId = "Colony1")
	{
		return world.Registry().get<World::Colony>(Find(Kind::Colony, colonyId));
	}


	World::Region &Region(const std::string &regionId = kFrontier)
	{
		return world.Registry().get<World::Region>(Find(Kind::Region, regionId));
	}


	std::int64_t &Funds(Kind kind, const std::string &regionId = kFrontier)
	{
		return world.Registry().get<World::Account>(Find(kind, regionId)).balance;
	}


	Result StartColony(
	    const Actor &actor, const std::string &companyId, const std::string &regionId = kFrontier,
	    const std::string &name = "South Colony")
	{
		return Run(actor, Company::kStartColony, Company::StartColony{regionId, companyId, name});
	}


	Result Supply(const Actor &actor, const std::string &colonyId, const std::string &shipId)
	{
		return Run(actor, Company::kDeliverColony, Company::DeliverColony{colonyId, shipId});
	}


	// The company's colony on the frontier, started and its goods delivered from its ship at Jorvik.
	void Settle(const Actor &actor = kAda, std::size_t at = 0)
	{
		REQUIRE(StartColony(actor, CompanyOf(at)) == Result::Succeeded);
		Load(ShipOf(at), Contents().tuning.colony.inputs);
		REQUIRE(Supply(actor, "Colony1", ShipOf(at)) == Result::Succeeded);
		REQUIRE(Colony().phase == World::ColonyPhase::Founded);
	}


	// Fixture bootstrap: the region's households hold plenty of each need's first item at Jorvik, or
	// none of anything and no funds to buy with.
	void Feed(bool fed, const std::string &regionId = kFrontier)
	{
		constexpr std::uint64_t kPlenty = 1'000;
		std::vector<World::Holding> &holdings =
		    world.Registry().get<World::Stock>(Find(Kind::Household, regionId)).holdings;
		holdings.clear();
		Funds(Kind::HouseholdAccount, regionId) = 0;
		if (!fed)
			return;
		for (const Content::NeedDefinition &need : Contents().tuning.needs)
			holdings.push_back({std::string{kJorvik}, need.items.front().itemId, kPlenty, 0});
		std::ranges::sort(holdings, {}, &World::KeyOf);
	}


	// Through the end of the simulation day under way, and so its colonies' growth.
	void PassDay()
	{
		PassTo(World::LastStepOf(world.Clock().Step(), Periods().daySteps) + 1);
	}


	std::uint64_t Running() const
	{
		const entt::entity clock =
		    services.identities.Find(Kind::Clock, std::string{World::kRunningClockId});
		return clock == entt::null ? 0 : world.Registry().get<World::RunningClock>(clock).milliseconds;
	}


	std::uint64_t Held(const std::string &companyId, std::string_view venueId, std::string_view itemId)
	{
		const World::Holding *pHolding = World::Find(
		    world.Registry().get<World::Stock>(Find(Kind::Company, companyId)).holdings, venueId,
		    itemId);
		return pHolding ? pHolding->available : 0;
	}


	// Fixture bootstrap: the ship's hold holding the goods given.
	void Load(const std::string &shipId, const std::vector<Content::ItemTotes> &goods)
	{
		World::Cargo &cargo = world.Registry().get<World::Cargo>(Find(Kind::Ship, shipId));
		cargo.lots.clear();
		for (const Content::ItemTotes &good : goods)
			cargo.lots.push_back({good.itemId, good.totes});
		std::ranges::sort(cargo.lots, {}, &World::Lot::itemId);
	}


	// The company builds its port on the site, its goods delivered at Jorvik, worked to the end.
	void BuildPort(std::string_view venueId, const Actor &actor = kAda, std::size_t at = 0)
	{
		REQUIRE(
		    Run(actor, Company::kStartPort, Company::StartPort{std::string{venueId}, CompanyOf(at)}) ==
		    Result::Succeeded);
		Load(ShipOf(at), Contents().tuning.ports.inputs);
		REQUIRE(
		    Run(actor, Company::kDeliverPort, Company::DeliverPort{std::string{venueId}, ShipOf(at)}) ==
		    Result::Succeeded);
		const World::Construction &construction =
		    world.Registry().get<World::Construction>(Find(Kind::Market, std::string{venueId}));
		PassTo(construction.begun + Periods().daySteps * Contents().tuning.ports.workDays + 1);
		REQUIRE(construction.phase == World::PortPhase::Built);
	}


	// The company's extraction project, started and its equipment delivered from its ship at Jorvik.
	void StartWorking(
	    const std::string &extractionId, std::string_view venueId, const Actor &actor = kAda,
	    std::size_t at = 0)
	{
		REQUIRE(Extract(actor, CompanyOf(at), venueId) == Result::Succeeded);
		Load(ShipOf(at), Contents().tuning.extraction.inputs);
		REQUIRE(Equip(actor, extractionId, ShipOf(at)) == Result::Succeeded);
		REQUIRE(Extraction(extractionId).phase == ExtractionPhase::Working);
	}
};
} // namespace


TEST_CASE(
    "A frontier port's concession runs its term on the running clock, lapses, and a rival then "
    "exploits the region")
{
	Hosted hosted;

	// Published before anyone builds: the frontier's term and reserves, the core's worked out.
	const Query::Snapshot published = Query::Observe(hosted.world, hosted.services.identities, kBea);
	REQUIRE(published.deposits.size() == 2);
	const Query::DepositsView &core = published.deposits[0];
	CHECK(core.regionId == kCore);
	CHECK_FALSE(core.deposits.frontier);
	CHECK(core.deposits.reserves == std::vector<World::Lot>{{kTin, 0}});
	const Query::DepositsView &frontier = published.deposits[1];
	CHECK(frontier.regionId == kFrontier);
	CHECK(frontier.deposits.frontier);
	CHECK(frontier.deposits.termMilliseconds == kTerm);
	CHECK(frontier.deposits.reserves == std::vector<World::Lot>{{kTin, 480}});
	CHECK(frontier.concession.id.empty());

	// No port, no concession, no exploitation; a reservation alone starts nothing.
	CHECK(hosted.Extract(kBea, "Company2", kJorvik) == Result::Closed);
	CHECK(hosted.Observe(kHour) == Result::Succeeded);
	hosted.BuildPort(kSouth);
	World::Concession &concession = *hosted.Concession();
	CHECK(concession.id == "Concession1");
	CHECK(concession.planetId == "PlanetGlaukos");
	CHECK(concession.companyId == "Company1");
	CHECK(concession.scope == std::vector<std::string>{kTin});
	CHECK(concession.termMilliseconds == kTerm);
	CHECK(concession.grantedAt == kHour);
	CHECK(concession.remainingMilliseconds == kTerm);
	CHECK(concession.revision == 1);

	// Fast stepping alone never spends it.
	hosted.PassTo(hosted.world.Clock().Step() + 10 * hosted.Periods().daySteps);
	CHECK(concession.remainingMilliseconds == kTerm);

	// Exclusive: a rival may not exploit; its company may, its haul to its own port.
	CHECK(hosted.Extract(kBea, "Company2", kJorvik) == Result::NotAuthorised);
	CHECK(hosted.Extract(kBea, "Company1", kSouth) == Result::NotAuthorised);
	CHECK(hosted.Extract(kAda, "Company1", kNorth) == Result::WrongVenue);
	REQUIRE(hosted.Extract(kAda, "Company1", kSouth) == Result::Succeeded);
	CHECK(hosted.Extract(kAda, "Company1", kJorvik) == Result::AlreadyQueued);
	World::Extraction &incumbent = hosted.Extraction("Extraction1");
	CHECK(incumbent.phase == ExtractionPhase::Gathering);
	CHECK(hosted.Equip(kAda, "Extraction1", "Ship1") == Result::InsufficientStock);
	CHECK(hosted.Equip(kBea, "Extraction1", "Ship1") == Result::NotAuthorised);
	hosted.Load("Ship1", hosted.Contents().tuning.extraction.inputs);
	REQUIRE(hosted.Equip(kAda, "Extraction1", "Ship1") == Result::Succeeded);
	CHECK(incumbent.phase == ExtractionPhase::Working);
	CHECK(hosted.Equip(kAda, "Extraction1", "Ship1") == Result::InsufficientStock);

	// Each hour the reserves go to the surface, the surface into transit, and the transit to the
	// port's warehouse.
	hosted.PassHour();
	CHECK(hosted.Deposits().reserves == std::vector<World::Lot>{{kTin, 479}});
	CHECK(incumbent.surface == std::vector<World::Lot>{{kTin, 1}});
	CHECK(incumbent.transit.empty());
	hosted.PassHour();
	CHECK(incumbent.surface == std::vector<World::Lot>{{kTin, 1}});
	CHECK(incumbent.transit == std::vector<World::Lot>{{kTin, 1}});
	CHECK(incumbent.received == 0);
	hosted.PassHour();
	CHECK(incumbent.extracted == 3);
	CHECK(incumbent.received == 1);
	CHECK(hosted.Held("Company1", kSouth, kTin) == 1);

	// The running clock spends the term: an hour left, it is exclusive still.
	CHECK(hosted.Observe(0) == Result::InvalidQuantity);
	REQUIRE(hosted.Observe(kTerm - kHour) == Result::Succeeded);
	CHECK(concession.remainingMilliseconds == kHour);
	CHECK(concession.revision == 2);
	CHECK(hosted.Extract(kBea, "Company2", kJorvik) == Result::NotAuthorised);

	// Spent, it lapses for good: later running time changes nothing of it.
	REQUIRE(hosted.Observe(kHour + 5) == Result::Succeeded);
	CHECK_FALSE(concession.Exclusive());
	CHECK(concession.revision == 3);
	CHECK(hosted.Running() == kTerm + kHour + 5);
	REQUIRE(hosted.Observe(kHour) == Result::Succeeded);
	CHECK(concession.revision == 3);

	// A rival then exploits the region, its haul to the public port: the incumbent's own may refuse it.
	CHECK(hosted.Extract(kBea, "Company2", kSouth) == Result::WrongVenue);
	hosted.StartWorking("Extraction2", kJorvik, kBea, 1);
	const std::uint64_t left = hosted.Deposits().reserves[0].totes;
	hosted.PassHour();
	CHECK(hosted.Deposits().reserves[0].totes == left - 2);
	CHECK(hosted.Extraction("Extraction2").extracted == 1);
	CHECK(incumbent.phase == ExtractionPhase::Working);
	const Query::Snapshot seen = Query::Observe(hosted.world, hosted.services.identities, kBea);
	CHECK(seen.running == hosted.Running());
	REQUIRE(seen.extractions.size() == 2);
	CHECK(seen.extractions[1].extractionId == "Extraction2");
	CHECK(seen.deposits[1].concession == concession);
}


TEST_CASE("A frontier region's site and right follow the plan's diagram, exclusive only once built")
{
	Hosted hosted;

	// Reserved, then open again: no concession either way.
	REQUIRE(
	    hosted.Run(kAda, Company::kStartPort, Company::StartPort{std::string{kSouth}, "Company1"}) ==
	    Result::Succeeded);
	CHECK(hosted.Concession() == nullptr);
	REQUIRE(
	    hosted.Run(kAda, Company::kAbandonPort, Company::AbandonPort{std::string{kSouth}}) ==
	    Result::Succeeded);
	CHECK(hosted.Concession() == nullptr);

	// Reserved by another, built: exclusive to it.
	hosted.BuildPort(kSouth, kBea, 1);
	REQUIRE(hosted.Concession() != nullptr);
	CHECK(hosted.Concession()->companyId == "Company2");
	CHECK(hosted.Extract(kAda, "Company1", kJorvik) == Result::NotAuthorised);

	// Reopened once its term of running time is spent, and never closed again.
	REQUIRE(hosted.Observe(kTerm) == Result::Succeeded);
	CHECK_FALSE(hosted.Concession()->Exclusive());
	CHECK(hosted.Extract(kAda, "Company1", kJorvik) == Result::Succeeded);
	REQUIRE(hosted.Observe(kTerm) == Result::Succeeded);
	CHECK_FALSE(hosted.Concession()->Exclusive());

	// A port on a region with no deposits grants nothing.
	hosted.BuildPort(kNorth);
	CHECK(hosted.Concession("RegionGlaukosNorth") == nullptr);
}


TEST_CASE("The reserves deplete, shared by every project, and an exhausted project costs nothing")
{
	Hosted hosted;
	hosted.BuildPort(kSouth);
	REQUIRE(hosted.Observe(kTerm) == Result::Succeeded);
	hosted.StartWorking("Extraction1", kSouth);
	hosted.StartWorking("Extraction2", kJorvik, kBea, 1);
	hosted.Deposits().reserves[0].totes = 3;

	// Two take an hour, in ID order; the third tote is the first's.
	hosted.PassHour();
	CHECK(hosted.Extraction("Extraction1").extracted == 1);
	CHECK(hosted.Extraction("Extraction2").extracted == 1);
	hosted.PassHour();
	CHECK(hosted.Extraction("Extraction1").extracted == 2);
	CHECK(hosted.Extraction("Extraction2").extracted == 1);
	CHECK(hosted.Deposits().reserves == std::vector<World::Lot>{{kTin, 0}});
	for (int hour = 0; hour < 3; ++hour)
		hosted.PassHour();
	for (const std::string id : {"Extraction1", "Extraction2"})
	{
		const World::Extraction &extraction = hosted.Extraction(id);
		CHECK(extraction.phase == ExtractionPhase::Exhausted);
		CHECK(extraction.received == extraction.extracted);
	}
	CHECK(hosted.Held("Company1", kSouth, kTin) == 2);
	CHECK(hosted.Held("Company2", kJorvik, kTin) == 1);

	// Nothing replenishes them, and an exhausted project pays no upkeep.
	const std::int64_t paid = hosted.Upkeep("Company1");
	hosted.PassTo(hosted.world.Clock().Step() + 2 * hosted.Periods().daySteps);
	CHECK(hosted.Deposits().reserves == std::vector<World::Lot>{{kTin, 0}});
	CHECK(hosted.Upkeep("Company1") == paid);
}


TEST_CASE("A working project pays each day's upkeep ahead, or idles through the day")
{
	Hosted hosted;
	hosted.BuildPort(kSouth);
	hosted.StartWorking("Extraction1", kSouth);
	const World::Extraction &extraction = hosted.Extraction("Extraction1");
	const std::uint64_t daySteps = hosted.Periods().daySteps;
	const std::int64_t upkeep = hosted.Contents().tuning.extraction.upkeep;

	// Paid as the day ends, before the berth fees of Ada's ship at Jorvik.
	hosted.PassTo(World::LastStepOf(hosted.world.Clock().Step(), daySteps));
	hosted.Step();
	CHECK(hosted.Upkeep("Company1") == upkeep);
	CHECK_FALSE(extraction.idle);

	// Unpaid, it takes nothing for the day.
	hosted.PassTo(World::LastStepOf(hosted.world.Clock().Step(), daySteps));
	hosted.Balance("Company1") = upkeep - 1;
	hosted.Step();
	CHECK(extraction.idle);
	CHECK(hosted.Upkeep("Company1") == upkeep);
	const std::uint64_t extracted = extraction.extracted;
	hosted.PassTo(World::LastStepOf(hosted.world.Clock().Step(), daySteps));
	CHECK(extraction.extracted == extracted);

	// Paid again, it works again.
	hosted.Balance("Company1") = kWealth;
	hosted.Step();
	CHECK_FALSE(extraction.idle);
	CHECK(hosted.Upkeep("Company1") == 2 * upkeep);
	hosted.PassHour();
	CHECK(extraction.extracted == extracted + 1);
}


TEST_CASE("Only the host observes running time; a retried observation or delivery counts once")
{
	Hosted hosted;
	const auto refused = hosted.services.requests.Submit(
	    hosted.world, kAda, Company::kObserveRunning, Company::kVersion,
	    Company::ObserveRunning{kTerm});
	CHECK(refused.receipt.result == Result::NotAuthorised);

	const auto encoded = [](const auto &payload)
	{
		return Jettison::Serialise::BinaryArchive::Write(
		    payload, Jettison::Serialise::FormatVersion{Company::kVersion});
	};
	const auto observed = hosted.services.requests.Submit(
	    hosted.world, kHost, Company::kObserveRunning, Company::kVersion,
	    Company::ObserveRunning{kHour});
	hosted.Step();
	const Receipt again = hosted.services.requests.Admit(
	    hosted.world, kHost, observed.sequence, std::string{Company::kObserveRunning},
	    Company::kVersion, encoded(Company::ObserveRunning{kHour}));
	CHECK(again.status == Receipt::Status::Completed);
	hosted.Step();
	CHECK(hosted.Running() == kHour);

	hosted.BuildPort(kSouth);
	REQUIRE(hosted.Extract(kAda, "Company1", kSouth) == Result::Succeeded);
	const std::vector<Content::ItemTotes> &inputs = hosted.Contents().tuning.extraction.inputs;
	hosted.Load("Ship1", inputs);
	const auto delivered = hosted.services.requests.Submit(
	    hosted.world, kAda, Company::kDeliverExtraction, Company::kVersion,
	    Company::DeliverExtraction{"Extraction1", "Ship1"});
	hosted.Step();
	hosted.Load("Ship1", inputs);
	const Receipt retried = hosted.services.requests.Admit(
	    hosted.world, kAda, delivered.sequence, std::string{Company::kDeliverExtraction},
	    Company::kVersion, encoded(Company::DeliverExtraction{"Extraction1", "Ship1"}));
	CHECK(retried.status == Receipt::Status::Completed);
	CHECK(retried.result == Result::Succeeded);
	hosted.Step();
	const World::Cargo &cargo =
	    hosted.world.Registry().get<World::Cargo>(hosted.Find(Kind::Ship, "Ship1"));
	CHECK(cargo.lots.size() == inputs.size());
	CHECK(hosted.Extraction("Extraction1").phase == ExtractionPhase::Working);
}


TEST_CASE("Saves either side of a concession's grant and its expiry load as they were")
{
	Hosted hosted;
	REQUIRE(hosted.Observe(kHour) == Result::Succeeded);
	REQUIRE(
	    hosted.Run(kAda, Company::kStartPort, Company::StartPort{std::string{kSouth}, "Company1"}) ==
	    Result::Succeeded);
	hosted.Load("Ship1", hosted.Contents().tuning.ports.inputs);
	REQUIRE(
	    hosted.Run(kAda, Company::kDeliverPort, Company::DeliverPort{std::string{kSouth}, "Ship1"}) ==
	    Result::Succeeded);
	const std::uint64_t built =
	    hosted.world.Registry()
	        .get<World::Construction>(hosted.Find(Kind::Market, std::string{kSouth}))
	        .begun +
	    hosted.Periods().daySteps * hosted.Contents().tuning.ports.workDays;

	// Either side of its grant.
	hosted.PassTo(built);
	REQUIRE(hosted.Concession() == nullptr);
	const std::vector<std::byte> ungranted = hosted.world.Save();
	hosted.PassTo(built + 1);
	REQUIRE(hosted.Concession() != nullptr);
	const std::vector<std::byte> granted = hosted.world.Save();
	{
		Hosted loaded;
		loaded.world.Load(ungranted);
		loaded.PassTo(built + 1);
		CHECK(loaded.world.StateHash() == hosted.world.StateHash());
		CHECK(*loaded.Concession() == *hosted.Concession());
	}
	{
		Hosted loaded;
		loaded.world.Load(granted);
		CHECK(*loaded.Concession() == *hosted.Concession());
		CHECK(loaded.Running() == kHour);
	}

	// Either side of its expiry.
	hosted.StartWorking("Extraction1", kSouth);
	REQUIRE(hosted.Observe(kTerm - 1) == Result::Succeeded);
	const std::vector<std::byte> exclusive = hosted.world.Save();
	REQUIRE(hosted.Observe(1) == Result::Succeeded);
	REQUIRE_FALSE(hosted.Concession()->Exclusive());
	const std::vector<std::byte> spent = hosted.world.Save();
	{
		Hosted loaded;
		loaded.world.Load(exclusive);
		CHECK(loaded.Concession()->remainingMilliseconds == 1);
		CHECK(loaded.Extract(kBea, "Company2", kJorvik) == Result::NotAuthorised);
		REQUIRE(loaded.Observe(1) == Result::Succeeded);
		CHECK(*loaded.Concession() == *hosted.Concession());
	}
	{
		Hosted loaded;
		loaded.world.Load(spent);
		CHECK(*loaded.Concession() == *hosted.Concession());
		CHECK(loaded.Extraction("Extraction1") == hosted.Extraction("Extraction1"));
		CHECK(loaded.Running() == hosted.Running());
		CHECK(loaded.Extract(kBea, "Company2", kJorvik) == Result::Succeeded);
	}
}


TEST_CASE("A save whose concession, deposits or extraction break their rules does not load")
{
	Hosted hosted;
	hosted.BuildPort(kSouth);
	hosted.StartWorking("Extraction1", kSouth);
	REQUIRE(hosted.Observe(kHour) == Result::Succeeded);
	World::Concession &concession = *hosted.Concession();
	World::Extraction &extraction = hosted.Extraction("Extraction1");
	const World::Concession keptConcession = concession;
	const World::Extraction keptExtraction = extraction;
	const auto refused = [&]
	{
		Hosted loaded;
		CHECK_THROWS(loaded.world.Load(hosted.world.Save()));
	};
	concession.remainingMilliseconds = concession.termMilliseconds + 1;
	refused();
	concession = keptConcession;
	concession.companyId = "Company9";
	refused();
	concession = keptConcession;
	concession.remainingMilliseconds = 0;
	refused();
	concession = keptConcession;
	concession.id = "Elsewhere";
	refused();
	concession = keptConcession;
	hosted.world.Registry().emplace<World::Concession>(hosted.Find(Kind::Region, kCore), concession);
	refused();
	hosted.world.Registry().remove<World::Concession>(hosted.Find(Kind::Region, kCore));
	hosted.Deposits().termMilliseconds = 0;
	refused();
	hosted.Deposits().termMilliseconds = kTerm;
	extraction.received = extraction.extracted + 1;
	refused();
	extraction = keptExtraction;
	extraction.surface = {{kTin, 0}};
	refused();
	extraction = keptExtraction;
	hosted.world.Registry().emplace<World::Stock>(hosted.Find(Kind::Extraction, "Extraction1"));
	refused();
}


TEST_CASE("Measure: a concession's 72 running hours of extraction against its port and project")
{
	Hosted hosted;
	hosted.BuildPort(kSouth);
	hosted.StartWorking("Extraction1", kSouth);

	// The server's pace: a simulated second a real one, observed each hour as the host would.
	const std::uint64_t hourSteps = hosted.Periods().hourSteps;
	while (hosted.Concession()->Exclusive())
	{
		hosted.PassTo(hosted.world.Clock().Step() + hourSteps);
		REQUIRE(hosted.Observe(kHour) == Result::Succeeded);
	}
	const World::Extraction &extraction = hosted.Extraction("Extraction1");
	const std::int64_t upkeep = hosted.Upkeep("Company1");
	const std::int64_t wages = hosted.Upkeep("Company1", "extraction-wages");

	const Content::ContentSet &content = hosted.Contents();
	const auto value = [&](const std::vector<Content::ItemTotes> &goods)
	{
		double credits = 0.0;
		for (const Content::ItemTotes &good : goods)
		{
			const Manifest::Core::ItemNode &item = *Content::FindItem(content, good.itemId);
			credits += static_cast<double>(good.totes) * Content::UnitsPerTote(item) *
			           Manifest::Core::BasePrice(item.basePrice).value().ToDouble();
		}
		return credits;
	};
	const double tin = value({{kTin, extraction.received}});
	const double invested = static_cast<double>(content.tuning.ports.cost) +
	                        value(content.tuning.ports.inputs) +
	                        value(content.tuning.extraction.inputs) + static_cast<double>(upkeep) +
	                        static_cast<double>(wages);
	MESSAGE(
	    "extracted ", extraction.extracted, ", received ", extraction.received, ", worth ", tin,
	    " at base prices; port ", content.tuning.ports.cost, " and its goods ",
	    value(content.tuning.ports.inputs), ", equipment ", value(content.tuning.extraction.inputs),
	    ", upkeep ", upkeep, ", wages ", wages, ": ", invested, " in all, ", tin / invested,
	    " of it back; a colony's goods ", value(content.tuning.colony.inputs), ", robots for all ",
	    value(
	        {{content.tuning.extraction.robotItem,
	          content.tuning.extraction.workers / content.tuning.extraction.workersPerRobot}}));
	CHECK(extraction.extracted == 72);
	CHECK(extraction.received == 70);
	CHECK(tin < invested);
}


TEST_CASE(
    "A colony is founded on the frontier from its goods, its founders arrive, and a puppet government "
    "its company controls governs it with public money of its own")
{
	Hosted hosted;
	const Content::ColonyTuning &tuning = hosted.Contents().tuning.colony;
	const std::int64_t treasury = hosted.Funds(Kind::PublicAccount);

	// An uninhabited frontier (none is authored yet): its people are the colony's alone.
	hosted.Region().population = 0.0;

	// Refused, writing nothing.
	CHECK(hosted.StartColony(kAda, "Company1", "RegionNowhere") == Result::UnknownTarget);
	CHECK(hosted.StartColony(kAda, "Company9") == Result::UnknownTarget);
	CHECK(hosted.StartColony(kBea, "Company1") == Result::NotAuthorised);
	CHECK(hosted.StartColony(kAda, "Company1", kFrontier, "") == Result::MalformedPayload);
	CHECK(hosted.StartColony(kAda, "Company1", kCore) == Result::Closed);
	CHECK(hosted.StartColony(kAda, "Company1", "RegionGlaukosNorth") == Result::Closed);
	CHECK(hosted.services.identities.Find(Kind::Colony, "Colony1") == entt::null);

	// Started: one colony a region.
	REQUIRE(hosted.StartColony(kAda, "Company1") == Result::Succeeded);
	CHECK(hosted.StartColony(kBea, "Company2") == Result::AlreadyQueued);
	CHECK(hosted.Colony().phase == World::ColonyPhase::Gathering);

	// Its goods from Ada's ship alone, in parts; nothing happens until all are in.
	hosted.Load("Ship1", {});
	CHECK(hosted.Supply(kAda, "Colony1", "Ship1") == Result::InsufficientStock);
	CHECK(hosted.Supply(kBea, "Colony1", "Ship1") == Result::NotAuthorised);
	hosted.Load("Ship2", tuning.inputs);
	CHECK(hosted.Supply(kBea, "Colony1", "Ship2") == Result::Closed);
	hosted.Load("Ship1", {tuning.inputs.front()});
	REQUIRE(hosted.Supply(kAda, "Colony1", "Ship1") == Result::Succeeded);
	CHECK(hosted.Colony().phase == World::ColonyPhase::Gathering);
	CHECK(hosted.Region().governorId.empty());
	CHECK(hosted.Region().population == 0.0);
	hosted.Load("Ship1", tuning.inputs);
	REQUIRE(hosted.Supply(kAda, "Colony1", "Ship1") == Result::Succeeded);

	// Founded: its founders arrive, and a polity Ada directs, linked to her company, governs it.
	CHECK(hosted.Colony().phase == World::ColonyPhase::Founded);
	CHECK(hosted.Region().population == tuning.founders);
	CHECK(hosted.Region().governorId == "Organisation1");
	const entt::entity polity = hosted.Find(Kind::Organisation, "Organisation1");
	const entt::registry &registry = hosted.world.Registry();
	CHECK(registry.get<World::Organisation>(polity).displayName == "South Colony");
	CHECK(registry.get<World::Organisation>(polity).principalId == "Ada");
	CHECK(registry.get<World::Puppet>(polity).companyId == "Company1");
	CHECK(registry.get<World::Acquired>(hosted.Find(Kind::Region, kFrontier)).companyId == "Company1");
	CHECK_FALSE(registry.all_of<World::Stock>(hosted.Find(Kind::Colony, "Colony1")));
	CHECK(hosted.Supply(kAda, "Colony1", "Ship1") == Result::Closed);

	// Its treasury is public money, not the company's: neither moved, and the puppet's policies are
	// Ada's to set, through its government, not her company.
	CHECK(hosted.Balance("Company1") == kWealth);
	CHECK(hosted.Funds(Kind::PublicAccount) == treasury);
	const Manifest::Trade::SetBasicIncome income{kFrontier, true, 100};
	CHECK(
	    hosted.Run(kBea, Manifest::Trade::kSetBasicIncome, income, Manifest::Trade::kVersion) ==
	    Result::NotAuthorised);
	CHECK(
	    hosted.Run(kAda, Manifest::Trade::kSetBasicIncome, income, Manifest::Trade::kVersion) ==
	    Result::Succeeded);
	CHECK(hosted.Region().basicIncomeOn);

	// It is no homeworld and not for sale: Ada may found one still, and no one may buy the colony.
	CHECK(World::GovernedBy(registry, hosted.services.identities, "Ada") == 0);
	CHECK_FALSE(
	    World::RegionPrice(
	        registry, hosted.services.identities, hosted.Find(Kind::Region, kFrontier), 0));
	CHECK(
	    hosted.Run(kAda, Company::kFound, Company::Found{"RegionGlaukosNorth", "Company1", "North"}) ==
	    Result::Succeeded);
	CHECK(hosted.Region("RegionGlaukosNorth").governorId == "Organisation2");

	// Every player sees it.
	const Query::Snapshot seen = Query::Observe(hosted.world, hosted.services.identities, kBea);
	REQUIRE(seen.colonies.size() == 1);
	CHECK(seen.colonies[0].colonyId == "Colony1");
	CHECK(seen.colonies[0].colony == hosted.Colony());
}


TEST_CASE(
    "A colony's government is not for sale once its director's account is deleted, as any other's is")
{
	Hosted hosted;
	hosted.Settle();
	REQUIRE(
	    hosted.Run(kAda, Company::kFound, Company::Found{"RegionGlaukosNorth", "Company1", "North"}) ==
	    Result::Succeeded);
	REQUIRE(
	    hosted.Run(
	        kHost, Manifest::Policy::kRetire, Manifest::Policy::Retire{"Ada"},
	        Manifest::Policy::kVersion) == Result::Succeeded);
	const auto price = [&](const std::string &regionId)
	{
		return World::RegionPrice(
		    hosted.world.Registry(), hosted.services.identities, hosted.Find(Kind::Region, regionId),
		    0);
	};
	CHECK(price("RegionGlaukosNorth"));
	CHECK_FALSE(price(std::string{kFrontier}));
	CHECK(
	    hosted.Run(
	        kBea, Company::kBuy,
	        Company::Buy{
	            std::string{kFrontier}, "Company2", std::numeric_limits<std::int64_t>::max()}) ==
	    Result::NotForSale);
}


TEST_CASE("A colony grows only through days its needs were met, and no other region's people change")
{
	Hosted hosted;
	hosted.Region().population = 0.0;
	hosted.Feed(false);
	hosted.Settle();
	const double founders = hosted.Contents().tuning.colony.founders;
	const double growth = hosted.Contents().tuning.colony.growthPerDay;
	const double north = hosted.Region("RegionGlaukosNorth").population;

	// Short of everything: no growth.
	hosted.PassDay();
	CHECK(hosted.Region().population == founders);

	// A day well supplied grows it by the day's share; one short again does not.
	hosted.Feed(true);
	hosted.PassDay();
	CHECK(hosted.Region().population == doctest::Approx(founders * (1.0 + growth)));
	hosted.PassDay();
	CHECK(hosted.Region().population == doctest::Approx(founders * (1.0 + growth) * (1.0 + growth)));
	const double grown = hosted.Region().population;
	hosted.Feed(false);
	hosted.PassDay();
	CHECK(hosted.Region().population == grown);
	CHECK(hosted.Region("RegionGlaukosNorth").population == north);
}


TEST_CASE("A company that gains a region on a planet buys another there only after its cooldown")
{
	Hosted hosted;
	hosted.Settle();
	const std::string east = "RegionGlaukosEast";
	const std::string west = "RegionGlaukosWest";
	const auto buy = [&](const Actor &actor, const std::string &regionId, const std::string &companyId)
	{
		return hosted.Run(
		    actor, Company::kBuy,
		    Company::Buy{regionId, companyId, std::numeric_limits<std::int64_t>::max()});
	};

	// Her colony was gained this step: no other region on Glaukos, but another company may.
	const std::uint64_t gained =
	    hosted.world.Registry().get<World::Acquired>(hosted.Find(Kind::Region, kFrontier)).step;
	CHECK(buy(kAda, east, "Company1") == Result::LimitReached);
	CHECK(hosted.Region(east).governorId == "OrganisationGlaukosEastCouncil");
	CHECK(buy(kBea, west, "Company2") == Result::Succeeded);

	// Refused until its days have passed, then bought as any bidder buys.
	const std::uint64_t cooled =
	    gained + std::uint64_t{hosted.Contents().tuning.company.expansionCooldownDays} *
	                 hosted.Periods().daySteps;
	hosted.PassTo(cooled - 1);
	CHECK(buy(kAda, east, "Company1") == Result::LimitReached);
	CHECK(buy(kAda, east, "Company1") == Result::Succeeded);
	CHECK(hosted.Region(east).governorId != "OrganisationGlaukosEastCouncil");
}


TEST_CASE("Extraction needs labour: its wages are paid with the wage tax withheld, and robots stand in")
{
	// Two worlds alike but for robots, so what labour costs is their difference over one hour's end.
	Hosted staffed;
	Hosted automated;
	const Content::ExtractionTuning &tuning = staffed.Contents().tuning.extraction;
	const std::uint64_t most = tuning.workers / tuning.workersPerRobot;
	const std::uint64_t hourSteps = staffed.Periods().hourSteps;
	for (Hosted *pHosted : {&staffed, &automated})
	{
		pHosted->BuildPort(kSouth);
		pHosted->StartWorking("Extraction1", kSouth);
		pHosted->Region().wageTaxBps = 1'000;
		pHosted->PassHour();
	}
	staffed.Load("Ship1", {});
	for (int tries = 0; tries < 2; ++tries)
		CHECK(staffed.Equip(kAda, "Extraction1", "Ship1") == Result::InsufficientStock);
	automated.Load("Ship1", {{tuning.robotItem, most + 5}});
	REQUIRE(automated.Equip(kAda, "Extraction1", "Ship1") == Result::Succeeded);
	CHECK(automated.Extraction("Extraction1").robots == most);
	CHECK(automated.Equip(kAda, "Extraction1", "Ship1") == Result::Closed);
	REQUIRE(staffed.world.Clock().Step() == automated.world.Clock().Step());

	// The hour's last step: the staffed project pays its workers' wages, a tenth of them the
	// treasury's.
	struct Accounts
	{
		std::int64_t company{0};
		std::int64_t treasury{0};
		std::int64_t households{0};
		std::int64_t wages{0};
		std::uint64_t extracted{0};
	};
	const auto accounts = [](Hosted &hosted)
	{
		return Accounts{
		    hosted.Balance("Company1"), hosted.Funds(Kind::PublicAccount),
		    hosted.Funds(Kind::HouseholdAccount), hosted.Upkeep("Company1", "extraction-wages"),
		    hosted.Extraction("Extraction1").extracted};
	};
	const auto across = [&](Hosted &hosted)
	{
		hosted.PassTo(World::LastStepOf(hosted.world.Clock().Step(), hourSteps));
		const Accounts before = accounts(hosted);
		hosted.Step();
		const Accounts after = accounts(hosted);
		return Accounts{
		    after.company - before.company, after.treasury - before.treasury,
		    after.households - before.households, after.wages - before.wages,
		    after.extracted - before.extracted};
	};
	const Accounts paid = across(staffed);
	const Accounts unpaid = across(automated);
	const std::int64_t wages = static_cast<std::int64_t>(tuning.workers) * tuning.wagePerWorkerHour;
	CHECK(paid.extracted == 1);
	CHECK(unpaid.extracted == 1);
	CHECK(paid.wages == wages);
	CHECK(unpaid.wages == 0);
	CHECK(paid.company - unpaid.company == -wages);
	CHECK(paid.treasury - unpaid.treasury == wages / 10);
	CHECK(paid.households - unpaid.households == wages - wages / 10);

	// The region's minimum wage a fifth over the normal one, a fifth more (D-178).
	staffed.Region().minimumWageBps = 12'000;
	CHECK(across(staffed).wages == wages + wages / 5);
	staffed.Region().minimumWageBps = 10'000;
	REQUIRE(across(automated).wages == 0);

	// With no one there, it takes nothing and pays nothing, and is not exhausted; robots alone work it.
	staffed.Region().population = 0.0;
	automated.Region().population = 0.0;
	const std::uint64_t left = staffed.Deposits().reserves[0].totes;
	const std::uint64_t worked = automated.Extraction("Extraction1").extracted;
	const std::int64_t spent = staffed.Upkeep("Company1", "extraction-wages");
	for (int hour = 0; hour < 3; ++hour)
	{
		staffed.PassHour();
		automated.PassHour();
	}
	CHECK(staffed.Deposits().reserves[0].totes == left);
	CHECK(staffed.Upkeep("Company1", "extraction-wages") == spent);
	CHECK(staffed.Extraction("Extraction1").phase == ExtractionPhase::Working);
	CHECK(automated.Extraction("Extraction1").extracted == worked + 3);

	// Half its labour in robots: half the people it needs, and half the wages.
	staffed.Load("Ship1", {{tuning.robotItem, most / 2}});
	REQUIRE(staffed.Equip(kAda, "Extraction1", "Ship1") == Result::Succeeded);
	staffed.Region().population = static_cast<double>(tuning.workers) / 2.0;
	staffed.PassTo(World::LastStepOf(staffed.world.Clock().Step(), hourSteps));
	staffed.Step();
	CHECK(staffed.Deposits().reserves[0].totes == left - 1);
	CHECK(staffed.Upkeep("Company1", "extraction-wages") == spent + wages / 2);
}


TEST_CASE(
    "Saves either side of a colony's founding load as they were, and a retried delivery counts once")
{
	Hosted hosted;
	REQUIRE(hosted.StartColony(kAda, "Company1") == Result::Succeeded);

	// The settlers first, more than a starter's hold, which a save refuses: the trips they would take
	// in one. Then the rest aboard.
	const Content::ColonyTuning &tuning = hosted.Contents().tuning.colony;
	std::vector<Content::ItemTotes> inputs;
	std::ranges::remove_copy(
	    tuning.inputs, std::back_inserter(inputs), tuning.settlerItem, &Content::ItemTotes::itemId);
	hosted.Load(
	    "Ship1", {*std::ranges::find(tuning.inputs, tuning.settlerItem, &Content::ItemTotes::itemId)});
	REQUIRE(hosted.Supply(kAda, "Colony1", "Ship1") == Result::Succeeded);
	hosted.Load("Ship1", inputs);
	const std::vector<std::byte> gathering = hosted.world.Save();
	const auto encoded = [](const auto &payload)
	{
		return Jettison::Serialise::BinaryArchive::Write(
		    payload, Jettison::Serialise::FormatVersion{Company::kVersion});
	};
	const auto supplied = hosted.services.requests.Submit(
	    hosted.world, kAda, Company::kDeliverColony, Company::kVersion,
	    Company::DeliverColony{"Colony1", "Ship1"});
	hosted.Step();
	REQUIRE(hosted.Colony().phase == World::ColonyPhase::Founded);
	const std::vector<std::byte> founded = hosted.world.Save();

	// The same request again is answered, not run: the goods are taken once.
	hosted.Load("Ship1", inputs);
	const Receipt retried = hosted.services.requests.Admit(
	    hosted.world, kAda, supplied.sequence, std::string{Company::kDeliverColony}, Company::kVersion,
	    encoded(Company::DeliverColony{"Colony1", "Ship1"}));
	CHECK(retried.status == Receipt::Status::Completed);
	CHECK(retried.result == Result::Succeeded);
	hosted.Step();
	CHECK(
	    hosted.world.Registry().get<World::Cargo>(hosted.Find(Kind::Ship, "Ship1")).lots.size() ==
	    inputs.size());
	CHECK(hosted.Region().population == 25'000.0 + hosted.Contents().tuning.colony.founders);
	{
		Hosted loaded;
		loaded.world.Load(gathering);
		REQUIRE(loaded.Supply(kAda, "Colony1", "Ship1") == Result::Succeeded);
		CHECK(loaded.Colony() == hosted.Colony());
		CHECK(loaded.Region() == hosted.Region());
	}
	{
		Hosted loaded;
		loaded.world.Load(founded);
		CHECK(loaded.Colony() == hosted.Colony());
		CHECK(
		    loaded.world.Registry().get<World::Puppet>(
		        loaded.Find(Kind::Organisation, "Organisation1")) == World::Puppet{"Company1"});
	}

	// Broken, it does not load.
	const auto refused = [&]
	{
		Hosted loaded;
		CHECK_THROWS(loaded.world.Load(hosted.world.Save()));
	};
	entt::registry &registry = hosted.world.Registry();
	const entt::entity colony = hosted.Find(Kind::Colony, "Colony1");
	registry.emplace<World::Stock>(colony);
	refused();
	registry.remove<World::Stock>(colony);
	hosted.Colony().regionId = kCore;
	refused();
	hosted.Colony().regionId = kFrontier;
	World::Puppet &puppet =
	    registry.get<World::Puppet>(hosted.Find(Kind::Organisation, "Organisation1"));
	puppet.companyId = "Company9";
	refused();
	puppet.companyId = "Company1";
	registry.get<World::Acquired>(hosted.Find(Kind::Region, kFrontier)).companyId = "Company9";
	refused();
}
