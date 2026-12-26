#include "TestHelpers.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <glm/geometric.hpp>

#include <jettison/dock/Docks.h>
#include <jettison/host/Session.h>
#include <jettison/physics/Components.h>
#include <jettison/sim/Controller.h>
#include <jettison/sim/SimWorld.h>
#include <manifest/space/Cruise.h>

#include <manifest/company/Company.h>
#include <manifest/content/Content.h>
#include <manifest/host/Start.h>
#include <manifest/travel/Travel.h>
#include <manifest/types/Decimal.h>
#include <manifest/world/LifeSupport.h>
#include <manifest/world/State.h>

using Manifest::Command::Actor;
using Manifest::Command::ActorKind;
using Manifest::Command::Result;
using Manifest::World::Kind;
using Manifest::World::Leg;
namespace Company = Manifest::Company;
namespace Dock = Jettison::Dock;
namespace Space = Manifest::Space;
namespace Travel = Manifest::Travel;
namespace World = Manifest::World;

namespace
{
const Actor kAda{ActorKind::Principal, "Ada"};
constexpr std::string_view kPhestos = "VenueKaupangr";
constexpr std::string_view kBriseis = "VenueBreidablik";

// Another station of Phestos's.
constexpr std::string_view kNeighbour = "VenueNoatun";

// Fifty of the skiff's authored docking fee of 100 credits.
constexpr std::int64_t kFee = 5'000;
constexpr double kDay = 86'400.0;
constexpr std::uint64_t kJourneySteps = std::uint64_t{60} * 60 * 60;


// The trading scenario with Ada's ship docked at Phestos with a hold of furs, on its drive's power law,
// minutes a cruise, or its profile's days.
struct Hosted
{
	std::unique_ptr<Jettison::Host::Session> session;
	Jettison::Sim::SimWorld &world{session->World()};
	Manifest::Host::Services services{Manifest::Host::HostedServices(*session)};


	explicit Hosted(bool profiled = false, std::vector<std::filesystem::path> overlays = {})
	    : session{Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, std::move(overlays), "trading"})}
	{
		REQUIRE(
		    Run({ActorKind::Administrator, "Host"}, Company::kProvision, Company::kVersion,
		        Company::Provision{"Ada", "Ada", "Ada Co", "Kestrel"}) == Result::Succeeded);
		if (!profiled)
			world.Registry().get<Space::CruiseDrive>(Ship()).profile.reset();
		Get<World::Cargo>().lots = {{"ItemFurs", 8}};
	}


	template <typename T>
	Result Run(const Actor &actor, std::string_view command, std::uint32_t version, const T &payload)
	{
		const auto submitted = services.requests.Submit(world, actor, command, version, payload);
		REQUIRE(submitted.receipt.status == Manifest::Command::Receipt::Status::Queued);
		Step();
		const auto completed = services.requests.Outcome(actor, submitted.sequence);
		REQUIRE(completed);
		return completed->result;
	}


	Result Go(std::string_view venueId)
	{
		return Run(
		    kAda, Travel::kTravel, Travel::kVersion, Travel::Travel{"Ship1", std::string{venueId}});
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


	template <typename T> T &Get()
	{
		return world.Registry().get<T>(Ship());
	}


	const World::Journey &Journey()
	{
		return Get<World::Journey>();
	}


	const std::string &DockedAt()
	{
		return Get<World::Ship>().dockedAt;
	}


	double AirDays()
	{
		return World::AirOf(world.Registry(), services.fleet.Content(), Ship()).Days();
	}


	std::int64_t &Balance(Kind kind, const std::string &id)
	{
		return world.Registry().get<World::Account>(services.identities.Find(kind, id)).balance;
	}


	std::int64_t &Credits()
	{
		return Balance(Kind::CompanyAccount, "Company1");
	}


	// The accounts of the regions on the planet the venue is on.
	std::int64_t Treasuries(std::string_view venueId)
	{
		const auto *pVenue = Manifest::Content::FindVenue(services.fleet.Content(), venueId);
		std::int64_t held = 0;
		for (const auto [entity, region, identity] :
		     world.Registry().view<const World::Region, const World::Identity>().each())
			if (region.planetId == pVenue->planetId)
				held += Balance(Kind::PublicAccount, identity.id);
		return held;
	}


	// Fixture bootstrap: the ship's oxygen or its scrubbing spent, as days without a station would
	// have.
	void Spend(bool oxygen)
	{
		auto &lifeSupport = Get<World::LifeSupport>();
		std::vector<double> &reserve = oxygen ? lifeSupport.tanks : lifeSupport.cartridges;
		REQUIRE_FALSE(reserve.empty());
		std::ranges::fill(reserve, 0.0);
	}


	void StepTo(Leg leg)
	{
		for (std::uint64_t step = 0; step < kJourneySteps && Journey().leg != leg; ++step)
			Step();
		REQUIRE(Journey().leg == leg);
	}


	// The station a pad of which the starter fits that is nearest the ship now.
	std::string Nearest()
	{
		const entt::registry &registry = world.Registry();
		const Manifest::Content::ContentSet &content = services.fleet.Content();
		std::string nearest;
		double least = std::numeric_limits<double>::infinity();
		for (const Manifest::Content::VenueDefinition &venue :
		     Manifest::Content::SelectedScenario(content).venues)
		{
			const entt::entity station = services.fleet.StationOf(registry, venue.venueId);
			if (station == entt::null ||
			    !Manifest::Content::PadFits(content, venue.venueId, Get<World::Ship>().hullId))
				continue;
			const double metres = glm::distance(
			    registry.get<Jettison::Sim::Transform>(station).position,
			    Get<Jettison::Sim::Transform>().position);
			if (metres < least)
			{
				least = metres;
				nearest = venue.venueId;
			}
		}
		return nearest;
	}


	// Fast-forwarded to the journey's end.
	void Forward()
	{
		const std::uint64_t until =
		    world.Clock().Step() + static_cast<std::uint64_t>(30.0 * kDay / world.FixedStep());
		while (!Journey().Ended() && world.Clock().Step() < until)
		{
			world.FastForward(until);
			(void)world.Events().Take();
		}
		REQUIRE(Journey().leg == Leg::Arrived);
	}
};
} // namespace


TEST_CASE("A ship out of oxygen or scrubbing is towed to the nearest station, keeping all it holds")
{
	for (const bool oxygen : {true, false})
	{
		CAPTURE(oxygen);
		Hosted hosted;
		REQUIRE(hosted.Go(kBriseis) == Result::Succeeded);
		hosted.StepTo(Leg::Cruising);
		for (int step = 0; step < 600; ++step)
			hosted.Step();
		const World::Cargo cargo = hosted.Get<World::Cargo>();
		const World::Fuel fuel = hosted.Get<World::Fuel>();
		const std::int64_t before = hosted.Credits();
		const std::string nearest = hosted.Nearest();
		hosted.Spend(oxygen);
		hosted.Step();
		CHECK(hosted.Journey().Towed());
		CHECK(hosted.Journey().rescueFee == kFee);
		CHECK(hosted.Journey().venueId == nearest);
		CHECK_FALSE(hosted.world.Registry().all_of<Space::Cruising>(hosted.Ship()));

		// Its company sends it nowhere, nor pays, until it is in.
		CHECK(hosted.Go(kBriseis) == Result::Travelling);
		CHECK(
		    hosted.Run(kAda, Travel::kHelm, Travel::kHelmVersion, Travel::Helm{"Ship1", true}) ==
		    Result::Travelling);
		CHECK(hosted.Credits() == before);
		std::int64_t credits = 0;
		std::int64_t treasuries = 0;
		for (std::uint64_t step = 0; step < kJourneySteps && !hosted.Journey().Ended(); ++step)
		{
			credits = hosted.Credits();
			treasuries = hosted.Treasuries(nearest);
			hosted.Step();
		}
		CHECK(hosted.Journey().leg == Leg::Arrived);
		CHECK(hosted.DockedAt() == nearest);
		CHECK(hosted.Credits() == credits - kFee);
		CHECK(hosted.Treasuries(nearest) == treasuries + kFee);
		CHECK(hosted.Get<World::Cargo>() == cargo);
		CHECK(hosted.Get<World::Fuel>() == fuel);
		CHECK_FALSE(hosted.world.Registry().all_of<World::Debts>(
		    hosted.services.identities.Find(Kind::Company, "Company1")));

		// With the air its fee buys, it sets out again and is not rescued.
		CHECK(hosted.AirDays() == doctest::Approx(10.0));
		REQUIRE(hosted.Go(kBriseis) == Result::Succeeded);
		for (int step = 0; step < 6'000 && !hosted.Journey().Ended(); ++step)
			hosted.Step();
		CHECK(hosted.Journey().rescueFee == 0);
	}
}


TEST_CASE("A docked ship is never rescued, whatever is left in its tanks")
{
	Hosted hosted;
	hosted.Spend(true);
	hosted.Spend(false);
	hosted.Get<World::LifeSupport>().connectedTo.clear();
	for (int step = 0; step < 600; ++step)
		hosted.Step();
	CHECK(hosted.DockedAt() == kPhestos);
	CHECK_FALSE(hosted.world.Registry().all_of<World::Journey>(hosted.Ship()));
}


TEST_CASE("Setting out with no air gets a ship no further than where it left, and costs more")
{
	Hosted hosted;
	hosted.Spend(true);
	const std::int64_t before = hosted.Credits();
	REQUIRE(hosted.Go(kBriseis) == Result::Succeeded);
	const std::int64_t fare = before - hosted.Credits();
	CHECK(fare > 0);
	for (std::uint64_t step = 0; step < kJourneySteps && !hosted.Journey().Towed(); ++step)
		hosted.Step();
	REQUIRE(hosted.Journey().Towed());
	hosted.Forward();
	const auto planetOf = [&](std::string_view venueId)
	{ return Manifest::Content::FindVenue(hosted.services.fleet.Content(), venueId)->planetId; };
	CHECK(planetOf(hosted.DockedAt()) == planetOf(kPhestos));
	CHECK(hosted.Credits() <= before - fare - kFee);
}


TEST_CASE("What a rescued ship's company cannot pay it owes the regions it was towed to")
{
	Hosted hosted;
	REQUIRE(hosted.Go(kBriseis) == Result::Succeeded);
	hosted.StepTo(Leg::Cruising);
	hosted.Spend(true);
	hosted.Step();
	REQUIRE(hosted.Journey().Towed());
	hosted.Credits() = 1'000;
	hosted.StepTo(Leg::Arrived);
	CHECK(hosted.Credits() == 0);
	const auto *pDebts = hosted.world.Registry().try_get<World::Debts>(
	    hosted.services.identities.Find(Kind::Company, "Company1"));
	REQUIRE(pDebts != nullptr);
	std::int64_t owed = 0;
	for (const World::Debt &debt : pDebts->debts)
	{
		CHECK(debt.kind == Kind::PublicAccount);
		owed += debt.owed;
	}
	CHECK(owed == kFee - 1'000);
	CHECK(hosted.Get<World::Ship>().companyId == "Company1");
	CHECK(hosted.Get<World::Cargo>().lots.size() == 1);
}


TEST_CASE("A ship out of air as it comes in is seen on to the pad it waits for")
{
	Hosted hosted;
	REQUIRE(hosted.Go(kBriseis) == Result::Succeeded);
	hosted.StepTo(Leg::Arriving);
	hosted.Spend(false);
	hosted.Step();
	CHECK(hosted.Journey().Towed());
	CHECK(hosted.Journey().leg == Leg::Arriving);
	hosted.StepTo(Leg::Arrived);
	CHECK(hosted.DockedAt() == kBriseis);
	CHECK(hosted.AirDays() == doctest::Approx(10.0));
}


TEST_CASE("A ship its pilot flies off the pads is taken from them and brought back")
{
	Hosted hosted;
	REQUIRE(
	    hosted.Run(kAda, Travel::kHelm, Travel::kHelmVersion, Travel::Helm{"Ship1", true}) ==
	    Result::Succeeded);
	REQUIRE(
	    hosted.Run(kAda, Travel::kUndock, Travel::kHelmVersion, Travel::Undock{"Ship1"}) ==
	    Result::Succeeded);
	hosted.Spend(true);

	// Not while the docks still lift it.
	hosted.Step();
	CHECK_FALSE(hosted.world.Registry().all_of<World::Journey>(hosted.Ship()));
	while (hosted.world.Registry().all_of<Dock::Docking>(hosted.Ship()))
		hosted.Step();
	hosted.Step();
	REQUIRE(hosted.world.Registry().all_of<World::Journey>(hosted.Ship()));
	CHECK(hosted.Journey().Towed());
	CHECK_FALSE(hosted.world.Registry().all_of<Jettison::Sim::Helm>(hosted.Ship()));
	hosted.StepTo(Leg::Arrived);
	CHECK(hosted.DockedAt() == kPhestos);
}


TEST_CASE("Raiders leave a ship under tow alone")
{
	Hosted hosted{false, {MANIFEST_RAIDERS_OVERLAY}};
	REQUIRE(hosted.Go(kBriseis) == Result::Succeeded);
	hosted.StepTo(Leg::Clearing);
	hosted.Spend(true);
	hosted.Step();
	REQUIRE(hosted.Journey().Towed());

	// Fixture bootstrap: the tug sent across the system, so that it cruises.
	hosted.Get<World::Journey>().venueId = kBriseis;
	hosted.StepTo(Leg::Cruising);
	hosted.StepTo(Leg::Arrived);
	CHECK(hosted.Journey().raided.empty());
	CHECK(hosted.Get<World::Cargo>().lots.at(0).totes == 8);
}


TEST_CASE("A tow pulls a quarter of a g, so is slower than flying, and burns none of the ship's fuel")
{
	Hosted hosted{true};
	REQUIRE(hosted.Go(kBriseis) == Result::Succeeded);
	hosted.StepTo(Leg::Cruising);
	const auto lasts = [&]
	{
		const auto &cruising = hosted.Get<Space::Cruising>();
		return static_cast<double>(cruising.arrivalStep - cruising.departureStep);
	};
	const double flown = lasts();
	hosted.Spend(true);
	hosted.Step();
	REQUIRE(hosted.Journey().Towed());
	const World::Fuel fuel = hosted.Get<World::Fuel>();

	// Fixture bootstrap: the tug sent where the ship was going, for the same way at the tug's burn.
	hosted.Get<World::Journey>().venueId = kBriseis;
	hosted.StepTo(Leg::Cruising);
	CHECK(lasts() > 1.9 * flown);
	CHECK(hosted.Get<World::Fuel>() == fuel);
}


TEST_CASE("Passed over, or saved part-way, air running out and the tow leave what stepping does")
{
	// Three minutes of air, which run out on the cruise.
	const auto setOut = [](Hosted &hosted)
	{
		REQUIRE(hosted.Go(kBriseis) == Result::Succeeded);
		std::vector<double> &tanks = hosted.Get<World::LifeSupport>().tanks;
		std::ranges::fill(tanks, 0.0);
		tanks.front() = 180.0 / kDay;
	};
	Hosted stepped;
	setOut(stepped);
	while (!stepped.world.Registry().all_of<Space::Cruising>(stepped.Ship()))
		stepped.Step();
	std::vector<std::byte> saved;
	bool cruised = false;
	for (std::uint64_t step = 0; step < kJourneySteps && !stepped.Journey().Ended(); ++step)
	{
		stepped.Step();
		if (stepped.Journey().Towed() && saved.empty())
			saved = stepped.world.Save();
		cruised = cruised || stepped.Journey().Towed();
	}
	REQUIRE(cruised);
	REQUIRE(stepped.Journey().leg == Leg::Arrived);
	CHECK(stepped.Journey().rescueFee == kFee);

	Hosted passed;
	setOut(passed);
	Hosted loaded;
	loaded.world.Load(saved);
	const std::uint64_t end = stepped.world.Clock().Step();
	for (Hosted *pEach : {&passed, &loaded})
	{
		while (pEach->world.Clock().Step() < end)
		{
			if (pEach->world.FastForward(end) == 0)
				pEach->world.Step();
			(void)pEach->world.Events().Take();
		}
		CHECK(pEach->world.StateHash() == stepped.world.StateHash());
	}
}


TEST_CASE(
    "Fuel brought to a docked ship fills a quarter of its magazine and tanks, for a rescue's fee and "
    "more")
{
	Hosted hosted{true};
	const auto call = [&](const Actor &actor, std::string shipId = "Ship1")
	{
		return hosted.Run(
		    actor, Travel::kCallFuel, Travel::kCallFuelVersion, Travel::CallFuel{std::move(shipId)});
	};
	World::Fuel &fuel = hosted.Get<World::Fuel>();

	// Its magazine at a quarter already, its tanks dry or not.
	fuel = {0.0, 3.125};
	CHECK(call(kAda) == Result::CapacityExceeded);
	CHECK(call(kAda, "NoShip") == Result::UnknownTarget);
	const Actor bea{ActorKind::Principal, "Bea"};
	REQUIRE(
	    hosted.Run(
	        {ActorKind::Administrator, "Host"}, Company::kProvision, Company::kVersion,
	        Company::Provision{"Bea", "Bea", "Bea Co", "Kestrel"}) == Result::Succeeded);
	CHECK(call(bea) == Result::NotAuthorised);

	// 2.125 kg of pellets at 1,200 a kilogram and 1,000 kg of reaction mass at a quarter of a credit.
	fuel = {0.0, 1.0};
	const std::int64_t credits = hosted.Credits();
	const std::int64_t treasuries = hosted.Treasuries(kPhestos);
	CHECK(call(kAda) == Result::Succeeded);
	CHECK(fuel == World::Fuel{1'000.0, 3.125});
	CHECK(hosted.Credits() == credits - kFee - 2'550 - 250);
	CHECK(hosted.Treasuries(kPhestos) == treasuries + kFee + 2'550 + 250);

	// Only docked.
	REQUIRE(hosted.Go(kNeighbour) == Result::Succeeded);
	fuel.pellets = 0.0;
	CHECK(call(kAda) == Result::NotDocked);
}


TEST_CASE("A company that cannot pay for fuel brought flies on what is, and owes every call it makes")
{
	Hosted hosted{true};
	const auto owed = [&]
	{
		std::int64_t sum = 0;
		if (const auto *pDebts = hosted.world.Registry().try_get<World::Debts>(
		        hosted.services.identities.Find(Kind::Company, "Company1")))
			for (const World::Debt &debt : pDebts->debts)
				sum += debt.owed;
		return sum;
	};
	const auto call = [&]
	{
		hosted.Get<World::Fuel>() = {};
		CHECK(
		    hosted.Run(kAda, Travel::kCallFuel, Travel::kCallFuelVersion, Travel::CallFuel{"Ship1"}) ==
		    Result::Succeeded);
	};
	constexpr std::int64_t kCall = kFee + 3'750 + 250;

	// It keeps the 100 credits its next docking costs.
	hosted.Credits() = 400;
	call();
	CHECK(hosted.Credits() == 100);
	CHECK(owed() == kCall - 300);

	// None is free: a second is owed whole.
	call();
	CHECK(hosted.Credits() == 100);
	CHECK(owed() == 2 * kCall - 300);

	CHECK(hosted.Go(kNeighbour) == Result::Succeeded);
	hosted.Forward();
	CHECK(hosted.DockedAt() == kNeighbour);
}


TEST_CASE("Pellets brought to a ship cost it more than any station sells them for, whatever its hull")
{
	Hosted hosted;
	const Manifest::Content::ContentSet &content = hosted.services.fleet.Content();
	const entt::registry &registry = hosted.world.Registry();
	int hulls = 0;
	for (const Manifest::Content::ShipClassSpec &hull : content.hulls)
	{
		const Manifest::Content::DriveDefinition *pDrive =
		    Manifest::Content::DriveOf(content, hull.hullId);
		if (!pDrive || !hull.pelletMagazine)
			continue;
		const Manifest::Core::ItemNode &item = Manifest::Content::PelletItem(content, *pDrive);
		std::int64_t dearest = 0;
		for (const auto [entity, order] : registry.view<const World::Order>().each())
			if (order.itemId == item.itemId && order.side == World::Side::Sell)
				dearest = std::max(dearest, order.limit);
		if (dearest == 0)
			continue;
		const auto brought = Travel::FuelCallOf(content, hull.hullId, {}, {0.0, *hull.pelletMagazine});
		REQUIRE(brought);
		CAPTURE(hull.hullId);
		const double sold = Manifest::Core::Decimal::FromRaw(dearest).ToDouble() *
		                    brought->fuel.pellets / Manifest::Content::KilogramsPerUnit(item);
		CHECK(static_cast<double>(brought->credits) > sold);
		++hulls;
	}
	CHECK(hulls >= 3);
}
