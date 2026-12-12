#include "TestHelpers.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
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
#include <manifest/query/Query.h>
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


	// The credits the company has paid in upkeep, all told.
	std::int64_t Upkeep(std::string_view companyId) const
	{
		std::int64_t paid = 0;
		for (const World::Activity &activity : raised)
			paid -= activity.what == "extraction-upkeep" && activity.companyId == companyId
			            ? activity.credits
			            : 0;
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
	CHECK(hosted.Equip(kAda, "Extraction1", "Ship1") == Result::Closed);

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

	const Content::ContentSet &content = hosted.Contents();
	const auto value = [&](const std::vector<Content::ItemTotes> &goods)
	{
		double credits = 0.0;
		for (const Content::ItemTotes &good : goods)
		{
			const Manifest::Core::ItemNode &item = *Content::FindItem(content, good.itemId);
			credits += static_cast<double>(good.totes) * Content::UnitsPerTote(item) *
			           Manifest::Core::BasePrice(item.basePrice).ToDouble();
		}
		return credits;
	};
	const double tin = value({{kTin, extraction.received}});
	const double invested = static_cast<double>(content.tuning.ports.cost) +
	                        value(content.tuning.ports.inputs) +
	                        value(content.tuning.extraction.inputs) + static_cast<double>(upkeep);
	MESSAGE(
	    "extracted ", extraction.extracted, ", received ", extraction.received, ", worth ", tin,
	    " at base prices; port ", content.tuning.ports.cost, " and its goods ",
	    value(content.tuning.ports.inputs), ", equipment ", value(content.tuning.extraction.inputs),
	    ", upkeep ", upkeep, ": ", invested, " in all, ", tin / invested, " of it back");
	CHECK(extraction.extracted == 72);
	CHECK(extraction.received == 70);
	CHECK(tin < invested);
}
