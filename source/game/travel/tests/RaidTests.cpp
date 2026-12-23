#include "TestHelpers.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <jettison/host/Session.h>
#include <jettison/sim/SimWorld.h>
#include <manifest/space/Cruise.h>

#include <manifest/company/Company.h>
#include <manifest/host/Start.h>
#include <manifest/travel/Raids.h>
#include <manifest/travel/Travel.h>
#include <manifest/world/State.h>

using Manifest::Command::Actor;
using Manifest::Command::ActorKind;
using Manifest::Command::Result;
using Manifest::World::Insure;
using Manifest::World::Kind;
namespace Company = Manifest::Company;
namespace Travel = Manifest::Travel;
namespace World = Manifest::World;

namespace
{
const Actor kAda{ActorKind::Principal, "Ada"};
const Actor kBea{ActorKind::Principal, "Bea"};
constexpr std::uint64_t kJourneySteps = std::uint64_t{60} * 60 * 12;
constexpr std::uint64_t kTotes = 8;


// A scenario with Ada's ship docked at its starter venue, her journeys minutes long (the drive's power
// law) and a hold of furs.
struct Hosted
{
	std::unique_ptr<Jettison::Host::Session> session;
	Jettison::Sim::SimWorld &world{session->World()};
	Manifest::Host::Services services{Manifest::Host::HostedServices(*session)};

	// The furs raised as leaving a hold (World::Consumed).
	std::uint64_t consumed{0};


	explicit Hosted(const std::string &scenario = "trading", bool raiders = true)
	    : session{Manifest::Host::Start(
	          {MANIFEST_MOD_DIRECTORY,
	           raiders ? std::vector<std::filesystem::path>{MANIFEST_RAIDERS_OVERLAY}
	                   : std::vector<std::filesystem::path>{},
	           scenario})}
	{
		REQUIRE(
		    Run({ActorKind::Administrator, "Host"}, Company::kProvision, Company::kVersion,
		        Company::Provision{"Ada", "Ada", "Ada Co", "Kestrel"}) == Result::Succeeded);
		world.Registry().get<Manifest::Space::CruiseDrive>(Ship()).profile.reset();
		Cargo().lots = {{"ItemFurs", kTotes}};
	}


	template <typename T>
	Result Run(const Actor &actor, std::string_view command, std::uint32_t version, const T &payload)
	{
		const auto submitted = services.requests.Submit(world, actor, command, version, payload);
		REQUIRE(submitted.receipt.status == Manifest::Command::Receipt::Status::Queued);
		world.Step();
		TakeEvents();
		const auto completed = services.requests.Outcome(actor, submitted.sequence);
		REQUIRE(completed);
		return completed->result;
	}


	Result Insure(World::Insure when, const Actor &actor = kAda)
	{
		return Run(
		    actor, Travel::kSetInsurance, Travel::kInsuranceVersion,
		    Travel::SetInsurance{"Ship1", when});
	}


	Result Claim()
	{
		return Run(
		    kAda, Travel::kClaimInsurance, Travel::kInsuranceVersion, Travel::ClaimInsurance{"Ship1"});
	}


	// Counts the furs raised as leaving a ship's hold, not a household's.
	void TakeEvents()
	{
		for (const Jettison::Sim::SimEvent &raised : world.Events().Take())
			if (const auto *pConsumed = raised.event.try_cast<World::Consumed>();
			    pConsumed != nullptr && pConsumed->itemId == "ItemFurs" && pConsumed->venueId.empty())
				consumed += pConsumed->totes;
	}


	// To the venue, docked there.
	void Fly(std::string_view venueId)
	{
		REQUIRE(
		    Run(kAda, Travel::kTravel, Travel::kVersion,
		        Travel::Travel{"Ship1", std::string{venueId}}) == Result::Succeeded);
		const std::uint64_t until = world.Clock().Step() + kJourneySteps;
		while (!Journey().Ended() && world.Clock().Step() < until)
		{
			world.FastForward(until);
			TakeEvents();
		}
		REQUIRE(Journey().leg == World::Leg::Arrived);
	}


	entt::entity Ship() const
	{
		return services.identities.Find(Kind::Ship, "Ship1");
	}


	World::Cargo &Cargo()
	{
		return world.Registry().get<World::Cargo>(Ship());
	}


	const World::Journey &Journey() const
	{
		return world.Registry().get<World::Journey>(Ship());
	}


	const World::Insurance &Insurance() const
	{
		return world.Registry().get<World::Insurance>(Ship());
	}


	std::int64_t &Balance(Kind kind, std::string_view id)
	{
		return world.Registry().get<World::Account>(services.identities.Find(kind, id)).balance;
	}


	std::int64_t &Insurer()
	{
		return Balance(Kind::InsurerAccount, World::kInsurerId);
	}


	std::uint64_t Raided() const
	{
		std::uint64_t totes = 0;
		for (const World::Lot &lot : Journey().raided)
			totes += lot.totes;
		return totes;
	}
};
} // namespace


TEST_CASE("Raiders take a share of an uninsured ship's totes on a cruise, and nothing pays for them")
{
	Hosted hosted;
	hosted.Fly("VenueBreidablik");
	CHECK(hosted.Raided() >= kTotes / 4);
	CHECK(hosted.Raided() <= kTotes / 2);
	CHECK(hosted.consumed == hosted.Raided());
	REQUIRE(hosted.Cargo().lots.size() == 1);
	CHECK(hosted.Cargo().lots[0].totes == kTotes - hosted.Raided());
	CHECK(hosted.Claim() == Result::UnknownTarget);
}


TEST_CASE("A ship insured for one journey pays its premium, and an insured loss is claimed and paid")
{
	Hosted hosted;
	REQUIRE(
	    hosted.Run(
	        {ActorKind::Administrator, "Host"}, Company::kProvision, Company::kVersion,
	        Company::Provision{"Bea", "Bea", "Bea Co", "Merlin"}) == Result::Succeeded);
	CHECK(hosted.Insure(Insure::Once, kBea) == Result::NotAuthorised);
	REQUIRE(hosted.Insure(Insure::Once) == Result::Succeeded);
	const std::int64_t reserve = hosted.Insurer();
	const std::vector<Travel::Trip> trips = Travel::Trips(
	    hosted.world, hosted.services.identities, hosted.services.fleet, kAda,
	    Travel::Travel{"Ship1", {}});
	const auto trip = std::ranges::find(trips, "VenueBreidablik", &Travel::Trip::venueId);
	REQUIRE(trip != trips.end());
	CHECK(trip->raidBps == 10'000);
	CHECK(trip->insured);
	const std::int64_t value =
	    hosted.services.fleet.Appraise(hosted.world, "VenueKaupangr", "ItemFurs", kTotes);
	REQUIRE(value > 0);

	hosted.Fly("VenueBreidablik");
	CHECK(hosted.Insurance().premium == trip->premium);
	CHECK(hosted.Insurer() == reserve + trip->premium);
	CHECK(hosted.Insurance().when == Insure::Never);
	const auto lost = static_cast<std::int64_t>(hosted.Raided());
	REQUIRE(lost > 0);
	const std::int64_t claim = hosted.Insurance().claim;
	CHECK(claim == value * lost / static_cast<std::int64_t>(kTotes) * 9 / 10);

	const std::int64_t before = hosted.Balance(Kind::CompanyAccount, "Company1");
	CHECK(hosted.Claim() == Result::Succeeded);
	CHECK(hosted.Balance(Kind::CompanyAccount, "Company1") == before + claim);
	CHECK(hosted.Insurer() == reserve + trip->premium - claim);
	CHECK(hosted.Claim() == Result::UnknownTarget);

	// Its next journey is uninsured.
	hosted.Fly("VenueKaupangr");
	CHECK(hosted.Insurance().premium == 0);
	CHECK(hosted.Insurance().claim == 0);
}


TEST_CASE("A ship always insured has its claims paid as it docks, as far as the insurer can")
{
	Hosted hosted;
	REQUIRE(hosted.Insure(Insure::Always) == Result::Succeeded);
	const std::int64_t reserve = hosted.Insurer();
	hosted.Fly("VenueBreidablik");
	CHECK(hosted.Insurance().when == Insure::Always);
	CHECK(hosted.Insurance().claim == 0);
	CHECK(hosted.Insurer() != reserve + hosted.Insurance().premium);

	// The insurer broke, a claim waits until it has more, through a save, and is paid as far as it
	// goes.
	REQUIRE(hosted.Insure(Insure::Once) == Result::Succeeded);
	hosted.Cargo().lots = {{"ItemFurs", kTotes}};
	hosted.Fly("VenueKaupangr");
	const std::int64_t owed = hosted.Insurance().claim;
	REQUIRE(owed > 5);
	hosted.Insurer() = 0;
	CHECK(hosted.Claim() == Result::InsufficientFunds);
	hosted.world.Load(hosted.world.Save());
	CHECK(hosted.Insurance().claim == owed);
	hosted.Insurer() = owed - 5;
	CHECK(hosted.Claim() == Result::Succeeded);
	CHECK(hosted.Insurer() == 0);
	CHECK(hosted.Insurance().claim == 5);
}


TEST_CASE("A company that cannot pay the premium sets out uninsured")
{
	Hosted hosted;
	REQUIRE(hosted.Insure(Insure::Always) == Result::Succeeded);
	const std::vector<Travel::Trip> trips = Travel::Trips(
	    hosted.world, hosted.services.identities, hosted.services.fleet, kAda,
	    Travel::Travel{"Ship1", {}});
	const auto trip = std::ranges::find(trips, "VenueBreidablik", &Travel::Trip::venueId);
	REQUIRE(trip != trips.end());
	hosted.Balance(Kind::CompanyAccount, "Company1") = trip->charges + trip->premium - 1;
	hosted.Fly("VenueBreidablik");
	CHECK(hosted.Insurance().premium == 0);
	CHECK(hosted.Insurance().claim == 0);
	CHECK(hosted.Raided() > 0);
}


TEST_CASE("Raiders take a shipper's freight with the ship's own cargo, one tote at the least")
{
	Hosted hosted;
	entt::registry &registry = hosted.world.Registry();
	(void)registry.get_or_emplace<World::Journey>(hosted.Ship());
	const entt::entity contract = registry.create();
	registry.emplace<World::Identity>(contract, Kind::Freight, "Freight1");
	auto &freight = registry.emplace<World::Freight>(contract);
	freight.itemId = "ItemTin";
	freight.totes = 8;
	freight.collected = 8;
	freight.state = World::TenderState::Awarded;
	freight.shipId = "Ship1";
	Travel::Raid(hosted.world, hosted.services.fleet, hosted.Ship());
	CHECK(freight.raided >= 2);
	CHECK(freight.raided <= 4);
	CHECK(hosted.Raided() == freight.raided + kTotes - hosted.Cargo().lots.at(0).totes);
	CHECK(freight.Aboard() == 8 - freight.raided);

	hosted.Cargo().lots = {{"ItemFurs", 1}};
	freight.delivered = 8 - freight.raided;
	Travel::Raid(hosted.world, hosted.services.fleet, hosted.Ship());
	CHECK(hosted.Cargo().lots.empty());

	// Nothing aboard, nothing to take.
	registry.get<World::Journey>(hosted.Ship()).raided.clear();
	Travel::Raid(hosted.world, hosted.services.fleet, hosted.Ship());
	CHECK(hosted.Raided() == 0);
}


TEST_CASE("A premium costs more than the loss to be expected, and more still as the insurer empties")
{
	const Hosted hosted{"trading", false};
	const Manifest::Content::TuningDefinition &tuning = hosted.services.fleet.Content().tuning;
	CHECK(Travel::RaidBps(tuning.raids, 0) == 200);
	CHECK(Travel::RaidBps(tuning.raids, 100'000) == 300);
	CHECK(Travel::RaidBps(tuning.raids, 100'000'000) == 600);

	// 100,000 credits at 3%, three eighths of it lost and nine tenths of that paid: 1,012.5 expected.
	const std::int64_t reserve = tuning.insurance.reserve;
	CHECK(Travel::PremiumOf(tuning, 100'000, 300, 1, reserve) == 1'215);
	CHECK(Travel::PremiumOf(tuning, 100'000, 300, 2, 2 * reserve) == 2'430);
	CHECK(Travel::PremiumOf(tuning, 100'000, 300, 1, 0) == 3'038);
	CHECK(Travel::PremiumOf(tuning, 1, 200, 1, reserve) == 1);
	CHECK(Travel::PremiumOf(tuning, 0, 200, 1, reserve) == 0);
}


TEST_CASE("A scenario with no raids has no raiders and no insurer")
{
	Hosted hosted{"governance"};
	CHECK(hosted.Insure(Insure::Always) == Result::UnknownTarget);
	(void)hosted.world.Registry().get_or_emplace<World::Journey>(hosted.Ship());
	Travel::Raid(hosted.world, hosted.services.fleet, hosted.Ship());
	CHECK(hosted.Raided() == 0);
}
