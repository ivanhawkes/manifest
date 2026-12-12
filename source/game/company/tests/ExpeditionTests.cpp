#include "TestHelpers.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <jettison/host/Session.h>
#include <jettison/sim/SimWorld.h>
#include <jettison/sim/Snapshot.h>
#include <jettison/transit/Link.h>

#include <manifest/company/Company.h>
#include <manifest/content/Content.h>
#include <manifest/host/Start.h>
#include <manifest/space/Cruise.h>
#include <manifest/space/Gates.h>
#include <manifest/space/Routes.h>
#include <manifest/world/Periods.h>
#include <manifest/world/State.h>
#include <manifest/world/World.h>

using Manifest::Command::Actor;
using Manifest::Command::ActorKind;
using Manifest::Command::Receipt;
using Manifest::Command::Result;
using Manifest::World::ExpeditionPhase;
using Manifest::World::Kind;
namespace Company = Manifest::Company;
namespace Content = Manifest::Content;
namespace Space = Manifest::Space;
namespace World = Manifest::World;

namespace
{
const Actor kHost{ActorKind::Administrator, "Host"};
const Actor kAda{ActorKind::Principal, "Ada"};
const Actor kBea{ActorKind::Principal, "Bea"};

// The stargates world's gate sites no lane ends at: Ariadne's in Tiryns, its origin gate built from
// Bifrost, and Zelia's in Undina, sqrt(116) light years away.
constexpr std::string_view kOrigin = "VenueBifrost";
constexpr std::string_view kOriginSystem = "SystemTiryns";
constexpr std::string_view kOriginGate = "GateAriadneFrontier";
constexpr std::string_view kTarget = "SystemUndina";
constexpr std::string_view kTargetGate = "GateZeliaFrontier";
const double kLightYears = std::sqrt(116.0);

constexpr std::int64_t kWealth = 10'000'000;
constexpr std::uint64_t kHour = 3'600'000;


// The stargates scenario as the host starts it, each player provisioned in order, so the n-th's
// company is Company<n> and ship Ship<n>, as rich as kWealth.
struct Hosted
{
	std::unique_ptr<Jettison::Host::Session> session;
	Jettison::Sim::SimWorld &world{session->World()};
	Manifest::Host::Services services{Manifest::Host::HostedServices(*session)};


	explicit Hosted(std::vector<std::string> players = {"Ada", "Bea"})
	    : session{Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "stargates"})}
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
		world.Step();
		const auto completed = services.requests.Outcome(actor, submitted.sequence);
		REQUIRE(completed);
		return completed->result;
	}


	Result Observe(std::uint64_t milliseconds)
	{
		return Run(kHost, Company::kObserveRunning, Company::ObserveRunning{milliseconds});
	}


	Result Fund(
	    const Actor &actor = kAda, const std::string &companyId = "Company1",
	    std::string_view venueId = kOrigin, std::string_view jumpPoint = kOriginGate,
	    std::string_view targetSystemId = kTarget, std::string_view targetJumpPoint = kTargetGate)
	{
		return Run(
		    actor, Company::kFundExpedition,
		    Company::FundExpedition{
		        companyId, std::string{venueId}, std::string{jumpPoint}, std::string{targetSystemId},
		        std::string{targetJumpPoint}});
	}


	Result Launch(const Actor &actor = kAda)
	{
		return Run(actor, Company::kLaunchExpedition, Company::LaunchExpedition{"Expedition1"});
	}


	// Passes the steps before the one given, fast-forwarding where the world is quiet.
	void PassTo(std::uint64_t until)
	{
		while (world.Clock().Step() < until)
			if (world.FastForward(until) == 0)
				world.Step();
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


	World::Expedition &Expedition()
	{
		return world.Registry().get<World::Expedition>(Find(Kind::Expedition, "Expedition1"));
	}


	std::size_t Links() const
	{
		return world.Registry().view<const Jettison::Transit::Link>().size();
	}


	std::size_t SystemIndex(std::string_view systemId) const
	{
		return static_cast<std::size_t>(Contents().galaxy.Find(systemId));
	}


	// Fixture bootstrap: Ada's ship docked at the origin with the equipment aboard as it delivers it,
	// then back where it was.
	Result Deliver()
	{
		World::Ship &ship = world.Registry().get<World::Ship>(Find(Kind::Ship, "Ship1"));
		const std::string was = ship.dockedAt;
		ship.dockedAt = kOrigin;
		World::Cargo &cargo = world.Registry().get<World::Cargo>(Find(Kind::Ship, "Ship1"));
		cargo.lots.clear();
		for (const Content::ItemTotes &good : Contents().tuning.expeditions.inputs)
			cargo.lots.push_back({good.itemId, good.totes});
		std::ranges::sort(cargo.lots, {}, &World::Lot::itemId);
		const Result result = Run(
		    kAda, Company::kDeliverExpedition, Company::DeliverExpedition{"Expedition1", "Ship1"});
		world.Registry().get<World::Ship>(Find(Kind::Ship, "Ship1")).dockedAt = was;
		return result;
	}


	// Funded, equipped and its origin gate worked, ready to launch.
	void Prepare()
	{
		REQUIRE(Fund() == Result::Succeeded);
		REQUIRE(Deliver() == Result::Succeeded);
		Work();
	}


	// Through the days its origin gate is worked.
	void Work()
	{
		const World::Periods periods =
		    World::PeriodsOf(world.FixedStep(), Contents().tuning.economy.intervalSeconds);
		PassTo(Expedition().begun + (periods.daySteps * Contents().tuning.expeditions.workDays));
	}


	// The route from the origin gate site to the target's, each crossing between two places a
	// thousand seconds.
	std::optional<Space::Route> Route(bool links = true) const
	{
		const Space::CrossingCost crossing = [](std::size_t, std::string_view, std::string_view)
		{ return 1000.0; };
		const Space::Place from{SystemIndex(kOriginSystem), std::string{kOriginGate}};
		const Space::Place to{SystemIndex(kTarget), std::string{kTargetGate}};
		return links ? Space::PlotRoute(Contents().galaxy, world.Registry(), from, to, crossing)
		             : Space::PlotRoute(Contents().galaxy, from, to, crossing);
	}
};
} // namespace


TEST_CASE("An expedition is refused, writing nothing, without the money, its gates or a free site")
{
	Hosted hosted;
	const Content::ExpeditionTuning &tuning = hosted.Contents().tuning.expeditions;
	const std::int64_t held = tuning.services * (10'000 + tuning.contingencyBps) / 10'000;
	hosted.Balance("Company1") = held - 1;
	CHECK(hosted.Fund() == Result::InsufficientFunds);
	CHECK(hosted.Balance("Company1") == held - 1);
	CHECK(hosted.Fund(kBea) == Result::NotAuthorised);
	CHECK(hosted.Fund(kAda, "Company1", "VenueNowhere") == Result::UnknownTarget);
	CHECK(hosted.Fund(kAda, "Company1", kOrigin, "PlanetAriadne") == Result::UnknownTarget);
	CHECK(
	    hosted.Fund(kAda, "Company1", kOrigin, kOriginGate, "SystemNowhere") == Result::UnknownTarget);
	CHECK(
	    hosted.Fund(kAda, "Company1", kOrigin, kOriginGate, kOriginSystem, "GateAriadnePhestos") ==
	    Result::InvalidQuantity);

	// A gate a lane leaves through is taken.
	CHECK(hosted.Fund(kAda, "Company1", kOrigin, "GateAriadnePhestos") == Result::SiteTaken);
	CHECK(
	    hosted.Fund(kAda, "Company1", kOrigin, kOriginGate, kTarget, "GateZeliaCirce") ==
	    Result::SiteTaken);
	CHECK(hosted.world.Registry().view<const World::Expedition>().empty());

	// Held whole: the mobilisation spent, the rest with the contingency until launch.
	hosted.Balance("Company1") = held;
	REQUIRE(hosted.Fund() == Result::Succeeded);
	CHECK(hosted.Balance("Company1") == 0);
	CHECK(
	    hosted.Expedition().reserved ==
	    held - (tuning.services * tuning.mobilisationBps / 10'000));
	CHECK(hosted.Expedition().phase == ExpeditionPhase::Preparing);

	// Its sites are its own: no other expedition builds at them.
	CHECK(hosted.Fund(kBea, "Company2") == Result::SiteTaken);

	// Not launched before its equipment is in, nor delivered by another's ship.
	CHECK(hosted.Launch() == Result::Closed);
	CHECK(hosted.Launch(kBea) == Result::NotAuthorised);
	CHECK(
	    hosted.Run(
	        kAda, Company::kDeliverExpedition, Company::DeliverExpedition{"Expedition1", "Ship2"}) ==
	    Result::NotAuthorised);
}


TEST_CASE(
    "An expedition flies on the running clock, comes out through no gate, and opens its pair once")
{
	Hosted hosted;
	const Content::ExpeditionTuning &tuning = hosted.Contents().tuning.expeditions;
	REQUIRE(hosted.Fund() == Result::Succeeded);
	const std::int64_t funded = hosted.Balance("Company1");
	REQUIRE(hosted.Deliver() == Result::Succeeded);
	CHECK(hosted.Expedition().phase == ExpeditionPhase::Building);
	CHECK(hosted.Launch() == Result::Closed);
	hosted.Work();

	// The services paid, the contingency released, and the flight quoted at 6 hours a light year.
	const std::int64_t held = hosted.Balance("Company1");
	REQUIRE(hosted.Launch() == Result::Succeeded);
	const World::Expedition &expedition = hosted.Expedition();
	CHECK(hosted.Balance("Company1") == held + (tuning.services * tuning.contingencyBps / 10'000));
	CHECK(funded == kWealth - (tuning.services * (10'000 + tuning.contingencyBps) / 10'000));
	CHECK(expedition.reserved == 0);
	CHECK(expedition.phase == ExpeditionPhase::InFlight);
	CHECK(expedition.lightYears == doctest::Approx(kLightYears));
	CHECK(expedition.flightMilliseconds == std::llround(kLightYears * 6.0 * kHour));
	CHECK(expedition.commissioningMilliseconds == 2 * kHour);
	CHECK(expedition.convention == World::kFlightConvention);
	const entt::entity carrier = hosted.Find(Kind::Expedition, "Expedition1");
	CHECK(
	    hosted.world.Registry().get<Jettison::Sim::InFrame>(carrier).frame == Jettison::Sim::kNoFrame);
	CHECK(hosted.Launch() == Result::Closed);

	// Fast stepping counts no running time.
	hosted.PassTo(hosted.world.Clock().Step() + 1'000'000);
	CHECK(expedition.phase == ExpeditionPhase::InFlight);

	// It arrives as the running clock reaches its flight's end, at the target's gate site, through no
	// gate and no lane: nothing joins it yet.
	const std::uint64_t flight = expedition.flightMilliseconds;
	REQUIRE(hosted.Observe(flight - 1) == Result::Succeeded);
	CHECK(expedition.phase == ExpeditionPhase::InFlight);
	REQUIRE(hosted.Observe(1) == Result::Succeeded);
	CHECK(expedition.phase == ExpeditionPhase::Commissioning);
	CHECK(expedition.arrivedAt == flight);
	CHECK(
	    hosted.world.Registry().get<Jettison::Sim::InFrame>(carrier).frame ==
	    Jettison::Sim::FrameId(kTarget));
	CHECK(hosted.Links() == 0);
	const std::size_t target = hosted.SystemIndex(kTarget);
	CHECK_FALSE(Space::ExitThrough(
	    hosted.Contents().galaxy, hosted.world.Registry(), target, std::string{kTargetGate}));

	// Commissioned for two running hours, which stepping cannot hurry.
	hosted.PassTo(hosted.world.Clock().Step() + 1'000'000);
	REQUIRE(hosted.Observe((2 * kHour) - 1) == Result::Succeeded);
	CHECK(expedition.phase == ExpeditionPhase::Commissioning);
	CHECK(hosted.Route()->jumps[0].lane != Space::kJoinedLink);
	REQUIRE(hosted.Observe(1) == Result::Succeeded);
	CHECK(expedition.phase == ExpeditionPhase::Open);
	CHECK_FALSE(hosted.world.Registry().all_of<Jettison::Sim::InFrame>(carrier));

	// One pair, a lane both ways at the galaxy's rate, and no second for observing again.
	CHECK(hosted.Links() == 1);
	const auto back = Space::ExitThrough(
	    hosted.Contents().galaxy, hosted.world.Registry(), target, std::string{kTargetGate});
	REQUIRE(back);
	CHECK(back->lane == Space::kJoinedLink);
	CHECK(back->destination == hosted.SystemIndex(kOriginSystem));
	CHECK(back->arrival == kOriginGate);
	CHECK(back->transitSeconds == doctest::Approx(kLightYears * 360.0));
	CHECK(back->toll == std::llround(kLightYears * 110.0));
	REQUIRE(hosted.Observe(kHour) == Result::Succeeded);
	CHECK(hosted.Links() == 1);

	// Its routes go through the pair, which the galaxy alone has not.
	const auto route = hosted.Route();
	REQUIRE(route);
	REQUIRE(route->jumps.size() == 1);
	CHECK(route->jumps[0].lane == Space::kJoinedLink);
	CHECK(route->jumps[0].arrival == kTargetGate);
	CHECK(route->seconds == doctest::Approx(kLightYears * 360.0));
	CHECK(hosted.Route(false)->jumps[0].lane != Space::kJoinedLink);

	// Its sites stay taken.
	CHECK(hosted.Fund(kBea, "Company2") == Result::SiteTaken);
}


TEST_CASE("Saves either side of an expedition's launch, arrival and opening load as they were")
{
	Hosted hosted;
	hosted.Prepare();
	REQUIRE(hosted.Observe(kHour) == Result::Succeeded);
	const auto reloaded = [](const std::vector<std::byte> &save)
	{
		auto loaded = std::make_unique<Hosted>();
		loaded->world.Load(save);
		return loaded;
	};

	// Each event replayed from the save before it lands on the same world, and the save after holds it.
	const auto either = [&](auto &&event)
	{
		const std::vector<std::byte> before = hosted.world.Save();
		REQUIRE(event(hosted) == Result::Succeeded);
		const std::vector<std::byte> after = hosted.world.Save();
		const auto replayed = reloaded(before);
		REQUIRE(event(*replayed) == Result::Succeeded);
		CHECK(replayed->world.StateHash() == hosted.world.StateHash());
		CHECK(replayed->Expedition() == hosted.Expedition());
		CHECK(replayed->Links() == hosted.Links());
		const auto loaded = reloaded(after);
		CHECK(loaded->world.StateHash() == hosted.world.StateHash());
		CHECK(loaded->Expedition() == hosted.Expedition());
		CHECK(loaded->Links() == hosted.Links());
	};
	either([](Hosted &world) { return world.Launch(); });
	const std::uint64_t flight = hosted.Expedition().flightMilliseconds;
	either([&](Hosted &world) { return world.Observe(flight); });
	CHECK(hosted.Expedition().phase == ExpeditionPhase::Commissioning);
	either([](Hosted &world) { return world.Observe(2 * kHour); });
	CHECK(hosted.Expedition().phase == ExpeditionPhase::Open);
	CHECK(hosted.Links() == 1);
}


TEST_CASE("A save whose expedition breaks its rules does not load")
{
	Hosted hosted;
	REQUIRE(hosted.Fund() == Result::Succeeded);
	World::Expedition &expedition = hosted.Expedition();
	const World::Expedition kept = expedition;
	const auto refused = [&]
	{
		Hosted loaded;
		CHECK_THROWS(loaded.world.Load(hosted.world.Save()));
	};
	expedition.companyId = "Company9";
	refused();
	expedition = kept;
	expedition.reserved = -1;
	refused();
	expedition = kept;
	expedition.flightMilliseconds = 1;
	refused();
	expedition = kept;
	expedition.phase = ExpeditionPhase::Building;
	refused();
}
