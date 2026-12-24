#include "RemoteFixture.h"
#include "TestHelpers.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include <jettison/host/Session.h>
#include <jettison/sim/SimWorld.h>

#include <manifest/client/ClientModel.h>
#include <manifest/client/Fleet.h>
#include <manifest/host/Start.h>
#include <manifest/space/Cruise.h>
#include <manifest/world/State.h>

using Manifest::Client::ChosenShip;
using Manifest::Client::ClientModel;
using Manifest::Client::PassengerRow;
using Manifest::Client::RouteRow;
using Manifest::Command::Receipt;
using Manifest::Command::Result;
using Manifest::Test::Served;
using Manifest::World::Kind;
namespace World = Manifest::World;

namespace
{
constexpr const char *kHome = "VenueKaupangr";
constexpr const char *kBriseis = "VenueBreidablik";
constexpr std::uint64_t kHour = std::uint64_t{60} * 60 * 60;


// Fixture bootstrap: the ships' journeys made minutes long, and two people waiting at home for a ride
// to Briseis, their fare taken from the region they leave.
std::string Wait(Jettison::Host::Session &session)
{
	entt::registry &registry = session.World().Registry();
	const World::Identities &identities = Manifest::Host::HostedServices(session).identities;
	for (const auto [entity, ship, drive] :
	     registry.view<const World::Ship, Manifest::Space::CruiseDrive>().each())
		drive.profile.reset();
	registry.get<World::Account>(identities.Require(Kind::HouseholdAccount, "RegionPhestosHighlands"))
	    .balance -= 2'000;
	const std::uint64_t now = session.World().Clock().Step();
	const std::string id = Manifest::Host::HostedServices(session).identities.MustIssue(Kind::Party);
	registry.get_or_emplace<World::Parties>(identities.Require(Kind::Market, kHome))
	    .parties.push_back(
	        {id, "RegionPhestosHighlands", kHome, kBriseis, 2, 2'000, now + 48 * kHour,
	         now + 72 * kHour});
	return id;
}


std::uint32_t WantedAt(const ClientModel &model, std::string_view venueId)
{
	for (const Manifest::Client::RouteGroup &group : model.View().routes)
		for (const RouteRow &route : group.venues)
			if (route.venueId == venueId)
				return route.passengers;
	return 0;
}
} // namespace


// L121's exit criterion.
TEST_CASE("A player takes someone from one station to another and is paid the fare for it")
{
	const std::unique_ptr<Jettison::Host::Session> pSession =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Jettison::Sim::SimWorld &world = pSession->World();
	ClientModel model{world, Manifest::Host::HostedServices(*pSession)};
	const auto answer = [&](const Receipt &receipt)
	{
		REQUIRE(receipt.status == Receipt::Status::Queued);
		world.Step();
		model.Refresh();
		REQUIRE(model.LastResult());
		return *model.LastResult();
	};
	REQUIRE(answer(model.Provision("Ada", "Ada Co", "Kestrel")) == Result::Succeeded);
	const std::string id = Wait(*pSession);

	// Known while the screen that lists them is shown.
	model.Refresh();
	CHECK(model.View().rides);
	CHECK(model.View().waiting.empty());
	model.WatchMarket(true);
	model.WatchRoutes(true);
	model.Refresh();
	REQUIRE(model.View().waiting.size() == 1);
	const PassengerRow waiting = model.View().waiting.front();
	CHECK(waiting.partyId == id);
	CHECK(waiting.originId == kHome);
	CHECK(waiting.destinationId == kBriseis);
	CHECK(waiting.people == 2);
	CHECK(waiting.totes == 8);
	CHECK(waiting.fare == 2'000);
	CHECK(waiting.hoursLeft == 48);
	CHECK(waiting.dueDay == 4);
	CHECK(waiting.dueMinutes == 0);

	// Taken aboard, they are the ship's, take its room, and its route to where they go says so.
	CHECK(answer(model.BoardParty("Party999")) == Result::UnknownTarget);
	REQUIRE(answer(model.BoardParty(id)) == Result::Succeeded);
	CHECK(model.View().waiting.empty());
	REQUIRE(ChosenShip(model.View())->passengers.size() == 1);
	const PassengerRow &aboard = ChosenShip(model.View())->passengers.front();
	CHECK(aboard.partyId == id);
	CHECK(aboard.hoursLeft == 0);
	CHECK_FALSE(aboard.soon);
	CHECK(ChosenShip(model.View())->aboard == 8);
	for (int step = 0; step < 90 && WantedAt(model, kBriseis) == 0; ++step)
	{
		world.Step();
		model.Refresh();
	}
	CHECK(WantedAt(model, kBriseis) == 2);
	CHECK(WantedAt(model, "VenueHiminbjorg") == 0);
	CHECK(model.Ships().ships.front().passengers.size() == 1);
	CHECK(model.Ships().ships.front().needs.empty());
	CHECK(answer(model.SetAutopilot(true)) == Result::OnPolicy);

	// Close to when they are due and still at a pad, the ship needs its player; late, they pay less.
	World::Party &party =
	    world.Registry()
	        .get<World::Parties>(Manifest::Host::HostedServices(*pSession).identities.Require(
	            Kind::Ship, ChosenShip(model.View())->shipId))
	        .parties.front();
	const std::uint64_t due = party.due;
	party.due = world.Clock().Step() + 12 * kHour;
	model.Refresh();
	CHECK(ChosenShip(model.View())->passengers.front().soon);
	CHECK(
	    model.Ships().ships.front().needs ==
	    std::vector<std::string>{std::string{Manifest::Client::kNeedsLanding}});
	party.due = 0;
	model.Refresh();
	CHECK(ChosenShip(model.View())->passengers.front().late);
	CHECK(ChosenShip(model.View())->passengers.front().fare < 2'000);
	party.due = due;

	// Brought there, they pay as the ship docks, and the player is told of it.
	const std::int64_t before = model.View().credits;
	REQUIRE(answer(model.Travel(kBriseis)) == Result::Succeeded);
	const std::int64_t charged = before - model.View().credits;
	for (std::uint64_t step = 0; step < kHour && ChosenShip(model.View())->dockedAt != kBriseis; ++step)
	{
		world.Step();
		model.Refresh();
	}
	world.Step();
	model.Refresh();
	const Manifest::Client::ShipRow &ship = *ChosenShip(model.View());
	REQUIRE(ship.dockedAt == kBriseis);
	CHECK(ship.passengers.empty());
	CHECK(ship.alighted == 2);
	CHECK(ship.fares == 2'000);
	CHECK(model.View().credits > before - charged);
	REQUIRE_FALSE(model.View().marks.empty());
	CHECK(model.View().marks.front().conduct == "PassengersBrought");
	CHECK(model.View().marks.front().otherId == "RegionPhestosHighlands");
}


TEST_CASE("A connected player sees who waits, takes them and puts them off as at home")
{
	Served served{"trading"};
	served.ProvisionPlayers();
	const std::unique_ptr<Manifest::Remote::Client> pRemote = served.Dial(served.ada);
	ClientModel model{
	    *pRemote,
	    {},
	    [](std::string_view scenario)
	    { return Manifest::Host::Validate({MANIFEST_MOD_DIRECTORY, {}, std::string{scenario}}); }};
	const std::string id = Wait(*served.pSession);
	const auto until = [&](auto done)
	{
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
		while (!done() && std::chrono::steady_clock::now() < deadline)
		{
			served.pServer->Poll(std::chrono::milliseconds{1});
			served.Step();
			model.Refresh();
		}
		return done();
	};
	model.WatchMarket(true);
	REQUIRE(until([&] { return !model.View().waiting.empty(); }));
	CHECK(model.View().waiting.front().destinationId == kBriseis);
	REQUIRE(model.BoardParty(id).status == Receipt::Status::Queued);
	REQUIRE(until([&] { return !model.Waiting(); }));
	CHECK(model.LastResult() == Result::Succeeded);
	REQUIRE(until([&] { return !ChosenShip(model.View())->passengers.empty(); }));
	CHECK(until([&] { return model.View().waiting.empty(); }));
	REQUIRE(model.PutOffParty(id).status == Receipt::Status::Queued);
	REQUIRE(until([&] { return !model.Waiting(); }));
	CHECK(model.LastResult() == Result::Succeeded);
	CHECK(until([&] { return ChosenShip(model.View())->passengers.empty(); }));
	CHECK(until([&] { return !model.View().marks.empty(); }));
	CHECK(model.View().marks.front().conduct == "PassengersFailed");
}
