#include "FlownThrust.h"
#include "TestHelpers.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>

#include <jettison/ai/Steering.h>
#include <jettison/dock/Docks.h>
#include <jettison/ecs/Scheduler.h>
#include <jettison/host/Session.h>
#include <jettison/physics/Flight.h>
#include <jettison/physics/PhysicsWorld.h>
#include <jettison/serialise/Archive.h>
#include <jettison/sim/Controller.h>
#include <jettison/sim/SimWorld.h>
#include <jettison/sim/Snapshot.h>
#include <jettison/transit/Path.h>
#include <jettison/transit/Profile.h>
#include <manifest/space/Cruise.h>
#include <manifest/space/Gates.h>
#include <manifest/space/Lanes.h>

#include <manifest/company/Company.h>
#include <manifest/content/PadPoles.h>
#include <manifest/host/Start.h>
#include <manifest/policy/Policy.h>
#include <manifest/query/Query.h>
#include <manifest/trade/Trade.h>
#include <manifest/travel/Passengers.h>
#include <manifest/travel/Travel.h>
#include <manifest/world/State.h>

using Manifest::Command::Actor;
using Manifest::Command::ActorKind;
using Manifest::Command::Receipt;
using Manifest::Command::Result;
using Manifest::World::Failure;
using Manifest::World::Kind;
using Manifest::World::Leg;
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
constexpr std::string_view kPhestos = "VenueKaupangr";
constexpr std::string_view kBriseis = "VenueBreidablik";

// Steps at 1/60 s: a journey from Phestos to Briseis on the power law is a few minutes of cruise and a
// minute or so at each end, so this bounds one with room to spare, failing with its leg rather than
// hanging.
constexpr std::uint64_t kJourneySteps = std::uint64_t{60} * 60 * 12;
constexpr double kStep = 1.0 / 60.0;
constexpr double kGravity = 9.80665;
constexpr double kDay = 86400.0;

// What a ship's drive cruises by: the Manifest mode's profile for its hull, as content gives it, or
// the drive's power law, the time-compressed cruise Astralis keeps (D-088), so that a journey from
// Phestos to Briseis through every leg is minutes rather than the profile's four and a half days.
enum class Cruise
{
	Profiled,
	Compressed,
};


// The trading scenario as the host starts it, with Ada provisioned: her company's ship on a pad at
// Phestos's highport.
struct Hosted
{
	std::unique_ptr<Jettison::Host::Session> session;
	Jettison::Sim::SimWorld &world{session->World()};
	Manifest::Host::Services services{Manifest::Host::HostedServices(*session)};
	const Travel::Fleet *fleet{&services.fleet};


	// From the staged directory, or another source of the same content, such as its pack.
	explicit Hosted(
	    const std::string &content = MANIFEST_MOD_DIRECTORY, Cruise cruise = Cruise::Compressed,
	    std::vector<std::filesystem::path> overlays = {}, const std::string &scenario = "trading")
	    : session{Manifest::Host::Start({content, std::move(overlays), scenario})}
	{
		REQUIRE(
		    Run(kHost, Company::kProvision, Company::kVersion,
		        Company::Provision{"Ada", "Ada", "Ada Co", "Kestrel"}) == Result::Succeeded);
		if (cruise == Cruise::Compressed)
			world.Registry().get<Space::CruiseDrive>(Ship()).profile.reset();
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


	Result Go(const Actor &actor, std::string_view venueId, std::string shipId = "Ship1")
	{
		return Run(
		    actor, Travel::kTravel, Travel::kVersion,
		    Travel::Travel{std::move(shipId), std::string{venueId}});
	}


	Result Burn(std::string_view venueId, std::uint32_t thrustBps, std::uint32_t accelerationMilliG)
	{
		return Run(
		    kAda, Travel::kTravel, Travel::kVersion,
		    Travel::Travel{"Ship1", std::string{venueId}, thrustBps, accelerationMilliG});
	}


	Result Helm(bool take, const Actor &actor = kAda, std::string shipId = "Ship1")
	{
		return Run(actor, Travel::kHelm, Travel::kHelmVersion, Travel::Helm{std::move(shipId), take});
	}


	Result Fly(const Travel::Fly &fly)
	{
		return Run(kAda, Travel::kFly, Travel::kHelmVersion, fly);
	}


	Result Undock()
	{
		return Run(kAda, Travel::kUndock, Travel::kHelmVersion, Travel::Undock{"Ship1"});
	}


	Result Gear(bool out, const Actor &actor = kAda)
	{
		return Run(actor, Travel::kGear, Travel::kHelmVersion, Travel::Gear{"Ship1", out});
	}


	const Jettison::Physics::Part &GearPart() const
	{
		return world.Registry().get<Jettison::Physics::Parts>(Ship()).parts.front();
	}


	// The ship's helm taken at its pad and the ship lifted off it, held for its pilot.
	void Lifted()
	{
		REQUIRE(Helm(true) == Result::Succeeded);
		REQUIRE(Undock() == Result::Succeeded);
		while (world.Registry().all_of<Dock::Docking>(Ship()))
			Step();
	}


	Result Refuel(bool enabled)
	{
		return Run(kAda, Company::kSetRefuel, Company::kVersion, Company::SetRefuel{"Ship1", enabled});
	}


	World::Account &Account()
	{
		return world.Registry().get<World::Account>(
		    services.identities.Find(Kind::CompanyAccount, "Company1"));
	}


	std::int64_t Balance()
	{
		return Account().balance;
	}


	void SetBalance(std::int64_t balance)
	{
		Account().balance = balance;
	}


	// The venue's docking fee for the ship's fee class, as posted now.
	std::int64_t DockingFee(std::string_view venueId) const
	{
		const entt::registry &registry = world.Registry();
		return Manifest::World::Find(
		           registry.get<World::Fees>(
		               services.identities.Find(Kind::Market, std::string{venueId})),
		           Manifest::Content::FeeClass(fleet->Content(), Record().hullId))
		    ->docking;
	}


	World::Stock &Stock()
	{
		return world.Registry().get<World::Stock>(services.identities.Find(Kind::Company, "Company1"));
	}


	World::Fuel &Fuel()
	{
		return world.Registry().get<World::Fuel>(Ship());
	}


	// The trip to the venue at the burn, as the travel screen shows it now.
	Travel::Trip Quote(
	    std::string_view venueId, std::uint32_t thrustBps, std::uint32_t accelerationMilliG) const
	{
		const std::vector<Travel::Trip> trips = Travel::Trips(
		    world, services.identities, *fleet, kAda,
		    Travel::Travel{"Ship1", {}, thrustBps, accelerationMilliG});
		const auto trip = std::ranges::find(trips, venueId, &Travel::Trip::venueId);
		REQUIRE(trip != trips.end());
		return *trip;
	}


	// What the ship's drive thrusts on the cruise it is on, flown to its end by the fast-forward.
	std::vector<Space::CruisePush> FlyCruise()
	{
		const Space::Cruising cruising = world.Registry().get<Space::Cruising>(Ship());
		const Space::StarSystem &system = fleet->Content().systems.front();
		const int carrier = system.Find(cruising.carrier);
		return Manifest::Test::FlownThrust(
		    cruising, world.FixedStep(),
		    [&](std::uint64_t step)
		    {
			    while (world.Clock().Step() < step)
				    world.FastForward(step);
			    return world.Registry().get<Jettison::Sim::Transform>(Ship()).position -
			           Space::EvaluateBody(
			               system, static_cast<std::size_t>(carrier), world.Clock().Now());
		    });
	}


	Result Load(std::string_view venueId, std::uint64_t totes = 1)
	{
		return Run(
		    kAda, Company::kLoad, Company::kVersion,
		    Company::Move{"Ship1", std::string{venueId}, "ItemFurs", totes});
	}


	void Step()
	{
		world.Step();
		(void)world.Events().Take();
	}


	entt::entity Ship() const
	{
		return services.identities.Find(Kind::Ship, "Ship1");
	}


	const World::Ship &Record() const
	{
		return world.Registry().get<World::Ship>(Ship());
	}


	const World::Journey &Journey() const
	{
		return world.Registry().get<World::Journey>(Ship());
	}


	// Steps until the journey ends, each leg it passes through recorded once, in order.
	std::vector<Leg> RunJourney()
	{
		std::vector<Leg> legs{Journey().leg};
		for (std::uint64_t step = 0; step < kJourneySteps && !Journey().Ended(); ++step)
		{
			Step();
			if (Journey().leg != legs.back())
				legs.push_back(Journey().leg);
		}
		INFO("the journey stopped at leg " << static_cast<int>(Journey().leg));
		REQUIRE(Journey().Ended());
		return legs;
	}
};
} // namespace


TEST_CASE("Provisioning parks the starter on a pad of its home venue, docked as the engine has it")
{
	Hosted hosted;
	const entt::registry &registry = hosted.world.Registry();
	CHECK(hosted.Record().dockedAt == kPhestos);
	const auto *docking = registry.try_get<Dock::Docking>(hosted.Ship());
	REQUIRE(docking);
	CHECK(docking->stage == Dock::Stage::Docked);
	CHECK(Dock::IsDocked(registry, hosted.Ship(), docking->platform));

	// The skiff takes the smallest pad it fits, a skiff pad, the lowest numbered: the thirteenth.
	CHECK(registry.get<Dock::Berth>(docking->berth).berthClass == "skiff");
	CHECK(registry.get<Dock::Berth>(docking->berth).number == 13);
	CHECK(
	    registry.get<Jettison::Sim::ControlledBy>(hosted.Ship()).controller ==
	    Travel::ControllerOf("Company1"));
}


TEST_CASE("A ship travels from Phestos to Briseis through the engine's departure, cruise and docking")
{
	Hosted hosted;
	entt::registry &registry = hosted.world.Registry();

	// Fixture bootstrap: two totes of furs in the company's warehouse at Phestos, loaded through the
	// command.
	registry.get<World::Stock>(hosted.services.identities.Find(Kind::Company, "Company1"))
	    .holdings.push_back({std::string{kPhestos}, "ItemFurs", 2, 0});
	REQUIRE(hosted.Load(kPhestos, 2) == Result::Succeeded);
	const World::Cargo cargo = registry.get<World::Cargo>(hosted.Ship());

	// In the step the command runs in, the step's travel lets the ship go of its pad.
	REQUIRE(hosted.Go(kAda, kBriseis) == Result::Succeeded);
	CHECK(hosted.Journey().leg == Leg::Departing);
	CHECK(registry.get<Dock::Docking>(hosted.Ship()).stage == Dock::Stage::Leaving);
	CHECK(hosted.Record().dockedAt.empty());

	// Off its pad, it lets go of Phestos's life support and draws on its own (D-046).
	const auto &support = [&]() -> const World::LifeSupport &
	{ return registry.get<World::LifeSupport>(hosted.Ship()); };
	CHECK(support().connectedTo.empty());
	CHECK(support().tanks[0] < 10.0);
	CHECK(hosted.Load(kPhestos) == Result::NotDocked);
	CHECK(hosted.Go(kAda, kBriseis) == Result::Travelling);
	const std::uint64_t left = hosted.world.Clock().Step();

	const std::vector<Leg> legs = hosted.RunJourney();
	CHECK(
	    legs ==
	    std::vector<Leg>{Leg::Departing, Leg::Clearing, Leg::Cruising, Leg::Arriving, Leg::Arrived});
	CHECK(hosted.Journey().failure == Failure::None);
	CHECK(hosted.Record().dockedAt == kBriseis);
	CHECK(registry.get<World::Cargo>(hosted.Ship()) == cargo);

	// Docked, it is connected at Briseis in the same step, having drawn a kilogram a day for the steps
	// since it let go, from its first tank, and an occupant-day a day from its cartridge.
	CHECK(support().connectedTo == kBriseis);
	const double days = static_cast<double>(hosted.world.Clock().Step() - left + 1) * kStep / kDay;
	CHECK(support().tanks[0] == doctest::Approx(10.0 - days).epsilon(1e-6));
	CHECK(support().tanks[1] == 10.0);
	CHECK(support().cartridges[0] == doctest::Approx(30.0 - days).epsilon(1e-6));
	const World::LifeSupport arrived = support();
	hosted.Step();
	CHECK(support() == arrived);
	CHECK(hosted.Load(kPhestos) == Result::WrongVenue);
	CHECK(
	    hosted.Run(
	        kAda, Company::kUnload, Company::kVersion,
	        Company::Move{"Ship1", std::string{kBriseis}, "ItemFurs", 2}) == Result::Succeeded);
	CHECK(hosted.Go(kAda, kBriseis) == Result::AlreadyThere);
}


TEST_CASE(
    "The hosted step runs the market, then the engine's movement, then travel, as the plan orders")
{
	Hosted hosted;
	const Jettison::Ecs::Scheduler &scheduler = hosted.world.Scheduler();
	CHECK(
	    scheduler.Order(Jettison::Ecs::TickPhase::Simulation) ==
	    std::vector<std::string>{
	        "manifest.expiry",
	        "manifest.tenders",
	        "manifest.projects",
	        "manifest.freight",
	        "manifest.economy",
	        "manifest.brokers",
	        "manifest.policy",
	        "spatial",
	        "parts",
	        "steering",
	        "flight",
	        "physics",
	        "dock",
	        "lanes",
	        "cruise",
	        "gates",
	        std::string{Travel::kSystem},
	        std::string{Travel::kHelmSystem},
	        std::string{Travel::kRescueSystem},
	        std::string{Travel::kGearSystem},
	        std::string{Travel::kPassengerSystem},
	        std::string{Travel::kDamageSystem},
	        std::string{Company::kLifeSupportSystem},
	        std::string{Company::kPricingSystem},
	        std::string{Company::kPortSystem},
	        std::string{Company::kExtractionSystem},
	        std::string{Company::kColonySystem},
	        std::string{Company::kLobbySystem},
	        std::string{Company::kBerthSystem},
	        std::string{Manifest::Policy::kSeizureSystem},
	        std::string{Manifest::Policy::kPurchaseSystem},
	        std::string{Manifest::Trade::kObserve},
	        std::string{Company::kFrontierSystem}});
	CHECK(scheduler.Ambiguities(Jettison::Ecs::TickPhase::Simulation).empty());
}


TEST_CASE("A ship travels by a stargate and a moongate past it, its tolls paid, and saved on a lane")
{
	// Phestos to Nereida by Keleos, on the starter's own drive and fuel.
	constexpr std::string_view kNereida = "VenueStraumfjordr";
	constexpr std::uint64_t kMostDays = 30;
	Hosted hosted{MANIFEST_MOD_DIRECTORY, Cruise::Profiled, {}, "stargates"};
	const std::vector<Manifest::Content::Jump> *pRoute =
	    Manifest::Content::RouteTo(hosted.fleet->Content(), 0, kPhestos, kNereida);
	REQUIRE(pRoute != nullptr);
	REQUIRE(pRoute->size() == 2);
	CHECK((*pRoute)[0].gate == "GatePhestosKeleos");
	CHECK((*pRoute)[1].arrivalGate == "MoongateNereidaKeleos");
	const std::optional<Travel::Itinerary> way = Travel::Plan(
	    hosted.world.Registry(), hosted.fleet->Content(), Jettison::Sim::FrameId("SystemAlba"), {},
	    kPhestos, kNereida);
	REQUIRE(way);
	const std::int64_t stargate = way->jumps[0].toll;
	const std::int64_t moongate = way->jumps[1].toll;
	const std::int64_t toll = stargate + moongate;
	CHECK(stargate == (*pRoute)[0].toll);
	CHECK(moongate > 0);
	CHECK(moongate < stargate);

	// Phestos's regions are paid the first lane's toll, and Keleos's the second's.
	const auto publicFunds = [](Hosted &of, std::string_view planetId)
	{
		const entt::registry &registry = of.world.Registry();
		std::int64_t funds = 0;
		for (const auto [entity, region, identity] :
		     registry.view<const World::Region, const World::Identity>().each())
			if (region.planetId == planetId)
				funds += registry
				             .get<World::Account>(
				                 of.services.identities.Find(Kind::PublicAccount, identity.id))
				             .balance;
		return funds;
	};
	hosted.SetBalance(hosted.DockingFee(kNereida) + toll - 1);
	CHECK(hosted.Go(kAda, kNereida) == Result::InsufficientFunds);
	hosted.SetBalance(100'000);
	const std::int64_t phestos = publicFunds(hosted, "PlanetPhestos");
	const std::int64_t keleos = publicFunds(hosted, "PlanetKeleos");
	REQUIRE(hosted.Refuel(false) == Result::Succeeded);
	const std::int64_t fee = hosted.DockingFee(kNereida);
	REQUIRE(hosted.Go(kAda, kNereida) == Result::Succeeded);
	CHECK(hosted.Balance() == 100'000 - fee - toll);
	CHECK(publicFunds(hosted, "PlanetPhestos") == phestos + stargate);
	CHECK(publicFunds(hosted, "PlanetKeleos") == keleos + moongate);

	const auto onLane = [](const Hosted &of)
	{ return of.world.Registry().all_of<Space::OnLane>(of.Ship()); };
	const std::uint64_t until =
	    hosted.world.Clock().Step() + static_cast<std::uint64_t>(kMostDays * kDay / kStep);
	const auto forward = [&](Hosted &of)
	{
		of.world.FastForward(until);
		(void)of.world.Events().Take();
	};
	constexpr std::uint64_t kTenMinutes = 36'000;
	bool movedOff = false;
	while (!onLane(hosted) && !hosted.Journey().Ended() && hosted.world.Clock().Step() < until)
	{
		// At the first gate, made to move off as for a ship arriving beside it: cleared, it still goes
		// in.
		if (!movedOff && hosted.Journey().leg == Leg::Transiting)
		{
			entt::registry &registry = hosted.world.Registry();
			const entt::entity gate = Space::Gates::FindGate(
			    registry, registry.get<const Jettison::Sim::InFrame>(hosted.Ship()).frame,
			    "GatePhestosKeleos");
			Jettison::Ai::Destination aside;
			aside.offset = registry.get<const Jettison::Sim::Transform>(hosted.Ship()).position -
			               registry.get<const Jettison::Sim::Transform>(gate).position;
			registry.emplace_or_replace<Jettison::Ai::Destination>(hosted.Ship(), std::move(aside));
			movedOff = true;
		}
		hosted.world.FastForward(hosted.world.Clock().Step() + kTenMinutes);
		(void)hosted.world.Events().Take();
	}
	CHECK(movedOff);
	REQUIRE(onLane(hosted));
	CHECK(hosted.Journey().leg == Leg::Transiting);
	CHECK(hosted.Helm(true) == Result::Travelling);

	// Saved on the first lane and loaded into another world, it ends the same.
	Hosted loaded{MANIFEST_MOD_DIRECTORY, Cruise::Profiled, {}, "stargates"};
	loaded.world.Load(hosted.world.Save());
	for (Hosted *pEach : {&hosted, &loaded})
	{
		while (!pEach->Journey().Ended() && pEach->world.Clock().Step() < until)
			forward(*pEach);
		CHECK(pEach->Journey().leg == Leg::Arrived);
		CHECK(pEach->Journey().failure == Failure::None);
		CHECK(pEach->Record().dockedAt == kNereida);
	}
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
	MESSAGE(
	    "Phestos to Nereida: " << static_cast<double>(hosted.world.Clock().Step()) * kStep / kDay
	                           << " days, " << toll << " credits of tolls");
}


TEST_CASE("A ship's company gives up its clearance at a stargate, which ends its journey there")
{
	Hosted hosted{MANIFEST_MOD_DIRECTORY, Cruise::Compressed, {}, "stargates"};
	const auto leave = [&](const Actor &actor)
	{
		return hosted.Run(
		    actor, Travel::kLeaveGate, Travel::kLeaveGateVersion, Travel::LeaveGate{"Ship1"});
	};
	CHECK(leave(kAda) == Result::UnknownTarget);
	REQUIRE(
	    hosted.Run(
	        kHost, Company::kProvision, Company::kVersion,
	        Company::Provision{"Bea", "Bea", "Bea Co", "Kestrel"}) == Result::Succeeded);
	hosted.SetBalance(100'000);
	REQUIRE(hosted.Go(kAda, "VenueStraumfjordr") == Result::Succeeded);
	entt::registry &registry = hosted.world.Registry();
	for (int step = 0; step < 100'000 && !registry.all_of<Space::Transit>(hosted.Ship()); ++step)
		hosted.Step();
	REQUIRE(registry.all_of<Space::Transit>(hosted.Ship()));
	CHECK(leave(kBea) == Result::NotAuthorised);
	REQUIRE(leave(kAda) == Result::Succeeded);
	CHECK_FALSE(registry.all_of<Space::Transit>(hosted.Ship()));
	CHECK(hosted.Journey().leg == Leg::Failed);
	CHECK(hosted.Journey().failure == Failure::GateLeft);
	for (int step = 0; step < 100; ++step)
		hosted.Step();
	CHECK_FALSE(registry.all_of<Space::Transit>(hosted.Ship()));
}


TEST_CASE(
    "A ship travels between two planets of a system by their moongates, for what their distance costs")
{
	Hosted hosted{MANIFEST_MOD_DIRECTORY, Cruise::Profiled, {}, "stargates"};
	const entt::registry &registry = hosted.world.Registry();
	const std::uint64_t alba = Jettison::Sim::FrameId("SystemAlba");
	const auto place = [&](std::string_view gate)
	{
		return registry
		    .get<const Jettison::Sim::Transform>(Space::Gates::FindGate(registry, alba, gate))
		    .position;
	};
	const double au = glm::distance(place("MoongatePhestosBriseis"), place("MoongateBriseisPhestos")) /
	                  Space::kMetresPerAu;
	const std::int64_t toll = std::llround(au * 125.0);
	REQUIRE(toll > 0);
	hosted.SetBalance(100'000);
	REQUIRE(hosted.Refuel(false) == Result::Succeeded);
	const std::int64_t fee = hosted.DockingFee(kBriseis);
	REQUIRE(hosted.Go(kAda, kBriseis) == Result::Succeeded);
	CHECK(hosted.Balance() == 100'000 - fee - toll);
	const std::uint64_t day = hosted.world.Clock().Step() + static_cast<std::uint64_t>(kDay / kStep);
	std::uint64_t laneSteps = 0;
	while (!hosted.Journey().Ended() && hosted.world.Clock().Step() < day)
	{
		const bool onLane = registry.all_of<Space::OnLane>(hosted.Ship());
		const std::uint64_t passed = hosted.world.FastForward(day);
		laneSteps += onLane ? passed : 0;
		(void)hosted.world.Events().Take();
	}
	CHECK(hosted.Journey().leg == Leg::Arrived);
	CHECK(hosted.Record().dockedAt == kBriseis);
	CHECK(static_cast<double>(laneSteps) * kStep == doctest::Approx(au * 360.0).epsilon(0.01));
	MESSAGE(
	    "Phestos to Briseis by moongate: "
	    << au << " AU, " << toll << " credits, "
	    << static_cast<double>(hosted.world.Clock().Step()) * kStep / 3600.0 << " hours");
}


TEST_CASE(
    "A gate's fare, scaled by its operator's player, is what the next ship pays and a policy weighs")
{
	constexpr std::string_view kNereida = "VenueStraumfjordr";
	Hosted hosted{MANIFEST_MOD_DIRECTORY, Cruise::Profiled, {}, "stargates"};
	entt::registry &registry = hosted.world.Registry();
	hosted.SetBalance(100'000);
	REQUIRE(hosted.Refuel(false) == Result::Succeeded);

	// Ada directs Phestos's gates' operator; the moongate past Keleos stays the AI's.
	registry
	    .get<World::Organisation>(
	        hosted.services.identities.Find(Kind::Organisation, "OrganisationAlbaPortAuthority"))
	    .principalId = kAda.id;
	const auto plan = [&](std::string_view from, std::string_view system, std::string_view to)
	{
		const std::optional<Travel::Itinerary> way = Travel::Plan(
		    registry, hosted.fleet->Content(), Jettison::Sim::FrameId(system), {}, from, to);
		REQUIRE(way);
		REQUIRE(way->jumps.size() == 2);
		return *way;
	};
	const auto weighed = [&]
	{
		return Manifest::Policy::EstimateRoute(
		           registry, hosted.services.identities, hosted.fleet->Content(), hosted.Ship(),
		           hosted.world.Clock().Now(), "", kNereida, World::kFullThrustBps, 0.0)
		    .charges;
	};
	const std::int64_t usual = plan(kPhestos, "SystemAlba", kNereida).jumps[0].toll;
	const std::int64_t back = plan(kNereida, "SystemUndina", kPhestos).jumps[1].toll;
	REQUIRE(usual > 0);
	REQUIRE(
	    hosted.Run(
	        kAda, Travel::kSetFareScale, Travel::kVersion,
	        Travel::SetFareScale{"GatePhestosKeleos", 25'000}) == Result::Succeeded);
	const Travel::Itinerary way = plan(kPhestos, "SystemAlba", kNereida);
	const std::int64_t dear = way.jumps[0].toll;
	CHECK(dear == usual * 5 / 2);

	// Its own for the ships entering there: the far gate's is as it was.
	CHECK(plan(kNereida, "SystemUndina", kPhestos).jumps[1].toll == back);

	// The same moment's estimate at the usual fare is less by the difference.
	World::GateFare &fare = registry.get<World::GateFare>(
	    Space::Gates::FindGate(registry, Jettison::Sim::FrameId("SystemAlba"), "GatePhestosKeleos"));
	const std::int64_t atDear = weighed();
	fare.scaleBps = 10'000;
	CHECK(atDear - weighed() == dear - usual);
	fare.scaleBps = 25'000;

	// Owned by her company, the gate's toll comes back to it, less the fifth Phestos's regions take
	// (D-143).
	fare.companyId = "Company1";
	const auto treasuries = [&]
	{
		std::int64_t held = 0;
		for (const auto [entity, region, identity] :
		     registry.view<const World::Region, const World::Identity>().each())
			if (region.planetId == "PlanetPhestos")
				held += registry
				            .get<const World::Account>(
				                hosted.services.identities.Find(Kind::PublicAccount, identity.id))
				            .balance;
		return held;
	};
	const std::int64_t before = treasuries();
	const std::int64_t tax = dear / 5;
	const std::int64_t fee = hosted.DockingFee(kNereida);
	REQUIRE(hosted.Go(kAda, kNereida) == Result::Succeeded);
	CHECK(hosted.Balance() == 100'000 - fee - tax - way.jumps[1].toll);
	CHECK(treasuries() == before + tax);
}


TEST_CASE(
    "A moongate's controller, a player, sets its fare from a tenth to ten times, and the next ship "
    "pays it")
{
	Hosted hosted{MANIFEST_MOD_DIRECTORY, Cruise::Profiled, {}, "stargates"};
	entt::registry &registry = hosted.world.Registry();
	registry
	    .get<World::Organisation>(
	        hosted.services.identities.Find(Kind::Organisation, "OrganisationAlbaPortAuthority"))
	    .principalId = kAda.id;
	hosted.SetBalance(1'000'000);
	REQUIRE(hosted.Refuel(false) == Result::Succeeded);
	const std::uint64_t alba = Jettison::Sim::FrameId("SystemAlba");
	const auto place = [&](std::string_view gate)
	{
		return registry
		    .get<const Jettison::Sim::Transform>(Space::Gates::FindGate(registry, alba, gate))
		    .position;
	};
	const auto tollAt = [&](int scaleBps)
	{
		const double au =
		    glm::distance(place("MoongatePhestosBriseis"), place("MoongateBriseisPhestos")) /
		    Space::kMetresPerAu;
		return std::llround(au * 125.0) * scaleBps / 10'000;
	};
	const auto planned = [&]
	{
		const std::optional<Travel::Itinerary> way =
		    Travel::Plan(registry, hosted.fleet->Content(), alba, {}, kPhestos, kBriseis);
		REQUIRE(way);
		REQUIRE(way->jumps.size() == 1);
		return way->jumps[0].toll;
	};
	const auto scale = [&](int scaleBps)
	{
		return hosted.Run(
		    kAda, Travel::kSetFareScale, Travel::kVersion,
		    Travel::SetFareScale{"MoongatePhestosBriseis", scaleBps});
	};
	CHECK(planned() == tollAt(10'000));

	// From a tenth to ten times, each the toll of the next journey, its entering end's alone.
	for (const int scaleBps : {1000, 100'000})
	{
		REQUIRE(scale(scaleBps) == Result::Succeeded);
		CHECK(planned() == tollAt(scaleBps));
	}
	CHECK(scale(999) == Result::InvalidQuantity);
	CHECK(scale(100'001) == Result::RateTooHigh);
	CHECK(planned() == tollAt(100'000));
	const std::int64_t fee = hosted.DockingFee(kBriseis);
	const std::int64_t dear = tollAt(100'000);
	REQUIRE(dear > 0);
	REQUIRE(hosted.Go(kAda, kBriseis) == Result::Succeeded);
	CHECK(hosted.Balance() == 1'000'000 - fee - dear);
}


TEST_CASE(
    "A fare scale is refused to all but the operator's player and past its bounds, and it and the "
    "gate's owner are saved")
{
	Hosted hosted{MANIFEST_MOD_DIRECTORY, Cruise::Profiled, {}, "stargates"};
	entt::registry &registry = hosted.world.Registry();
	std::string &director = registry
	                            .get<World::Organisation>(hosted.services.identities.Find(
	                                Kind::Organisation, "OrganisationAlbaPortAuthority"))
	                            .principalId;
	const auto set = [&](std::string gateId, int scaleBps)
	{
		return hosted.Run(
		    kAda, Travel::kSetFareScale, Travel::kVersion,
		    Travel::SetFareScale{std::move(gateId), scaleBps});
	};
	const std::string stargate = "GatePhestosKeleos";
	const std::string moongate = "MoongatePhestosBriseis";
	CHECK(set("GateNowhere", 5000) == Result::UnknownTarget);
	CHECK(set(stargate, 5000) == Result::NotAuthorised);
	CHECK(set("GateIphisKeleos", 5000) == Result::NotAuthorised);
	director = kBea.id;
	CHECK(set(stargate, 5000) == Result::NotAuthorised);
	director = kAda.id;
	CHECK(set("GateKeleosPhestos", 5000) == Result::NotAuthorised);
	CHECK(set(stargate, 999) == Result::InvalidQuantity);
	CHECK(set(stargate, 30'001) == Result::RateTooHigh);
	CHECK(set(moongate, 100'001) == Result::RateTooHigh);
	const auto fareOf = [](Hosted &of, std::string_view gateId) -> World::GateFare &
	{
		return of.world.Registry().get<World::GateFare>(
		    Space::Gates::FindGate(of.world.Registry(), Jettison::Sim::FrameId("SystemAlba"), gateId));
	};
	CHECK(fareOf(hosted, stargate).scaleBps == 10'000);
	CHECK(fareOf(hosted, moongate).scaleBps == 10'000);
	CHECK(set(stargate, 1000) == Result::Succeeded);
	CHECK(set(moongate, 100'000) == Result::Succeeded);
	fareOf(hosted, stargate).companyId = "Company1";

	// Posted to every player.
	const std::vector<World::GateFare> posted =
	    Manifest::Query::Observe(hosted.world, hosted.services.identities, kBea).gates;
	CHECK(posted.size() == 40);
	CHECK(std::ranges::find(posted, fareOf(hosted, moongate)) != posted.end());

	Hosted loaded{MANIFEST_MOD_DIRECTORY, Cruise::Profiled, {}, "stargates"};
	loaded.world.Load(hosted.world.Save());
	CHECK(fareOf(loaded, stargate).scaleBps == 1000);
	CHECK(fareOf(loaded, moongate).scaleBps == 100'000);
	CHECK(fareOf(loaded, stargate).companyId == "Company1");
	CHECK(fareOf(loaded, moongate).companyId.empty());
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
	fareOf(hosted, stargate).scaleBps = 0;
	CHECK_THROWS_WITH_AS(
	    loaded.world.Load(hosted.world.Save()), doctest::Contains("fare scale is not above 0"),
	    Jettison::Serialise::FormatError);
}


TEST_CASE("Travel is refused, writing nothing, for what it cannot send")
{
	Hosted hosted;
	entt::registry &registry = hosted.world.Registry();

	// Fixture bootstrap: Bea, a principal with no company.
	registry.emplace<World::Principal>(
	    hosted.services.identities.Create(registry, Kind::Principal, "Bea"), "Bea");
	CHECK(hosted.Go(kAda, kBriseis, "Ship9") == Result::UnknownTarget);
	CHECK(hosted.Go(kAda, "VenueNowhere") == Result::UnknownTarget);
	CHECK(hosted.Go(kBea, kBriseis) == Result::NotAuthorised);
	CHECK(hosted.Go(kAda, kPhestos) == Result::AlreadyThere);
	CHECK_FALSE(registry.all_of<World::Journey>(hosted.Ship()));
	CHECK(hosted.Record().dockedAt == kPhestos);
	CHECK(registry.get<Dock::Docking>(hosted.Ship()).stage == Dock::Stage::Docked);
}


TEST_CASE("A ship's helm is its company's alone; Undock pays its arrears and lifts it for its pilot")
{
	Hosted hosted;
	entt::registry &registry = hosted.world.Registry();
	const entt::entity ship = hosted.Ship();

	// Fixture bootstrap: Bea, a principal with no company.
	registry.emplace<World::Principal>(
	    hosted.services.identities.Create(registry, Kind::Principal, "Bea"), "Bea");
	CHECK(hosted.Helm(true, kAda, "Ship9") == Result::UnknownTarget);
	CHECK(hosted.Helm(true, kBea) == Result::NotAuthorised);
	CHECK(hosted.Helm(false) == Result::NotAuthorised);
	CHECK(hosted.Fly({"Ship1", {}, {}, true, {}}) == Result::NotAuthorised);
	CHECK(hosted.Undock() == Result::NotAuthorised);
	CHECK_FALSE(registry.all_of<Jettison::Sim::Helm>(ship));

	// Taken on its pad.
	REQUIRE(hosted.Helm(true) == Result::Succeeded);
	CHECK(registry.get<Jettison::Sim::Helm>(ship).controller == Travel::ControllerOf("Company1"));
	CHECK(registry.all_of<World::HelmLease>(ship));

	// Arrears its account cannot pay keep it there; paid to the venue, it is lifted for its pilot.
	registry.emplace<World::Arrears>(ship, 500);
	const auto venue = [&]
	{
		return registry
		    .get<World::Account>(
		        hosted.services.identities.Find(Kind::VenueAccount, std::string{kPhestos}))
		    .balance;
	};
	hosted.SetBalance(499);
	CHECK(hosted.Undock() == Result::InsufficientFunds);
	CHECK(hosted.Record().dockedAt == kPhestos);
	hosted.SetBalance(1'000);
	const std::int64_t before = venue();
	REQUIRE(hosted.Undock() == Result::Succeeded);
	CHECK(hosted.Balance() == 500);
	CHECK(venue() == before + 500);
	CHECK_FALSE(registry.all_of<World::Arrears>(ship));
	CHECK(hosted.Record().dockedAt.empty());
	CHECK(registry.get<Dock::Docking>(ship).stage == Dock::Stage::Leaving);
	CHECK_FALSE(registry.get<Dock::Docking>(ship).fly);
	CHECK(hosted.Undock() == Result::NotDocked);
}


TEST_CASE(
    "A pilot's controls are 127ths against a station's frame, and the helm is left 5 s after them")
{
	Hosted hosted;
	entt::registry &registry = hosted.world.Registry();
	const entt::entity ship = hosted.Ship();
	hosted.Lifted();

	CHECK(hosted.Fly({"Ship1", {}, {}, true, "VenueNowhere"}) == Result::UnknownTarget);
	CHECK(hosted.Fly({"Ship1", {}, {}, true, std::string{kBriseis}}) == Result::UnknownTarget);
	REQUIRE(
	    hosted.Fly({"Ship1", {0, 127, -128}, {-127, 64, 0}, false, std::string{kPhestos}}) ==
	    Result::Succeeded);
	const auto &controls = registry.get<Jettison::Physics::FlightControls>(ship);
	CHECK(controls.linear == glm::vec3{0.0f, 1.0f, -1.0f});
	CHECK(controls.angular.x == -1.0f);
	CHECK(controls.angular.y == doctest::Approx(64.0 / 127.0));
	CHECK_FALSE(controls.assist);
	CHECK(controls.reference == hosted.fleet->StationOf(registry, kPhestos));

	// No Fly since: the lease runs out, and the ship holds where it is, its controls let go.
	std::uint64_t steps = 0;
	for (; steps < kJourneySteps && registry.all_of<Jettison::Sim::Helm>(ship); ++steps)
		hosted.Step();
	CHECK(steps == static_cast<std::uint64_t>(std::lround(Travel::kHelmLeaseSeconds / kStep)));
	CHECK_FALSE(registry.all_of<World::HelmLease>(ship));
	CHECK(registry.get<Jettison::Physics::FlightControls>(ship) == Jettison::Physics::FlightControls{});
}


TEST_CASE("The helm is refused while a journey departs, clears or cruises, and taken as it arrives")
{
	Hosted hosted;
	entt::registry &registry = hosted.world.Registry();
	const entt::entity ship = hosted.Ship();
	REQUIRE(hosted.Go(kAda, kBriseis) == Result::Succeeded);
	std::vector<Leg> refused;
	for (std::uint64_t step = 0; step < kJourneySteps && hosted.Journey().leg != Leg::Arriving; ++step)
		if (std::ranges::find(refused, hosted.Journey().leg) == refused.end())
		{
			refused.push_back(hosted.Journey().leg);
			CHECK(hosted.Helm(true) == Result::Travelling);
		}
		else
			hosted.Step();
	CHECK(refused == std::vector<Leg>{Leg::Departing, Leg::Clearing, Leg::Cruising});
	REQUIRE(hosted.Journey().leg == Leg::Arriving);
	CHECK_FALSE(registry.all_of<Jettison::Sim::Helm>(ship));

	// Taken as it arrives: its berth kept, and the landing its pilot's, whom the docks leave to it.
	REQUIRE(hosted.Helm(true) == Result::Succeeded);
	const entt::entity berth = registry.get<Dock::Docking>(ship).berth;
	CHECK(berth != entt::null);
	CHECK_FALSE(registry.get<Dock::Docking>(ship).fly);
	for (int wait = 0; wait < 120; ++wait)
		hosted.Step();
	CHECK(registry.get<Dock::Docking>(ship).berth == berth);
	CHECK_FALSE(registry.all_of<Jettison::Ai::Destination>(ship));
	CHECK(hosted.Journey().leg == Leg::Arriving);

	// Left, the docks fly it in.
	REQUIRE(hosted.Helm(false) == Result::Succeeded);
	CHECK(registry.get<Dock::Docking>(ship).fly);
	CHECK(hosted.RunJourney().back() == Leg::Arrived);
}


TEST_CASE("The docks work a ship's gear: out until it is clear, up for the journey, out to land")
{
	Hosted hosted;
	const entt::registry &registry = hosted.world.Registry();
	const entt::entity ship = hosted.Ship();
	const std::string belly = "hull-lone-trader-starter-belly";
	hosted.Step();
	CHECK(Travel::GearOut(registry, ship));
	CHECK(registry.get<Jettison::Physics::Body>(ship).shape == belly + "+gear");

	REQUIRE(hosted.Go(kAda, kBriseis) == Result::Succeeded);
	bool arrivedUp = false;
	for (std::uint64_t step = 0; step < kJourneySteps && hosted.Journey().leg != Leg::Arrived; ++step)
	{
		hosted.Step();
		const auto *pDocking = registry.try_get<Dock::Docking>(ship);
		if (pDocking && pDocking->stage == Dock::Stage::Leaving)
			CHECK(Travel::GearOut(registry, ship));
		// A ship cruising has no body, so its shape with the gear up is seen on the way in.
		const auto *pBody = registry.try_get<Jettison::Physics::Body>(ship);
		if (hosted.Journey().leg == Leg::Arriving && pBody && hosted.GearPart().position == 0.0)
		{
			arrivedUp = true;
			CHECK(pBody->shape == belly);
		}
	}
	CHECK(arrivedUp);
	CHECK(hosted.Journey().leg == Leg::Arrived);
	CHECK(Travel::GearOut(registry, ship));
}


TEST_CASE("A pilot works the gear, and a ship brought down with it up is clamped only once it is out")
{
	Hosted hosted;
	entt::registry &registry = hosted.world.Registry();
	const entt::entity ship = hosted.Ship();

	// A second with its pilot holding the helm, which is left with no Fly.
	const auto second = [](Hosted &flown)
	{
		REQUIRE(flown.Fly({"Ship1", {}, {}, true, std::string{kPhestos}}) == Result::Succeeded);
		for (int step = 1; step < 60; ++step)
			flown.Step();
	};
	CHECK(hosted.Gear(false) == Result::NotAuthorised);
	REQUIRE(hosted.Helm(true) == Result::Succeeded);
	CHECK(hosted.Gear(false) == Result::NotAuthorised);
	REQUIRE(hosted.Undock() == Result::Succeeded);
	for (int wait = 0; wait < 60 && registry.all_of<Dock::Docking>(ship); ++wait)
		second(hosted);
	REQUIRE_FALSE(registry.all_of<Dock::Docking>(ship));

	// Left as its pilot has it: out, then drawn up, and saved part way.
	CHECK(Travel::GearOut(registry, ship));
	REQUIRE(hosted.Gear(false) == Result::Succeeded);
	second(hosted);
	CHECK(hosted.GearPart().position > 0.0);
	CHECK(hosted.GearPart().position < 1.0);
	Hosted loaded;
	loaded.world.Load(hosted.world.Save());
	for (int wait = 0; wait < 3; ++wait)
	{
		second(loaded);
		second(hosted);
	}
	CHECK(hosted.GearPart().position == 0.0);
	CHECK(loaded.GearPart() == hosted.GearPart());

	// Its pad asked for, and the ship held within the clamp's reach there: not clamped.
	REQUIRE(hosted.Go(kAda, kPhestos) == Result::Succeeded);
	for (int step = 0; step < 60 && !registry.all_of<Dock::Docking>(ship); ++step)
		hosted.Step();
	REQUIRE(registry.all_of<Dock::Docking>(ship));
	const auto stage = [&] { return registry.get<Dock::Docking>(ship).stage; };
	const auto putOn = [&]
	{
		const entt::entity berth = registry.get<Dock::Docking>(ship).berth;
		const auto &at = registry.get<Jettison::Sim::Transform>(berth);
		const double rest =
		    hosted.fleet->Content().dockHulls.at("hull-lone-trader-starter").height * 0.5;
		registry.replace<Jettison::Sim::Transform>(
		    ship, Jettison::Sim::Transform{
		              at.position + at.orientation * glm::dvec3{0.0, rest, 0.0}, at.orientation});
		registry.replace<Jettison::Physics::Velocity>(
		    ship, registry.get<Jettison::Physics::Velocity>(registry.get<Dock::Berth>(berth).platform));
	};
	putOn();
	second(hosted);
	CHECK(stage() == Dock::Stage::Inbound);
	CHECK(hosted.Record().dockedAt.empty());

	// The gear put out, it is.
	REQUIRE(hosted.Gear(true) == Result::Succeeded);
	for (int wait = 0; wait < 5 && stage() != Dock::Stage::Docked; ++wait)
	{
		putOn();
		second(hosted);
	}
	CHECK(stage() == Dock::Stage::Docked);
	CHECK(Travel::GearOut(registry, ship));
}


TEST_CASE(
    "Travel within a station's reach is an approach with no cruise, whoever flies it; past, a cruise")
{
	// Within reach: no cruise and no fuel, the docking fee paid, and the pad the pilot's to land on.
	{
		Hosted hosted{MANIFEST_MOD_DIRECTORY, Cruise::Profiled};
		entt::registry &registry = hosted.world.Registry();
		hosted.Lifted();
		const World::Fuel fuel = hosted.Fuel();
		const std::int64_t before = hosted.Balance();
		REQUIRE(hosted.Go(kAda, kPhestos) == Result::Succeeded);
		CHECK(hosted.Balance() == before - hosted.DockingFee(kPhestos));
		CHECK(hosted.Fuel() == fuel);
		for (int step = 0; step < 10 && hosted.Journey().leg != Leg::Arriving; ++step)
			hosted.Step();
		REQUIRE(hosted.Journey().leg == Leg::Arriving);
		CHECK_FALSE(registry.get<Dock::Docking>(hosted.Ship()).fly);
		CHECK(registry.all_of<Jettison::Sim::Helm>(hosted.Ship()));
	}

	// Within reach with the helm left: the docks fly it in, still with no cruise, so on empty tanks.
	{
		Hosted hosted{MANIFEST_MOD_DIRECTORY, Cruise::Profiled};
		entt::registry &registry = hosted.world.Registry();
		hosted.Lifted();
		REQUIRE(hosted.Helm(false) == Result::Succeeded);
		hosted.Fuel() = {};
		const std::int64_t before = hosted.Balance();
		REQUIRE(hosted.Go(kAda, kPhestos) == Result::Succeeded);
		CHECK(hosted.Balance() == before - hosted.DockingFee(kPhestos));
		CHECK(hosted.Fuel() == World::Fuel{});
		CHECK(hosted.Journey().paid == World::Fuel{});
		REQUIRE(hosted.Journey().leg == Leg::Arriving);
		CHECK(registry.get<Dock::Docking>(hosted.Ship()).fly);
		CHECK(hosted.RunJourney().back() == Leg::Arrived);
	}

	// Further: the helm left as the ship clears, and the journey flown as any other.
	Hosted hosted;
	entt::registry &registry = hosted.world.Registry();
	REQUIRE(hosted.Helm(true) == Result::Succeeded);
	REQUIRE(hosted.Go(kAda, kBriseis) == Result::Succeeded);
	for (std::uint64_t step = 0; step < kJourneySteps && hosted.Journey().leg != Leg::Cruising; ++step)
		hosted.Step();
	CHECK_FALSE(registry.all_of<Jettison::Sim::Helm>(hosted.Ship()));
	CHECK_FALSE(registry.all_of<World::HelmLease>(hosted.Ship()));
	CHECK(hosted.RunJourney().back() == Leg::Arrived);
}


namespace
{
// How far above the hull a ship is let fall onto, between their centres, in metres.
constexpr double kFallHeight = 8.0;
constexpr double kBounceHeight = 1.0;
constexpr int kFallSteps = 60 * 30;

// As long as the docks take, at most, to land a ship or to see one off.
constexpr int kLandingSteps = 60 * 600;
constexpr int kStepsPerSecond = 60;

// The ship's up, in its frame's axes.
glm::vec3 UpOf(const entt::registry &registry, entt::entity ship)
{
	return glm::vec3{
	    registry.get<Jettison::Sim::Transform>(ship).orientation * glm::dvec3{0.0, 1.0, 0.0}};
}


// The helm ship, lifted off its pad, falling at the speed onto what is under it: its velocity along its
// up taken from the base's and set to the speed down, the rest as the base moves (a pad on a station
// that goes round its planet moves a little across), with its flight assist off and the pilot holding
// the helm each second, until physics begins a contact between it and the other, or the pad's where
// none is given, that is not a sensor's, or kFallSteps pass. The speeds it closed at.
std::vector<float> Fall(Hosted &hosted, double speed, entt::entity other = entt::null)
{
	entt::registry &registry = hosted.world.Registry();
	const entt::entity ship = hosted.Ship();
	const glm::vec3 up = UpOf(registry, ship);
	const glm::vec3 base =
	    registry.get<Jettison::Physics::Velocity>(other == entt::null ? ship : other).linear;
	registry.get<Jettison::Physics::Velocity>(ship) = {
	    base - up * glm::dot(base, up) - up * static_cast<float>(speed), {}};
	std::vector<float> closed;
	for (int step = 0; step < kFallSteps && closed.empty(); ++step)
	{
		if (step % kStepsPerSecond == 0)
			REQUIRE(hosted.Fly({"Ship1", {}, {}, false, {}}) == Result::Succeeded);
		else
			hosted.Step();
		for (const Jettison::Physics::ContactEvent &contact : hosted.fleet->Physics().Contacts())
			if (contact.phase == Jettison::Physics::ContactPhase::Began && !contact.sensor &&
			    (other == entt::null ? (contact.first == ship || contact.second == ship)
			                         : (contact.first == ship && contact.second == other) ||
			                               (contact.first == other && contact.second == ship)))
				closed.push_back(contact.speed);
	}
	return closed;
}
} // namespace


TEST_CASE(
    "A landing at 1.5 m/s costs nothing, and one at 6 m/s is billed and the ship held for it at dock")
{
	// Under the safe speed: a contact with the pad, and no bill.
	{
		Hosted hosted;
		hosted.Lifted();
		const std::vector<float> closed = Fall(hosted, 1.5);
		REQUIRE(closed.size() == 1);
		CHECK(closed[0] == doctest::Approx(1.5).epsilon(0.05));
		CHECK_FALSE(hosted.world.Registry().all_of<World::Damage>(hosted.Ship()));
	}

	// 6 m/s: 50 credits a tonne a (m/s)² past 2 m/s, the starter's 20 tonnes, 16,000, held on the ship.
	Hosted hosted;
	entt::registry &registry = hosted.world.Registry();
	const entt::entity ship = hosted.Ship();
	hosted.Lifted();
	const std::vector<float> closed = Fall(hosted, 6.0);
	REQUIRE(closed.size() == 1);
	CHECK(closed[0] == doctest::Approx(6.0).epsilon(0.05));
	const std::int64_t bill = registry.get<World::Damage>(ship).bill;
	CHECK(bill == doctest::Approx(16'000).epsilon(0.1));
	CHECK_FALSE(registry.all_of<World::Arrears>(ship));
	CHECK(bill == Travel::RepairBill(hosted.fleet->Content().tuning.damage, 20'000.0, closed[0]));

	// Saved with the ship, and a bill that is not above 0 refused.
	Hosted loaded;
	loaded.world.Load(hosted.world.Save());
	CHECK(loaded.world.Registry().get<World::Damage>(loaded.Ship()).bill == bill);
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
	registry.get<World::Damage>(ship).bill = 0;
	CHECK_THROWS_WITH_AS(
	    loaded.world.Load(hosted.world.Save()), doctest::Contains("damage bill is not above 0"),
	    Jettison::Serialise::FormatError);
	registry.get<World::Damage>(ship).bill = bill;

	// Docked, the bill is the ship's arrears at the venue, and the company cannot undock it unpaid.
	REQUIRE(hosted.Go(kAda, kPhestos) == Result::Succeeded);
	hosted.SetBalance(0);
	REQUIRE(hosted.Helm(false) == Result::Succeeded);
	REQUIRE(hosted.RunJourney().back() == Leg::Arrived);
	CHECK_FALSE(registry.all_of<World::Damage>(ship));
	REQUIRE(registry.all_of<World::Arrears>(ship));
	CHECK(registry.get<World::Arrears>(ship).owed >= bill);
	CHECK(hosted.Go(kAda, kBriseis) == Result::InsufficientFunds);
	CHECK(registry.all_of<World::Arrears>(ship));
	hosted.SetBalance(1'000'000);
	REQUIRE(hosted.Go(kAda, kBriseis) == Result::Succeeded);
	CHECK(hosted.Balance() <= 1'000'000 - bill);
	CHECK_FALSE(registry.all_of<World::Arrears>(ship));
}


TEST_CASE(
    "Contacts in quick succession are told as one, the fastest's speed and the repairs of them all")
{
	Hosted hosted;
	entt::registry &registry = hosted.world.Registry();
	const entt::entity ship = hosted.Ship();
	hosted.Lifted();

	// Lifted off what it met and let fall on it again.
	const auto again = [&](double speed)
	{
		registry.get<Jettison::Sim::Transform>(ship).position +=
		    glm::dvec3{UpOf(registry, ship)} * kBounceHeight;
		hosted.Step();
		const std::vector<float> closed = Fall(hosted, speed);
		REQUIRE(closed.size() == 1);
		return closed.front();
	};
	REQUIRE(Fall(hosted, 6.0).size() == 1);
	const World::HardContact first = registry.get<World::HardContact>(ship);
	CHECK(first.speed == doctest::Approx(6.0).epsilon(0.05));
	CHECK(first.bill == registry.get<World::Damage>(ship).bill);

	// A hash does not see what is told, so neither does a save.
	const std::uint64_t hash = hosted.world.StateHash();
	registry.remove<World::HardContact>(ship);
	CHECK(hosted.world.StateHash() == hash);
	registry.emplace<World::HardContact>(ship, first);

	(void)again(3.0);
	const World::HardContact both = registry.get<World::HardContact>(ship);
	REQUIRE(
	    static_cast<double>(both.step - first.step) * hosted.world.FixedStep() <
	    Travel::kOneContactSeconds);
	CHECK(both.step > first.step);
	CHECK(both.speed == first.speed);
	CHECK(both.bill > first.bill);
	CHECK(both.bill == registry.get<World::Damage>(ship).bill);

	// After a while, the next is its own.
	for (int step = 0; step < 4 * kStepsPerSecond; ++step)
		hosted.Step();
	(void)again(3.0);
	const World::HardContact later = registry.get<World::HardContact>(ship);
	CHECK(later.speed == doctest::Approx(3.0).epsilon(0.05));
	CHECK(later.bill == registry.get<World::Damage>(ship).bill - both.bill);
}


TEST_CASE("A ship flown into a pad's light pole at 6 m/s is stopped by it, and billed")
{
	Hosted hosted;
	entt::registry &registry = hosted.world.Registry();
	const entt::entity ship = hosted.Ship();
	hosted.Lifted();

	// 8 m from the middle of a pole over the pad's side of it, high over the deck, its belly to it.
	const entt::entity station = hosted.fleet->StationOf(registry, kPhestos);
	const Dock::PlatformLayout &layout =
	    *hosted.fleet->Docks().FindLayout(registry.get<Dock::Platform>(station).layout);
	const Manifest::Content::PadPole pole =
	    Manifest::Content::PadPoles(layout, hosted.fleet->Docks().DefinedBerthClasses()).front();
	const Dock::BerthLayout &pad = layout.berths.at(pole.berth);
	const glm::dvec3 off = glm::conjugate(Dock::BerthOrientation(pad)) * (pole.foot - pad.position);
	const glm::dvec3 back =
	    Dock::BerthOrientation(pad) * glm::dvec3{off.x < 0.0 ? 1.0 : -1.0, 0.0, 0.0};
	const Jettison::Sim::Transform &base = registry.get<Jettison::Sim::Transform>(station);
	Jettison::Sim::Transform place;
	place.position = base.position + base.orientation * (pole.box.centre + back * kFallHeight);
	place.orientation =
	    base.orientation * glm::quat_cast(glm::dmat3{glm::cross(back, pad.heading), back, pad.heading});
	registry.get<Jettison::Sim::Transform>(ship) = place;
	registry.get<Jettison::Physics::Velocity>(ship) = {};
	const std::vector<float> closed = Fall(hosted, 6.0);
	REQUIRE(closed.size() == 1);
	CHECK(closed[0] == doctest::Approx(6.0).epsilon(0.05));
	CHECK(registry.get<World::Damage>(ship).bill == doctest::Approx(16'000).epsilon(0.1));

	// Against its side, and no further after.
	const double stopped = pole.width * 0.5 + 0.9;
	const auto from = [&]
	{
		return glm::dot(
		    Jettison::Sim::ToLocal(
		        registry.get<Jettison::Sim::Transform>(station),
		        registry.get<Jettison::Sim::Transform>(ship).position) -
		        pole.box.centre,
		    back);
	};
	CHECK(from() == doctest::Approx(stopped).epsilon(0.15));
	for (int step = 0; step < kStepsPerSecond; ++step)
		hosted.Step();
	CHECK(from() > stopped * 0.9);
}


TEST_CASE("The docks land the largest hull of its class on each pad, and lift it, and meet no pole")
{
	Hosted hosted;
	entt::registry &registry = hosted.world.Registry();
	Dock::Docks &docks = hosted.fleet->Docks();
	for (const auto &[name, berthClass] : docks.DefinedBerthClasses())
		docks.DefineVehicle(
		    "largest-" + name, {"Largest",
		                        berthClass.largestVehicle.x,
		                        berthClass.largestVehicle.y,
		                        berthClass.largestVehicle.z,
		                        name,
		                        {}});

	std::map<std::string, entt::entity> stations;
	for (const auto [entity, platform] : registry.view<const Dock::Platform>().each())
		stations.emplace(platform.layout, entity);
	REQUIRE(stations.size() == 2);
	for (const auto &[layoutName, station] : stations)
	{
		CAPTURE(layoutName);
		const Dock::PlatformLayout &layout = *docks.FindLayout(layoutName);
		const std::vector<entt::entity> berths = registry.get<Dock::Platform>(station).berths;
		for (std::size_t index = 0; index < berths.size(); ++index)
		{
			if (layout.berths[index].display)
				continue;
			CAPTURE(index);

			// The one berth the docks may give, the rest shown as display berths.
			for (std::size_t other = 0; other < berths.size(); ++other)
				registry.get<Dock::Berth>(berths[other]).display = other != index;

			// From a side of the station by turns, and from over and under it.
			constexpr std::array<glm::dvec3, 4> kFrom{
			    {{2200.0, 500.0, 300.0},
			     {-1800.0, 300.0, 900.0},
			     {400.0, -2000.0, 0.0},
			     {0.0, 1300.0, -1900.0}}};
			const std::string definition = "largest-" + layout.berths[index].berthClass;
			const entt::entity vehicle = registry.create();
			Jettison::Sim::Transform at = registry.get<Jettison::Sim::Transform>(station);
			at.position += at.orientation * kFrom[index % kFrom.size()];
			registry.emplace<Jettison::Sim::Transform>(vehicle, at);
			registry.emplace<Jettison::Sim::InFrame>(
			    vehicle, registry.get<Jettison::Sim::InFrame>(station));
			registry.emplace<Jettison::Physics::LocalFrame>(
			    vehicle, registry.get<Jettison::Physics::OnRails>(station).body);
			Jettison::Physics::Body body{
			    Jettison::Physics::BodyKind::Dynamic, Dock::Docks::VehicleShape(definition), 20000.0f};
			body.continuous = true;
			registry.emplace<Jettison::Physics::Body>(vehicle, body);
			registry.emplace<Jettison::Physics::Velocity>(vehicle);
			registry.emplace<Jettison::Physics::Handling>(vehicle);
			registry.emplace<Jettison::Physics::FlightControls>(
			    vehicle, Jettison::Physics::FlightControls{{}, {}, true, station});
			registry.emplace<Dock::Vehicle>(vehicle, definition);
			registry.emplace<Jettison::Ai::Steered>(vehicle);
			hosted.world.Commands().Push(Dock::RequestBerth{{}, vehicle, station, true});

			// The highest over the pad anything touched it, in metres: the deck it lies on, at most.
			double highest = 0.0;
			const auto until = [&](const auto &done)
			{
				for (int step = 0; step < kLandingSteps && !done(); ++step)
				{
					hosted.Step();
					for (const Jettison::Physics::ContactEvent &contact :
					     hosted.fleet->Physics().Contacts())
						if (contact.first == vehicle || contact.second == vehicle)
							highest = std::max(
							    highest, glm::dot(
							                 Jettison::Sim::ToLocal(
							                     registry.get<Jettison::Sim::Transform>(station),
							                     contact.point) -
							                     layout.berths[index].position,
							                 layout.berths[index].normal));
				}
				return done();
			};
			REQUIRE(until([&] { return Dock::IsDocked(registry, vehicle, station); }));
			CHECK(registry.get<Dock::Docking>(vehicle).berth == berths[index]);
			hosted.world.Commands().Push(Dock::ReleaseBerth{{}, vehicle});
			hosted.Step();
			REQUIRE(until([&] { return !registry.all_of<Dock::Docking>(vehicle); }));
			CHECK_FALSE(registry.all_of<Dock::LetGo>(vehicle));
			CHECK(highest < 0.1);
			registry.destroy(vehicle);
			hosted.Step();
		}
	}
}


TEST_CASE("A ship that rams another's hull at 6 m/s bills both, each to its own owner")
{
	Hosted hosted;
	entt::registry &registry = hosted.world.Registry();
	REQUIRE(
	    hosted.Run(
	        kHost, Company::kProvision, Company::kVersion,
	        Company::Provision{"Bea", "Bea", "Bea Co", "Wren"}) == Result::Succeeded);
	registry.get<World::Principal>(hosted.services.identities.Find(Kind::Principal, "Bea")).npc = true;
	const entt::entity rammed = hosted.services.identities.Find(Kind::Ship, "Ship2");
	const entt::entity ship = hosted.Ship();
	REQUIRE(registry.get<World::Ship>(rammed).companyId == "Company2");
	hosted.Lifted();

	// Over the other's hull, in the same local frame, turned as it is.
	REQUIRE(
	    registry.get<Jettison::Physics::LocalFrame>(rammed).body ==
	    registry.get<Jettison::Physics::LocalFrame>(ship).body);
	Jettison::Sim::Transform place = registry.get<Jettison::Sim::Transform>(rammed);
	place.position += glm::dvec3{UpOf(registry, rammed)} * kFallHeight;
	registry.get<Jettison::Sim::Transform>(ship) = place;
	const std::vector<float> closed = Fall(hosted, 6.0, rammed);
	REQUIRE(closed.size() == 1);

	// Its own bill is the ship's to carry; the docked one's is already its arrears at the venue.
	const std::int64_t bill = registry.get<World::Damage>(ship).bill;
	CHECK(bill == doctest::Approx(16'000).epsilon(0.1));
	CHECK_FALSE(registry.all_of<World::Damage>(rammed));
	REQUIRE(registry.all_of<World::Arrears>(rammed));
	CHECK(registry.get<World::Arrears>(rammed).owed == bill);
	CHECK_FALSE(registry.all_of<World::Arrears>(ship));
}


TEST_CASE("A journey whose cruise the engine refuses fails, its ship left where it is with its cargo")
{
	Hosted hosted;
	entt::registry &registry = hosted.world.Registry();

	// Fixture bootstrap: a tote of furs loaded, and the ship's drive taken out, which the engine's
	// cruise refuses a ship for.
	registry.get<World::Stock>(hosted.services.identities.Find(Kind::Company, "Company1"))
	    .holdings.push_back({std::string{kPhestos}, "ItemFurs", 1, 0});
	REQUIRE(hosted.Load(kPhestos) == Result::Succeeded);
	registry.remove<Space::CruiseDrive>(hosted.Ship());
	const World::Cargo cargo = registry.get<World::Cargo>(hosted.Ship());

	REQUIRE(hosted.Go(kAda, kBriseis) == Result::Succeeded);
	CHECK(hosted.RunJourney() == std::vector<Leg>{Leg::Departing, Leg::Clearing, Leg::Failed});
	CHECK(hosted.Journey().failure == Failure::CruiseRefused);
	CHECK(hosted.Record().dockedAt.empty());
	CHECK(registry.get<World::Cargo>(hosted.Ship()) == cargo);

	// Ended, it gives way to a new journey, back to the pads it left.
	CHECK(hosted.Go(kAda, kPhestos) == Result::Succeeded);
}


TEST_CASE("A ship whose pad the docks will not let go of fails to depart, keeping its dock")
{
	Hosted hosted;
	entt::registry &registry = hosted.world.Registry();

	// Fixture bootstrap: the ship commanded by another company, so the docks refuse its owner's
	// release, as they refused one while cargo crossed the deck until Jettison retired it.
	auto &controlled = registry.get<Jettison::Sim::ControlledBy>(hosted.Ship());
	const Jettison::Sim::Controller owner = controlled.controller;
	controlled.controller = Travel::ControllerOf("Company2");
	REQUIRE(hosted.Go(kAda, kBriseis) == Result::Succeeded);
	CHECK(hosted.Journey().leg == Leg::Failed);
	CHECK(hosted.Journey().failure == Failure::DepartureRefused);
	CHECK(hosted.Record().dockedAt == kPhestos);
	CHECK(registry.get<Dock::Docking>(hosted.Ship()).stage == Dock::Stage::Docked);

	// A failed journey is over, so another may start once the docks let it go.
	registry.get<Jettison::Sim::ControlledBy>(hosted.Ship()).controller = owner;
	CHECK(hosted.Go(kAda, kBriseis) == Result::Succeeded);
	CHECK(hosted.Journey().leg == Leg::Departing);
}


TEST_CASE("A ship whose departure stalled travels back to the pads it left, as saved and as loaded")
{
	for (const bool reloaded : {false, true})
	{
		CAPTURE(reloaded);
		Hosted stalled;
		entt::registry &registry = stalled.world.Registry();
		const entt::entity ship = stalled.Ship();

		// Fixture bootstrap: thrusters too weak to lift the ship a metre off its pad in the docks' half
		// minute, so they let it go.
		auto &handling = registry.get<Jettison::Physics::Handling>(ship);
		const Jettison::Physics::Handling kept = handling;
		handling.forward = handling.reverse = handling.lateral = handling.vertical = 1.0e-4f;
		REQUIRE(stalled.Go(kAda, kBriseis) == Result::Succeeded);
		REQUIRE(stalled.RunJourney() == std::vector<Leg>{Leg::Departing, Leg::Failed});
		REQUIRE(stalled.Journey().failure == Failure::DepartureStalled);
		REQUIRE(registry.all_of<Dock::LetGo>(ship));

		// The docks' marker read only by the journey that waited for the release: a ship free of them
		// clears at once, is charged once, and docks again.
		Hosted loaded;
		if (reloaded)
			loaded.world.Load(stalled.world.Save());
		Hosted &hosted = reloaded ? loaded : stalled;
		hosted.world.Registry().get<Jettison::Physics::Handling>(hosted.Ship()) = kept;
		const std::int64_t before = hosted.Balance();
		REQUIRE(hosted.Go(kAda, kPhestos) == Result::Succeeded);
		CHECK(hosted.Balance() == before - hosted.DockingFee(kPhestos));
		CHECK(hosted.RunJourney() == std::vector<Leg>{Leg::Arriving, Leg::Arrived});
		CHECK(hosted.Record().dockedAt == kPhestos);
		CHECK_FALSE(hosted.world.Registry().all_of<Dock::LetGo>(hosted.Ship()));
	}
}


TEST_CASE("At a station with every pad taken, a ship waits in its queue, cargo aboard, until one frees")
{
	Hosted hosted;
	entt::registry &registry = hosted.world.Registry();
	const Travel::Fleet &fleet = *hosted.fleet;

	// Fixture bootstrap: every pad at Briseis held by a ship of no company's.
	std::vector<entt::entity> parked;
	for (entt::entity pad = fleet.FreePad(registry, kBriseis, "HullLoneTraderStarter");
	     pad != entt::null; pad = fleet.FreePad(registry, kBriseis, "HullLoneTraderStarter"))
	{
		const entt::entity other = registry.create();
		fleet.Park(hosted.world, other, pad, "HullLoneTraderStarter", "Company9");
		parked.push_back(other);
	}
	REQUIRE(parked.size() == 20);

	REQUIRE(hosted.Go(kAda, kBriseis) == Result::Succeeded);
	std::uint64_t step = 0;
	for (; step < kJourneySteps && hosted.Journey().leg != Leg::Arriving; ++step)
		hosted.Step();
	REQUIRE(hosted.Journey().leg == Leg::Arriving);

	// Where its cruise left it off the station, still: nothing flies a ship that waits.
	const entt::entity brine = fleet.StationOf(registry, kBriseis);
	const auto offStation = [&]
	{
		return registry.get<Jettison::Sim::Transform>(hosted.Ship()).position -
		       registry.get<Jettison::Sim::Transform>(brine).position;
	};
	const glm::dvec3 waiting = offStation();
	for (int wait = 0; wait < 600; ++wait)
		hosted.Step();
	CHECK(glm::distance(offStation(), waiting) < 5.0);
	CHECK(registry.get<Dock::Docking>(hosted.Ship()).stage == Dock::Stage::Queued);
	CHECK(hosted.Record().dockedAt.empty());
	CHECK(hosted.Load(kBriseis) == Result::NotDocked);

	// One leaves, and the queue's first takes its pad.
	// One leaves, flying on and out of the way once it has given its pad up, and the queue's first
	// takes the pad.
	hosted.world.Apply(Dock::ReleaseBerth{{}, parked.front(), true});
	while (registry.all_of<Dock::Docking>(parked.front()))
		hosted.Step();
	registry.destroy(parked.front());
	hosted.RunJourney();
	CHECK(hosted.Journey().failure == Failure::None);
	CHECK(hosted.Journey().leg == Leg::Arrived);
	CHECK(hosted.Record().dockedAt == kBriseis);
}


TEST_CASE("A world saved mid-cruise arrives as the one saved does, sending nothing twice")
{
	Hosted hosted;
	REQUIRE(hosted.Go(kAda, kBriseis) == Result::Succeeded);
	while (hosted.Journey().leg != Leg::Cruising)
		hosted.Step();
	for (int step = 0; step < 600; ++step)
		hosted.Step();
	const std::vector<std::byte> saved = hosted.world.Save();

	Hosted loaded;
	loaded.world.Load(saved);
	REQUIRE(loaded.Journey().leg == Leg::Cruising);
	hosted.RunJourney();
	loaded.RunJourney();
	CHECK(loaded.world.Clock().Step() == hosted.world.Clock().Step());
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
	CHECK(loaded.Record().dockedAt == kBriseis);
}


TEST_CASE(
    "On the Manifest mode's manned profile, Phestos to Briseis is days, at 2 g and then 1 g (D-090)")
{
	Hosted hosted{MANIFEST_MOD_DIRECTORY, Cruise::Profiled};
	entt::registry &registry = hosted.world.Registry();
	const Space::CruiseDrive drive = registry.get<Space::CruiseDrive>(hosted.Ship());
	REQUIRE(drive.profile);
	CHECK(drive.profile->boostAcceleration == doctest::Approx(2.0 * kGravity));
	CHECK(drive.profile->boostSeconds == doctest::Approx(4.0 * 3600.0));
	CHECK(drive.profile->sustainedAcceleration == doctest::Approx(kGravity));

	REQUIRE(hosted.Go(kAda, kBriseis) == Result::Succeeded);
	for (std::uint64_t step = 0; step < kJourneySteps && hosted.Journey().leg != Leg::Cruising; ++step)
		hosted.Step();
	REQUIRE(hosted.Journey().leg == Leg::Cruising);
	const Space::Cruising cruising = registry.get<Space::Cruising>(hosted.Ship());
	CHECK(cruising.profile == drive.profile);
	double metres = 0.0;
	for (std::size_t point = 1; point < cruising.course.size(); ++point)
		metres += glm::distance(cruising.course[point], cruising.course[point - 1]);
	const double seconds = static_cast<double>(cruising.arrivalStep - cruising.departureStep) * kStep;

	// It leaves moving along its course as Kaupangr does about the star, and arrives moving as
	// Breidablik does (L37): the profile meets those speeds at its ends, so takes less time than
	// from rest to rest.
	const std::size_t end = cruising.course.size() - 1;
	const Jettison::Transit::EndSpeeds ends{
	    Jettison::Transit::SplitAlong(
	        cruising.departureVelocity, glm::normalize(cruising.course[1] - cruising.course[0]))
	        .along,
	    Jettison::Transit::SplitAlong(
	        cruising.arrivalVelocity, glm::normalize(cruising.course[end] - cruising.course[end - 1]))
	        .along};
	REQUIRE_FALSE(Jettison::Transit::CheckEnds(*drive.profile, metres, ends));
	const double least = Jettison::Transit::Seconds(*drive.profile, metres, ends);
	MESSAGE(
	    "Phestos to Briseis: " << metres / 1.0e9 << " million km in " << seconds / kDay
	                           << " days, leaving at " << ends.start << " m/s along it and arriving at "
	                           << ends.end << " m/s");
	CHECK(ends.start > 0.0);
	CHECK(least < Space::CruiseSeconds(drive, metres));
	CHECK(seconds >= least);
	CHECK(seconds < least + (4.0 * kStep));
	CHECK(seconds > 4.0 * kDay);
	CHECK(seconds < 5.0 * kDay);

	// Its first ten seconds out at 2 g, the star it is carried by still, moving off as it set out.
	const auto place = [&] { return registry.get<Jettison::Sim::Transform>(hosted.Ship()).position; };
	REQUIRE(cruising.carrier == "StarAlba");
	for (int step = 0; step < 600; ++step)
		hosted.Step();
	const glm::dvec3 before = place();
	hosted.Step();
	const glm::dvec3 now = place();
	hosted.Step();
	const glm::dvec3 after = place();
	CHECK(
	    glm::length(((after - now) / kStep) - cruising.departureVelocity) ==
	    doctest::Approx(2.0 * kGravity * 10.0).epsilon(0.05));
	CHECK(
	    glm::length(after - (2.0 * now) + before) / (kStep * kStep) ==
	    doctest::Approx(2.0 * kGravity).epsilon(0.01));

	// And along its course, as the engine places it, 2 g until its boost is spent and 1 g after: less
	// than two hours out, since it leaves already moving, and the boost is spent at the slow ends.
	const auto acceleration = [&](double at)
	{
		const auto covered = [&](double time)
		{ return Jettison::Transit::Covered(*drive.profile, metres, time * least / seconds, ends); };
		return (covered(at + 1.0) - (2.0 * covered(at)) + covered(at - 1.0));
	};
	const Jettison::Transit::EndThrust thrust = Jettison::Transit::Thrust(*drive.profile, metres, ends);
	CHECK(thrust.start.boost < 7200.0);
	CHECK(acceleration(thrust.start.boost - 10.0) == doctest::Approx(2.0 * kGravity).epsilon(1.0e-3));
	CHECK(acceleration(thrust.start.boost + 10.0) == doctest::Approx(kGravity).epsilon(1.0e-3));
	CHECK(acceleration(seconds / 3.0) == doctest::Approx(kGravity).epsilon(1.0e-3));
	CHECK(
	    acceleration(seconds - (thrust.end.boost / 2.0)) ==
	    doctest::Approx(-2.0 * kGravity).epsilon(1.0e-3));
}


TEST_CASE("A world saved mid-cruise on the manned profile flies on as the one saved does")
{
	Hosted hosted{MANIFEST_MOD_DIRECTORY, Cruise::Profiled};
	REQUIRE(hosted.Go(kAda, kBriseis) == Result::Succeeded);
	while (hosted.Journey().leg != Leg::Cruising)
		hosted.Step();
	for (int step = 0; step < 600; ++step)
		hosted.Step();
	const std::vector<std::byte> saved = hosted.world.Save();

	Hosted loaded{MANIFEST_MOD_DIRECTORY, Cruise::Profiled};
	loaded.world.Load(saved);
	REQUIRE(loaded.Journey().leg == Leg::Cruising);
	for (int step = 0; step < 6000; ++step)
	{
		hosted.Step();
		loaded.Step();
	}
	const auto &flown = hosted.world.Registry().get<Space::Cruising>(hosted.Ship());
	CHECK(loaded.world.Registry().get<Space::Cruising>(loaded.Ship()) == flown);
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
}


TEST_CASE("A burn is its mode's profile at the most it sustains, and that acceleration below it")
{
	const Jettison::Transit::MotionProfile manned{19.6133f, 14400.0f, 9.80665f, {}};
	const Jettison::Transit::MotionProfile unmanned{117.6798f, 0.0f, 117.6798f, {}};
	CHECK(Travel::MostMilliG(manned) == 1000);
	CHECK(Travel::MostMilliG(unmanned) == 12000);
	CHECK(Travel::Profile(manned, Travel::kFullThrustBps, 1000) == manned);
	CHECK(
	    Travel::Profile(manned, 2500, 1000) ==
	    Jettison::Transit::MotionProfile{19.6133f, 14400.0f, 9.80665f, 0.25f});
	const auto half = static_cast<float>(0.5 * kGravity);
	CHECK(
	    Travel::Profile(manned, Travel::kFullThrustBps, 500) ==
	    Jettison::Transit::MotionProfile{half, 0.0f, half, {}});
	CHECK(
	    Travel::Profile(unmanned, 100, 12000) ==
	    Jettison::Transit::MotionProfile{117.6798f, 0.0f, 117.6798f, 0.01f});
}


namespace
{
// What a drive thrusts over that many metres from rest to rest, at both ends.
std::vector<Space::CruisePush> FromRest(const Jettison::Transit::MotionProfile &profile, double metres)
{
	const Jettison::Transit::ThrustSeconds each = Jettison::Transit::Thrust(profile, metres);
	return {
	    {profile.boostAcceleration, 2.0 * each.boost},
	    {profile.sustainedAcceleration, 2.0 * each.sustained}};
}
} // namespace


TEST_CASE("A burn's fuel is the plan's: the starter to Briseis at 1 g, all its rates rising above it")
{
	const Manifest::Content::DriveDefinition tuning{
	    "DriveTorch", 29979.0, "ItemFusionPellets", 16.5, 2, 2000.0, {}, {}, {}};
	const auto g = static_cast<float>(kGravity);

	// 27 t, two totes of copper aboard, 396 million km at 1 g: 3,941 km/s.
	const World::Fuel full = Travel::Burned(tuning, FromRest({g, 0.0f, g, {}}, 3.96e11), 27.0);
	CHECK(full.reactionMass == doctest::Approx(3549.0).epsilon(0.002));
	CHECK(full.pellets == doctest::Approx(1.756).epsilon(0.002));

	// Each rounded up to the gram.
	CHECK(full.reactionMass * 1000.0 == std::ceil(full.reactionMass * 1000.0));

	// A share f reaches s = sqrt(f / (2 - f)) of the speed: at 50%, 0.577 of the fuel.
	const World::Fuel half = Travel::Burned(tuning, FromRest({g, 0.0f, g, 0.5f}, 3.96e11), 27.0);
	CHECK(
	    half.reactionMass == doctest::Approx(full.reactionMass * std::sqrt(1.0 / 3.0)).epsilon(0.001));

	// At 2 g the speed change rises as sqrt(2) and the pellets' factor is 4.
	const World::Fuel hard =
	    Travel::Burned(tuning, FromRest({2.0f * g, 0.0f, 2.0f * g, {}}, 3.96e11), 27.0);
	CHECK(hard.reactionMass == doctest::Approx(full.reactionMass * std::sqrt(2.0)).epsilon(0.001));
	CHECK(hard.pellets == doctest::Approx(full.pellets * 4.0 * std::sqrt(2.0)).epsilon(0.002));
	CHECK(Travel::Burned(tuning, FromRest({g, 0.0f, g, {}}, 0.0), 27.0) == World::Fuel{});
}


TEST_CASE("A pulse drive burns whole units of its pellets and no reaction mass")
{
	const Manifest::Content::DriveDefinition pulse{
	    "DrivePulse", std::nullopt, "ItemPulseUnits", 333564.0, 0, 1.0e8, {}, 1.0e8, {}};
	const auto g = static_cast<float>(kGravity);
	constexpr double kUnitKilograms = 100.0;

	// 25,000 t at 0.1 g over 120 million km.
	const Jettison::Transit::MotionProfile tenth{0.1f * g, 0.0f, 0.1f * g, {}};
	const World::Fuel burned = Travel::Burned(pulse, FromRest(tenth, 1.2e11), 25000.0, kUnitKilograms);
	CHECK(burned.reactionMass == 0.0);
	CHECK(burned.pellets > 0.0);
	CHECK(std::fmod(burned.pellets, kUnitKilograms) == 0.0);

	// The same burn by the kilogram is at most a unit less, and no dearer above 1 g: curveExponent 0.
	const World::Fuel byKilogram = Travel::Burned(pulse, FromRest(tenth, 1.2e11), 25000.0);
	CHECK(burned.pellets >= byKilogram.pellets);
	CHECK(burned.pellets < byKilogram.pellets + kUnitKilograms);
	const Jettison::Transit::MotionProfile twice{2.0f * g, 0.0f, 2.0f * g, {}};
	const World::Fuel hard = Travel::Burned(pulse, FromRest(twice, 1.2e11), 25000.0);
	CHECK(hard.pellets == doctest::Approx(byKilogram.pellets * std::sqrt(20.0)).epsilon(0.002));
}


TEST_CASE("A journey flies the burn chosen and takes its leg's fuel from the tanks as it starts")
{
	Hosted hosted{MANIFEST_MOD_DIRECTORY, Cruise::Profiled};
	entt::registry &registry = hosted.world.Registry();
	const Manifest::Content::ContentSet &content = hosted.fleet->Content();
	registry.get<World::Cargo>(hosted.Ship()).lots = {{"ItemCopper", 2}};
	const World::Fuel before = hosted.Fuel();
	CHECK(before == World::Fuel{4000.0, 12.5});
	const Jettison::Transit::MotionProfile mode =
	    *content.drives.at("hull-lone-trader-starter").profile;
	const Jettison::Transit::MotionProfile flown = Travel::Profile(mode, 5000, 1000);
	const World::Fuel burned = hosted.Quote(kBriseis, 5000, 1000).needed;
	MESSAGE(
	    "Phestos to Briseis at 50%, 1 g: " << burned.reactionMass << " kg and " << burned.pellets
	                                       << " kg of pellets");
	CHECK(burned.reactionMass > 1000.0);
	CHECK(burned.pellets > 0.5);

	REQUIRE(hosted.Burn(kBriseis, 5000, 1000) == Result::Succeeded);
	CHECK(registry.get<Space::CruiseDrive>(hosted.Ship()).profile == flown);
	CHECK(hosted.Fuel().reactionMass == before.reactionMass - burned.reactionMass);
	CHECK(hosted.Fuel().pellets == before.pellets - burned.pellets);
	while (hosted.Journey().leg != Leg::Cruising)
		hosted.Step();
	CHECK(registry.get<Space::Cruising>(hosted.Ship()).profile == flown);
}


TEST_CASE("Contracted freight weighs on a journey as the ship's own cargo does, until it is delivered")
{
	Hosted hosted{MANIFEST_MOD_DIRECTORY, Cruise::Profiled};
	entt::registry &registry = hosted.world.Registry();
	const Manifest::Content::ContentSet &content = hosted.fleet->Content();
	REQUIRE(hosted.Refuel(false) == Result::Succeeded);
	const auto tonnes = [&]
	{ return Travel::TonnesAboard(registry, hosted.services.identities, content, hosted.Ship()); };
	World::Cargo &cargo = registry.get<World::Cargo>(hosted.Ship());
	cargo = {};
	const double empty = tonnes();
	cargo.lots = {{"ItemCopper", 4}, {"ItemTin", 4}};
	const double loaded = tonnes();
	REQUIRE(loaded > empty);
	cargo = {};

	World::Freight &copper = registry.emplace<World::Freight>(registry.create());
	copper.itemId = "ItemCopper";
	copper.totes = 5;
	copper.state = World::TenderState::Awarded;
	copper.shipId = registry.get<World::Identity>(hosted.Ship()).id;
	copper.collected = 4;
	World::Freight tins = copper;
	tins.itemId = "ItemTin";
	const entt::entity tin = registry.create();
	registry.emplace<World::Freight>(tin, tins);
	const auto delivered = [&](std::uint64_t totes)
	{
		for (const auto [entity, freight] : registry.view<World::Freight>().each())
			freight.delivered = totes;
	};
	CHECK(tonnes() == loaded);
	delivered(2);
	CHECK(tonnes() == doctest::Approx((empty + loaded) / 2.0));
	delivered(4);
	CHECK(tonnes() == empty);

	// Fuel between what the leg takes with the hold empty and with the freight, its own mass counted.
	const auto least = [&](std::uint64_t totes)
	{
		delivered(totes);
		for (int pass = 0; pass < 20; ++pass)
			hosted.Fuel().reactionMass = hosted.Quote(kBriseis, 5000, 1000).needed.reactionMass;
		return hosted.Fuel().reactionMass;
	};
	const double light = least(4);
	const double heavy = least(0);
	REQUIRE(heavy > light + 1.0);
	hosted.Fuel().reactionMass = (light + heavy) / 2.0;
	CHECK(hosted.Burn(kBriseis, 5000, 1000) == Result::InsufficientFuel);
	delivered(4);
	CHECK(hosted.Burn(kBriseis, 5000, 1000) == Result::Succeeded);
}


TEST_CASE("Travel is refused, writing nothing, for a burn out of bounds or a leg its fuel cannot fly")
{
	Hosted hosted{MANIFEST_MOD_DIRECTORY, Cruise::Profiled};
	for (const auto &[thrustBps, milliG] :
	     {std::pair{0U, 1000U}, {10001U, 1000U}, {10000U, 99U}, {10000U, 1001U}})
	{
		CAPTURE(thrustBps);
		CAPTURE(milliG);
		CHECK(hosted.Burn(kBriseis, thrustBps, milliG) == Result::InvalidQuantity);
	}
	REQUIRE(hosted.Refuel(false) == Result::Succeeded);
	hosted.Fuel().reactionMass = 100.0;
	CHECK(hosted.Burn(kBriseis, 10000, 1000) == Result::InsufficientFuel);
	hosted.Fuel() = {4000.0, 0.1};
	CHECK(hosted.Burn(kBriseis, 10000, 1000) == Result::InsufficientFuel);
	CHECK(hosted.Fuel() == World::Fuel{4000.0, 0.1});
	CHECK_FALSE(hosted.world.Registry().all_of<World::Journey>(hosted.Ship()));
	CHECK(hosted.Record().dockedAt == kPhestos);

	// A slow enough burn flies on what is left.
	hosted.Fuel() = {100.0, 0.1};
	CHECK(hosted.Burn(kBriseis, 10, 100) == Result::Succeeded);
}


TEST_CASE(
    "A journey refuels first: whole totes of reaction mass at the venue's asks, the magazine from the "
    "hold")
{
	Hosted hosted{MANIFEST_MOD_DIRECTORY, Cruise::Profiled};
	entt::registry &registry = hosted.world.Registry();
	World::Cargo &cargo = registry.get<World::Cargo>(hosted.Ship());

	// Tanks with room for 26 totes of 112.5 kg and a magazine for 7.5 kg of a tote aboard.
	const auto start = [&]
	{
		hosted.Fuel() = {1000.0, 5.0};
		cargo = {{{"ItemFusionPellets", 1}}, {}};
	};
	hosted.Fuel() = {1000.0 + (26 * 112.5), 12.5};
	cargo = {{}, {{"ItemFusionPellets", 5.0}}};
	const World::Fuel burned = hosted.Quote(kBriseis, 10000, 1000).needed;
	start();
	const std::int64_t before = hosted.Balance();

	REQUIRE(hosted.Go(kAda, kBriseis) == Result::Succeeded);
	CHECK(hosted.Fuel().reactionMass == doctest::Approx(1000.0 + (26 * 112.5) - burned.reactionMass));
	CHECK(hosted.Fuel().pellets == doctest::Approx(12.5 - burned.pellets));
	CHECK(cargo == World::Cargo{{}, {{"ItemFusionPellets", 5.0}}});

	// Paid for, past the docking fee; nothing of it left in the warehouse.
	CHECK(before - hosted.Balance() > hosted.DockingFee(kBriseis));
	CHECK(
	    std::ranges::none_of(
	        hosted.Stock().holdings,
	        [](const World::Holding &holding) { return holding.itemId == "ItemReactionMass"; }));
}


TEST_CASE("Refuelling buys a tote of pellets for a hold with none, where the venue has them on offer")
{
	Hosted hosted{MANIFEST_MOD_DIRECTORY, Cruise::Profiled};
	entt::registry &registry = hosted.world.Registry();
	REQUIRE(
	    hosted.Run(
	        kHost, Company::kProvision, Company::kVersion,
	        Company::Provision{"Bea", "Bea", "Bea Co", "Kestrel"}) == Result::Succeeded);
	registry.get<World::Stock>(hosted.services.identities.Find(Kind::Company, "Company2")).holdings = {
	    {std::string{kPhestos}, "ItemFusionPellets", 0, 1}};

	// Bea's tote on offer at Phestos, written straight to the book: Place refuses an item Phestos's
	// market does not list, and refuelling buys whatever rests there.
	World::Order offer;
	offer.ownerKind = Kind::Company;
	offer.ownerId = "Company2";
	offer.venueId = kPhestos;
	offer.itemId = "ItemFusionPellets";
	offer.side = World::Side::Sell;
	offer.limit = 1200'000'000;
	offer.totes = 1;
	offer.remaining = 1;
	World::Identities &identities = hosted.services.identities;
	std::string id = identities.MustIssue(Kind::Order);
	offer.sequence = identities.LastIssued(Kind::Order);
	registry.emplace<World::Order>(
	    identities.MustCreate(registry, Kind::Order, std::move(id)), std::move(offer));
	hosted.Fuel().pellets = 2.5;

	REQUIRE(hosted.Go(kAda, kBriseis) == Result::Succeeded);

	// The tote bought, loaded and opened for the 10 kg the magazine had room for.
	CHECK(registry.get<World::Cargo>(hosted.Ship()) == World::Cargo{{}, {{"ItemFusionPellets", 2.5}}});
	CHECK(hosted.Fuel().pellets < 12.5);
	CHECK(hosted.Fuel().pellets > 10.0);
}


TEST_CASE("A ship's owner turns refuelling off, and an account short buys only what it covers")
{
	Hosted hosted{MANIFEST_MOD_DIRECTORY, Cruise::Profiled};
	REQUIRE(hosted.Refuel(false) == Result::Succeeded);
	CHECK(hosted.world.Registry().get<World::Refuel>(hosted.Ship()) == World::Refuel{false});
	hosted.Fuel().reactionMass = 100.0;
	CHECK(hosted.Burn(kBriseis, 10000, 1000) == Result::InsufficientFuel);
	CHECK(hosted.Fuel().reactionMass == 100.0);

	// Back on, with a few totes' credits past the docking fee: it buys them, and the leg is still
	// refused, the credits the journey pays kept back.
	REQUIRE(hosted.Refuel(true) == Result::Succeeded);
	const std::int64_t fee = hosted.DockingFee(kBriseis);
	hosted.SetBalance(fee + 10);
	CHECK(hosted.Burn(kBriseis, 10000, 1000) == Result::InsufficientFuel);
	CHECK(hosted.Fuel().reactionMass > 100.0);
	CHECK(hosted.Fuel().reactionMass < 1000.0);
	CHECK(hosted.Balance() >= fee);
}


// The travel screen's trips against the journeys themselves: each world saved, and each venue in turn
// travelled to from the save.
TEST_CASE("A trip is quoted as Travel answers it: the way, the charges and the fuel, bought or not")
{
	struct Case
	{
		std::string scenario;
		std::int64_t balance{0};
		bool refuels{true};
		double fuelShare{1.0};
		bool insured{false};
		std::uint32_t thrustBps{Travel::kFullThrustBps};
		std::uint32_t accelerationMilliG{Travel::kMilliGPerG};
	};
	std::map<Result, int> seen;
	for (const Case &each :
	     {Case{"trading", 100'000}, Case{"trading", 100'000, false, 0.0},
	      Case{"trading", 50, true, 0.0}, Case{"trading", 100'000, false, 0.02},
	      Case{"trading", 100'000, true, 0.0, false, 500, 100},
	      Case{"trading", 100'000, true, 1.0, false, Travel::kFullThrustBps, 1'000'000},
	      Case{"trading", 100'000, false, 1.0, true}, Case{"stargates", 100'000, false, 1.0, true},
	      Case{"stargates", 100'000}, Case{"stargates", 300, false, 1.0}})
	{
		CAPTURE(each.scenario);
		CAPTURE(each.balance);
		CAPTURE(each.fuelShare);
		Hosted hosted{MANIFEST_MOD_DIRECTORY, Cruise::Profiled, {}, each.scenario};
		hosted.SetBalance(each.balance);
		REQUIRE(hosted.Refuel(each.refuels) == Result::Succeeded);
		hosted.Fuel().reactionMass *= each.fuelShare;
		hosted.Fuel().pellets *= each.fuelShare;
		if (each.insured)
		{
			hosted.world.Registry().get<World::Cargo>(hosted.Ship()).lots = {{"ItemFurs", 4}};
			hosted.world.Registry().emplace<World::Insurance>(hosted.Ship(), World::Insure::Always);
		}
		const std::vector<std::byte> saved = hosted.world.Save();
		const std::uint64_t before = hosted.world.StateHash();
		const std::vector<Travel::Trip> trips = Travel::Trips(
		    hosted.world, hosted.services.identities, *hosted.fleet, kAda,
		    Travel::Travel{"Ship1", {}, each.thrustBps, each.accelerationMilliG});
		CHECK(hosted.world.StateHash() == before);
		CHECK(trips.size() >= 11);
		for (const Travel::Trip &trip : trips)
		{
			CAPTURE(trip.venueId);
			CHECK(trip.venueId != kPhestos);
			CHECK((trip.reach == Travel::Reach::Beyond) == (trip.systemId != "SystemAlba"));
			CHECK((trip.reach == Travel::Reach::Planet) == (trip.planetId == "PlanetPhestos"));
			hosted.world.Load(saved);
			REQUIRE(hosted.Burn(trip.venueId, each.thrustBps, each.accelerationMilliG) == trip.result);
			++seen[trip.result];
			if (trip.result != Result::Succeeded)
				continue;
			CHECK(trip.seconds > 0.0);
			CHECK(trip.gates == hosted.Journey().route);
			CHECK(trip.gates.size() == trip.jumps);
			if (!each.refuels)
				CHECK(
				    hosted.Balance() ==
				    each.balance - trip.charges - (trip.insured ? trip.premium : 0));
			CHECK(trip.insured == each.insured);
			if (trip.jumps == 0)
			{
				CHECK(trip.needed.reactionMass == doctest::Approx(hosted.Journey().paid.reactionMass));
				CHECK(trip.needed.pellets == doctest::Approx(hosted.Journey().paid.pellets));
			}
		}
	}
	CHECK(seen[Result::Succeeded] > 0);
	CHECK(seen[Result::InsufficientFuel] > 0);
	CHECK(seen[Result::InsufficientFunds] > 0);
	CHECK(seen[Result::InvalidQuantity] > 0);

	// Another company's ship is quoted nothing.
	const Hosted hosted;
	CHECK(
	    Travel::Trips(
	        hosted.world, hosted.services.identities, *hosted.fleet, kBea, Travel::Travel{"Ship1", {}})
	        .empty());
}


TEST_CASE(
    "A journey's quoted fuel is what its cruise burns, integrated along the course it flies, within a "
    "hundredth, a save's alike")
{
	struct Case
	{
		std::string_view venueId;
		std::uint32_t thrustBps{0};
		std::uint32_t accelerationMilliG{0};
	};
	constexpr double kTolerance = 0.01;
	for (const Case &each :
	     {Case{kBriseis, 10000, 1000}, Case{kBriseis, 2500, 1000}, Case{kBriseis, 1000, 100},
	      Case{"VenueThingvellir", 10000, 1000}})
	{
		CAPTURE(each.venueId);
		CAPTURE(each.thrustBps);
		CAPTURE(each.accelerationMilliG);
		Hosted hosted{MANIFEST_MOD_DIRECTORY, Cruise::Profiled};
		entt::registry &registry = hosted.world.Registry();
		const Manifest::Content::DriveDefinition &torch =
		    *Manifest::Content::DriveOf(hosted.fleet->Content(), hosted.Record().hullId);
		const World::Fuel full = hosted.Fuel();

		// No one aboard to run out of air: at a tenth of a g it is on its way for over its 30 days.
		registry.remove<World::LifeSupport>(hosted.Ship());
		const World::Fuel quoted =
		    hosted.Quote(each.venueId, each.thrustBps, each.accelerationMilliG).needed;
		REQUIRE(
		    hosted.Burn(each.venueId, each.thrustBps, each.accelerationMilliG) == Result::Succeeded);
		CHECK(hosted.Journey().paid == quoted);
		while (hosted.Journey().leg != Leg::Cruising)
			hosted.Step();

		// Settled as it sets out: what its tanks gave.
		const World::Fuel paid = hosted.Journey().paid;
		CHECK(hosted.Fuel().reactionMass == doctest::Approx(full.reactionMass - paid.reactionMass));
		CHECK(hosted.Fuel().pellets == doctest::Approx(full.pellets - paid.pellets));
		const double tonnes =
		    Travel::TonnesAboard(
		        registry, hosted.services.identities, hosted.fleet->Content(), hosted.Ship()) +
		    ((paid.reactionMass + paid.pellets) / 1000.0);
		const std::vector<std::byte> saved = hosted.world.Save();
		const std::size_t legs = registry.get<Space::Cruising>(hosted.Ship()).course.size() - 1;
		const std::vector<Space::CruisePush> pushes = hosted.FlyCruise();
		const World::Fuel flown = Travel::Burned(torch, pushes, tonnes);
		MESSAGE(
		    each.venueId << " at " << each.thrustBps << " bps, " << each.accelerationMilliG
		                 << " mg: quoted " << quoted.reactionMass << " kg and " << quoted.pellets
		                 << " kg, settled at " << paid.reactionMass << " and " << paid.pellets
		                 << ", flown " << flown.reactionMass << " and " << flown.pellets << ", over "
		                 << legs << " legs");
		CHECK(paid.reactionMass == doctest::Approx(flown.reactionMass).epsilon(kTolerance));
		CHECK(paid.pellets == doctest::Approx(flown.pellets).epsilon(kTolerance));

		// Between planets the minutes spent clearing move the ends little of the way.
		if (each.venueId == kBriseis)
		{
			CHECK(quoted.reactionMass == doctest::Approx(flown.reactionMass).epsilon(kTolerance));
			CHECK(quoted.pellets == doctest::Approx(flown.pellets).epsilon(kTolerance));
		}

		// Loaded as it set out, it is flown to the same places on the same fuel.
		Hosted loaded{MANIFEST_MOD_DIRECTORY, Cruise::Profiled};
		loaded.world.Load(saved);
		CHECK(loaded.Journey().paid == paid);
		const std::vector<Space::CruisePush> again = loaded.FlyCruise();
		CHECK(
		    std::ranges::equal(
		        again, pushes, [](const Space::CruisePush &one, const Space::CruisePush &other)
		        { return one.acceleration == other.acceleration && one.seconds == other.seconds; }));
		CHECK(loaded.Fuel() == hosted.Fuel());
	}
}


TEST_CASE("A ship told it had the fuel flies on what is in its tanks where its course settles longer")
{
	Hosted hosted{MANIFEST_MOD_DIRECTORY, Cruise::Profiled};
	REQUIRE(hosted.Refuel(false) == Result::Succeeded);

	// Fuel for the leg, its own mass counted, and 20 kg.
	constexpr double kHeld = 20.0;
	for (int pass = 0; pass < 20; ++pass)
		hosted.Fuel().reactionMass = hosted.Quote(kBriseis, 1000, 1000).needed.reactionMass + kHeld;
	REQUIRE(hosted.Burn(kBriseis, 1000, 1000) == Result::Succeeded);
	CHECK(hosted.Fuel().reactionMass == doctest::Approx(kHeld));

	// Fixture bootstrap: admission's baseline moved as by a course that settles 50 kg longer.
	hosted.world.Registry().get<World::Journey>(hosted.Ship()).paid.reactionMass -= 50.0;
	const World::Fuel paid = hosted.Journey().paid;
	while (hosted.Journey().leg == Leg::Departing || hosted.Journey().leg == Leg::Clearing)
		hosted.Step();
	CHECK(hosted.Journey().leg == Leg::Cruising);
	CHECK(hosted.Fuel().reactionMass == 0.0);
	CHECK(hosted.Journey().paid.reactionMass == doctest::Approx(paid.reactionMass + kHeld));
}


TEST_CASE("A ship on the power law burns nothing")
{
	Hosted hosted;
	const World::Fuel full = hosted.Fuel();
	REQUIRE(hosted.Burn(kBriseis, 2500, 500) == Result::Succeeded);
	CHECK(hosted.Fuel() == full);
	CHECK_FALSE(hosted.world.Registry().get<Space::CruiseDrive>(hosted.Ship()).profile);
}


TEST_CASE("The compact single-seat takes a skiff pad too")
{
	Hosted hosted;
	const entt::registry &registry = hosted.world.Registry();
	const entt::entity pad = hosted.fleet->FreePad(registry, kPhestos, "HullCompactSingle");
	REQUIRE(pad != entt::null);
	CHECK(registry.get<Dock::Berth>(pad).berthClass == "skiff");

	// The long-haul trader, a frigate, only a destroyer pad.
	CHECK(
	    registry.get<Dock::Berth>(hosted.fleet->FreePad(registry, kPhestos, "HullTraderLongHaul"))
	        .berthClass == "destroyer");
}


TEST_CASE("A journey from the pack is the one from the directory, step for step")
{
	Hosted directory;
	Hosted pack{MANIFEST_MOD_PACK};
	REQUIRE(directory.world.StateHash() == pack.world.StateHash());
	REQUIRE(directory.Go(kAda, kBriseis) == Result::Succeeded);
	REQUIRE(pack.Go(kAda, kBriseis) == Result::Succeeded);
	directory.RunJourney();
	pack.RunJourney();
	CHECK(pack.world.Clock().Step() == directory.world.Clock().Step());
	CHECK(pack.world.StateHash() == directory.world.StateHash());
}


namespace
{
// Ada's starter on the pulse drive, on the Manifest mode's profile: its burn a tenth of the cruise at
// 0.5 g, Phestos to Briseis.
struct Pulse : Hosted
{
	explicit Pulse(std::vector<std::filesystem::path> overlays = {MANIFEST_PULSE_OVERLAY})
	    : Hosted{MANIFEST_MOD_DIRECTORY, Cruise::Profiled, std::move(overlays)}
	{
	}


	Result Send(bool override = false)
	{
		return Run(
		    kAda, Travel::kTravel, Travel::kVersion,
		    Travel::Travel{"Ship1", std::string{kBriseis}, 1000, 500, override});
	}


	// Stepped until the journey's leg is the one given.
	void StepTo(Leg leg)
	{
		for (std::uint64_t step = 0; step < kJourneySteps && Journey().leg != leg; ++step)
			Step();
		REQUIRE(Journey().leg == leg);
	}


	World::Journey &Journey()
	{
		return world.Registry().get<World::Journey>(Ship());
	}
};
} // namespace


TEST_CASE(
    "A pulse ship's journey keeps its spheres, crossing each end's ball and burning its own metres")
{
	Pulse hosted;
	entt::registry &registry = hosted.world.Registry();
	REQUIRE(hosted.Record().hullId == "HullLoneTraderStarter");
	REQUIRE(
	    Manifest::Content::DriveOf(hosted.fleet->Content(), "HullLoneTraderStarter")->driveId ==
	    "DrivePulse");
	const World::Fuel full = hosted.Fuel();
	REQUIRE(hosted.Send() == Result::Succeeded);

	// Each end's ball, Phestos's and Briseis's, 180,000 km, its yards' orbit and 100,000 km, and the
	// highport's 12,000 km out to it; a sphere above each planet and about each of its six stations.
	const Space::CruiseDrive &drive = registry.get<Space::CruiseDrive>(hosted.Ship());
	CHECK(drive.departureClearance == 1.92e8);
	CHECK(drive.arrivalClearance == 1.92e8);
	CHECK(drive.keepouts.size() == 14);
	CHECK(drive.keepouts.front() == Space::Keepout{"PlanetPhestos", 6.371e6 + 1.0e8});

	// Admission paid whole units of 100 kg, and no reaction mass.
	const World::Fuel admitted = hosted.Journey().paid;
	CHECK(admitted.reactionMass == 0.0);
	CHECK(std::fmod(admitted.pellets, 100.0) == 0.0);
	CHECK(hosted.Fuel().pellets == full.pellets - admitted.pellets);

	// Followed through undocking and clearing to the cruise; there, settled again from where it
	// cleared to, a course a little longer or shorter charged or refunded.
	hosted.StepTo(Leg::Cruising);
	const Space::Cruising &cruising = registry.get<Space::Cruising>(hosted.Ship());
	CHECK(glm::length(cruising.departureVelocity) > 2.0e4);
	CHECK(cruising.departureClearance >= 1.92e8);
	CHECK(cruising.arrivalClearance >= 1.92e8);
	const World::Fuel paid = hosted.Journey().paid;
	CHECK(hosted.Fuel().pellets == doctest::Approx(full.pellets - paid.pellets));
	CHECK(std::fabs(paid.pellets - admitted.pellets) <= 200.0);

	MESSAGE(
	    "Phestos to Briseis on the pulse drive at a tenth: "
	    << static_cast<double>(cruising.arrivalStep - cruising.departureStep) * kStep / kDay
	    << " days, " << Jettison::Transit::Length(cruising.course) / 1.0e9 << " million km, "
	    << paid.pellets / 100.0 << " units");

	// Its fuel what the drive thrusts of the course it flies, the crossings' none, in whole units.
	const Manifest::Content::DriveDefinition &pulse =
	    *Manifest::Content::DriveOf(hosted.fleet->Content(), "HullLoneTraderStarter");
	const double tonnes =
	    Travel::TonnesAboard(
	        registry, hosted.services.identities, hosted.fleet->Content(), hosted.Ship()) +
	    (paid.pellets / 1000.0);
	const World::Fuel flown = Travel::Burned(pulse, hosted.FlyCruise(), tonnes);
	CHECK(paid.pellets >= flown.pellets * 0.99);
	CHECK(paid.pellets <= (flown.pellets * 1.01) + 100.0);
}


TEST_CASE(
    "A pulse ship's journey goes round a populated moon neither end lies near, overriding or not, and "
    "is "
    "fined for its ends alone")
{
	constexpr double kSphere = 1.7e6 + 1.0e8;
	const Space::Keepout moon{"MoonTephra", kSphere};
	for (const auto &[override, kept] :
	     {std::pair{false, true}, {false, false}, {true, true}, {true, false}})
	{
		CAPTURE(override);
		CAPTURE(kept);
		Pulse hosted{{MANIFEST_PULSE_OVERLAY, MANIFEST_MOON_OVERLAY}};
		entt::registry &registry = hosted.world.Registry();
		hosted.SetBalance(1'000'000);
		const entt::entity region = hosted.services.identities.Find(Kind::Region, "RegionTephra");
		REQUIRE(region != entt::null);
		REQUIRE(hosted.Send(override) == Result::Succeeded);
		Space::CruiseDrive &drive = registry.get<Space::CruiseDrive>(hosted.Ship());
		CHECK(std::ranges::count(drive.keepouts, moon) == 1);
		CHECK(drive.keepouts.size() == (override ? 1 : 15));

		// The override's fine is its ends' fourteen spheres', and the moon's people are unharmed.
		CHECK(hosted.Journey().fine == (override ? 2800 : 0));
		CHECK(registry.get<World::Region>(region).health > 99.0);

		// Flown a day out, its drive thrusting throughout but for a crossing; without the moon's sphere
		// to keep from, it would thrust within it.
		if (!kept)
			std::erase(drive.keepouts, moon);
		hosted.StepTo(Leg::Cruising);
		const std::uint64_t departed = registry.get<Space::Cruising>(hosted.Ship()).departureStep;
		const Space::StarSystem &system = hosted.fleet->Content().systems.front();
		const auto tephra = static_cast<std::size_t>(system.Find("MoonTephra"));
		double nearest = std::numeric_limits<double>::infinity();
		for (std::uint64_t minute = 1; minute < std::uint64_t{24} * 60; ++minute)
		{
			const std::uint64_t at = departed + (minute * 60 * 60);
			while (hosted.world.Clock().Step() < at)
				hosted.world.FastForward(at);
			nearest = std::min(
			    nearest, glm::distance(
			                 registry.get<Jettison::Sim::Transform>(hosted.Ship()).position,
			                 Space::EvaluateBody(system, tephra, hosted.world.Clock().Now())));
		}
		MESSAGE("Past Tephra: " << nearest / 1000.0 << " km off it");
		CHECK((nearest >= kSphere) == kept);
	}
}


TEST_CASE("A pulse ship's cruise settles the fuel admission paid against its course, both ways")
{
	for (const double shift : {300.0, -300.0})
	{
		CAPTURE(shift);
		Pulse hosted;
		REQUIRE(hosted.Send() == Result::Succeeded);
		hosted.StepTo(Leg::Clearing);

		// Fixture bootstrap: admission's baseline moved by three units, as a course that settles that
		// much shorter, refunded, or longer, charged.
		hosted.Journey().paid.pellets += shift;
		const World::Fuel before = hosted.Fuel();
		const World::Fuel baseline = hosted.Journey().paid;
		hosted.StepTo(Leg::Cruising);
		const World::Fuel paid = hosted.Journey().paid;
		CHECK(
		    hosted.Fuel().pellets ==
		    doctest::Approx(before.pellets - (paid.pellets - baseline.pellets)));
		if (shift > 0.0)
			CHECK(hosted.Fuel().pellets > before.pellets);
		else
			CHECK(hosted.Fuel().pellets < before.pellets);
	}
}


TEST_CASE(
    "A pulse ship saved undocking or clearing goes on as the unsaved run does, and as another load")
{
	for (const Leg saved : {Leg::Departing, Leg::Clearing})
	{
		CAPTURE(static_cast<int>(saved));
		Pulse hosted;
		REQUIRE(hosted.Send() == Result::Succeeded);
		if (saved != Leg::Departing)
			hosted.StepTo(saved);
		const std::vector<std::byte> save = hosted.world.Save();
		Pulse loaded;
		loaded.world.Load(save);
		hosted.StepTo(Leg::Cruising);
		loaded.StepTo(Leg::Cruising);

		// A load makes the bodies again without the contacts Jolt warm-starts from, so the cruise
		// begins on the unsaved run's step with its fuel, not to the bit; a second load of the save
		// steps on to the same bytes as the first.
		const auto cruise = [](Pulse &pulse)
		{ return pulse.world.Registry().get<Space::Cruising>(pulse.Ship()); };
		CHECK(cruise(loaded).departureStep == cruise(hosted).departureStep);
		CHECK(cruise(loaded).arrivalStep == cruise(hosted).arrivalStep);
		CHECK(loaded.Journey().paid.pellets == doctest::Approx(hosted.Journey().paid.pellets));
		CHECK(loaded.Fuel().pellets == doctest::Approx(hosted.Fuel().pellets));

		// The fare as the unsaved run has it: every account's balance, the company's and the
		// destination's included, by entity, which a load keeps.
		const auto balances = [](Pulse &pulse)
		{
			std::vector<std::pair<entt::entity, std::int64_t>> all;
			for (const auto [entity, account] : pulse.world.Registry().view<World::Account>().each())
				all.emplace_back(entity, account.balance);
			std::ranges::sort(all);
			return all;
		};
		CHECK(balances(loaded) == balances(hosted));
		Pulse again;
		again.world.Load(save);
		again.StepTo(Leg::Cruising);
		CHECK(again.world.Save() == loaded.world.Save());
	}
}


TEST_CASE(
    "An override's fine is paid and the licence kept, or owed and the licence lost till it is paid")
{
	const std::string authority = "OrganisationAlbaPortAuthority";
	const auto apply = [&](Pulse &on)
	{ return on.Run(kAda, Company::kApply, Company::kVersion, Company::Apply{authority}); };
	const auto override = [](Pulse &on)
	{
		return on.Run(
		    kAda, Travel::kTravel, Travel::kVersion,
		    Travel::Travel{"Ship1", std::string{kBriseis}, 1000, 500, true});
	};
	const auto company = [](Pulse &on)
	{ return on.services.identities.Find(Kind::Company, "Company1"); };
	constexpr std::int64_t kFine = 2800;

	// With the docking fee and the fine to the credit, it pays both and owes nothing.
	Pulse paying;
	paying.SetBalance(1'000'000);
	REQUIRE(apply(paying) == Result::Succeeded);
	paying.SetBalance(paying.DockingFee(kBriseis) + kFine);
	REQUIRE(override(paying) == Result::Succeeded);
	CHECK(paying.Balance() == 0);
	CHECK(paying.Journey().fine == kFine);
	CHECK_FALSE(paying.world.Registry().all_of<World::Debts>(company(paying)));
	CHECK(
	    paying.world.Registry().get<World::SocialScore>(company(paying)).marks ==
	    std::vector<World::Mark>{
	        {World::Conduct::Override, -40, paying.Journey().started, std::string{kBriseis}}});
	CHECK(
	    paying.world.Registry().get<World::Licences>(company(paying)).polities ==
	    std::vector{authority});

	// Short of the docking fee, it is still refused; short of the fine, it flies, pays the 1,000 it has
	// left and owes the rest, the Authority among those it owes, whose licence it loses.
	Pulse hosted;
	entt::registry &registry = hosted.world.Registry();
	hosted.SetBalance(1'000'000);
	REQUIRE(apply(hosted) == Result::Succeeded);
	const std::int64_t fee = hosted.DockingFee(kBriseis);
	hosted.SetBalance(fee - 1);
	CHECK(override(hosted) == Result::InsufficientFunds);
	hosted.SetBalance(fee + 1000);
	REQUIRE(override(hosted) == Result::Succeeded);
	CHECK(hosted.Balance() == 0);
	CHECK(hosted.Journey().fine == kFine);
	std::int64_t owed = 0;
	for (const World::Debt &debt : registry.get<World::Debts>(company(hosted)).debts)
		owed += debt.owed;
	CHECK(owed == kFine - 1000);
	CHECK_FALSE(registry.all_of<World::Licences>(company(hosted)));

	// With the licence's fee but the fine still owed, none; as the hour ends in flight it is paid, and
	// the Authority licenses it again.
	hosted.SetBalance(1'000'000);
	CHECK(apply(hosted) == Result::InsufficientFunds);
	constexpr std::uint64_t kHour = std::uint64_t{60} * 3600;
	Manifest::Host::ForwardTo(hosted.world, kHour);
	CHECK(hosted.Balance() == 1'000'000 - owed);
	CHECK_FALSE(registry.all_of<World::Debts>(company(hosted)));
	CHECK(apply(hosted) == Result::Succeeded);
}


namespace
{
// The principal of the organisation governing the region set to Ada, whom it then answers to.
void GovernedByAda(Pulse &hosted, std::string_view regionId)
{
	entt::registry &registry = hosted.world.Registry();
	const World::Region &region = registry.get<const World::Region>(
	    hosted.services.identities.Require(Kind::Region, std::string{regionId}));
	registry
	    .get<World::Organisation>(
	        hosted.services.identities.Require(Kind::Organisation, region.governorId))
	    .principalId = "Ada";
}
} // namespace


TEST_CASE("A player governor sets what its region fines an override, within the tuning's bounds")
{
	const std::string vale = "RegionPhestosVale";
	Pulse hosted;
	const auto set = [&](const std::string &region, int bps)
	{ return hosted.Run(kAda, Travel::kSetFines, Travel::kVersion, Travel::SetFines{region, bps}); };
	const int most = hosted.fleet->Content().tuning.fines.overrideMaxBps;
	const auto fineOf = [&](Pulse &on, int bps)
	{
		GovernedByAda(on, vale);
		REQUIRE(
		    on.Run(kAda, Travel::kSetFines, Travel::kVersion, Travel::SetFines{vale, bps}) ==
		    Result::Succeeded);
		on.SetBalance(1'000'000);
		REQUIRE(
		    on.Run(
		        kAda, Travel::kTravel, Travel::kVersion,
		        Travel::Travel{"Ship1", std::string{kBriseis}, 1000, 500, true}) == Result::Succeeded);
		return on.world.Registry().get<World::Journey>(on.Ship()).fine;
	};

	// Not a region, and a region the AI runs, are refused; so are a fine below nothing and one past the
	// tuning's most, and none of them writes.
	CHECK(set("RegionNowhere", 0) == Result::UnknownTarget);
	CHECK(set(vale, 0) == Result::NotAuthorised);
	GovernedByAda(hosted, vale);
	CHECK(set(vale, -1) == Result::InvalidQuantity);
	CHECK(set(vale, most + 1) == Result::RateTooHigh);
	CHECK_FALSE(hosted.world.Registry().all_of<World::Fines>(
	    hosted.services.identities.Require(Kind::Region, vale)));

	// Each of the five regions on Phestos is owed a fifth of its sphere's 200 credits, 40: its
	// governor's rate scales that share alone, from nothing to the most, and 10,000 is the tuning's
	// own.
	constexpr std::int64_t kWhole = 2800;
	constexpr std::int64_t kShare = 40;
	REQUIRE(most > World::kDefaultFineBps);
	Pulse nothing;
	CHECK(fineOf(nothing, 0) == kWhole - kShare);
	Pulse tuned;
	CHECK(fineOf(tuned, World::kDefaultFineBps) == kWhole);
	Pulse dearest;
	CHECK(
	    fineOf(dearest, most) ==
	    kWhole + kShare * (most - World::kDefaultFineBps) / World::kDefaultFineBps);

	// Each fine owed is as the rate was when it was made, and the rate survives a save.
	Pulse loaded;
	loaded.world.Load(dearest.world.Save());
	CHECK(
	    loaded.world.Registry()
	        .get<const World::Fines>(loaded.services.identities.Require(Kind::Region, vale))
	        .overrideBps == most);
	CHECK(loaded.world.StateHash() == dearest.world.StateHash());
}


TEST_CASE("A player governor forgives what a company owes its region of its fines, and it is kept")
{
	const std::string vale = "RegionPhestosVale";
	Pulse hosted;
	entt::registry &registry = hosted.world.Registry();
	const auto forgive = [&](const std::string &region, const std::string &company)
	{ return hosted.Run(kAda, Travel::kForgive, Travel::kVersion, Travel::Forgive{region, company}); };
	const auto owedTo = [&](const std::string &region)
	{
		std::int64_t owed = 0;
		if (const auto *pDebts = registry.try_get<const World::Debts>(
		        hosted.services.identities.Require(Kind::Company, "Company1")))
			for (const World::Debt &debt : pDebts->debts)
				if (debt.id == region)
					owed += debt.owed;
		return owed;
	};

	// A fine the company cannot pay, past the docking fee, is owed to every region on the two planets.
	GovernedByAda(hosted, vale);
	REQUIRE(
	    hosted.Run(
	        kAda, Travel::kSetFines, Travel::kVersion,
	        Travel::SetFines{vale, hosted.fleet->Content().tuning.fines.overrideMaxBps}) ==
	    Result::Succeeded);
	hosted.SetBalance(hosted.DockingFee(kBriseis));
	REQUIRE(
	    hosted.Run(
	        kAda, Travel::kTravel, Travel::kVersion,
	        Travel::Travel{"Ship1", std::string{kBriseis}, 1000, 500, true}) == Result::Succeeded);
	const std::int64_t owed = owedTo(vale);
	REQUIRE(owed > 0);
	const std::int64_t others = owedTo("RegionPhestosDeeps");
	REQUIRE(others > 0);

	// The debt is on the region's view to its governor and the Administrator alone.
	const auto view = [&](const Actor &actor)
	{
		const Manifest::Query::Snapshot snapshot =
		    Manifest::Query::Observe(hosted.world, hosted.services.identities, actor);
		const auto found =
		    std::ranges::find(snapshot.regions, vale, &Manifest::Query::RegionView::regionId);
		REQUIRE(found != snapshot.regions.end());
		return *found;
	};
	const std::vector<Manifest::Query::FineOwed> debt{{"Company1", owed}};
	CHECK(view(kAda).owed == debt);
	CHECK(view(kHost).owed == debt);
	CHECK(view(kBea).owed.empty());
	CHECK(view(kBea).pardons.empty());

	// Another region's debt, a company that owes nothing and a region that is no one's are refused.
	CHECK(forgive("RegionNowhere", "Company1") == Result::UnknownTarget);
	CHECK(forgive(vale, "CompanyNobody") == Result::UnknownTarget);
	CHECK(forgive("RegionPhestosDeeps", "Company1") == Result::NotAuthorised);
	CHECK(owedTo(vale) == owed);

	// Forgiven whole, it is off the company's debts and on the region's record, and the others stay.
	REQUIRE(forgive(vale, "Company1") == Result::Succeeded);
	CHECK(owedTo(vale) == 0);
	CHECK(owedTo("RegionPhestosDeeps") == others);
	const World::Fines &fines =
	    registry.get<const World::Fines>(hosted.services.identities.Require(Kind::Region, vale));
	REQUIRE(fines.pardons.size() == 1);
	CHECK(fines.pardons.front().companyId == "Company1");
	CHECK(fines.pardons.front().credits == owed);
	CHECK(forgive(vale, "Company1") == Result::UnknownTarget);

	// Off every view, and the pardon public.
	for (const Actor &actor : {kAda, kHost, kBea})
	{
		const Manifest::Query::RegionView seen = view(actor);
		CHECK(seen.owed.empty());
		CHECK(seen.pardons == fines.pardons);
	}

	Pulse loaded;
	loaded.world.Load(hosted.world.Save());
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
}


TEST_CASE("A save whose region fines less than nothing, or forgives nothing, is refused")
{
	Pulse hosted;
	const entt::entity region = hosted.services.identities.Require(Kind::Region, "RegionPhestosVale");
	World::Fines &fines = hosted.world.Registry().emplace<World::Fines>(region);
	fines.overrideBps = -1;
	Pulse loaded;
	CHECK_THROWS_WITH_AS(
	    loaded.world.Load(hosted.world.Save()),
	    doctest::Contains("a region's fine is less than nothing"), Jettison::Serialise::FormatError);
	fines.overrideBps = World::kDefaultFineBps;
	fines.pardons.push_back({"Company1", 0, 0});
	CHECK_THROWS_WITH_AS(
	    loaded.world.Load(hosted.world.Save()), doctest::Contains("a fine forgiven is not above 0"),
	    Jettison::Serialise::FormatError);
}


TEST_CASE("A save whose journey paid less than nothing is refused")
{
	Pulse hosted;
	REQUIRE(hosted.Send() == Result::Succeeded);
	hosted.Journey().paid.pellets = -1.0;
	Pulse loaded;
	CHECK_THROWS_WITH_AS(
	    loaded.world.Load(hosted.world.Save()),
	    doctest::Contains("a journey's fuel paid is less than nothing"),
	    Jettison::Serialise::FormatError);
	hosted.Journey().paid.pellets = 0.0;
	hosted.Journey().rescueFee = -1;
	CHECK_THROWS_WITH_AS(
	    loaded.world.Load(hosted.world.Save()),
	    doctest::Contains("a journey's fine, fares, docking fee or rescue's is less than nothing"),
	    Jettison::Serialise::FormatError);
}
