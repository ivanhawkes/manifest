#include "TestHelpers.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <jettison/dock/Docks.h>
#include <jettison/host/Session.h>
#include <jettison/sim/SimWorld.h>
#include <manifest/space/Cruise.h>

#include <manifest/company/Company.h>
#include <manifest/content/Content.h>
#include <manifest/host/Start.h>
#include <manifest/policy/Policy.h>
#include <manifest/query/Query.h>
#include <manifest/travel/Travel.h>
#include <manifest/world/Periods.h>
#include <manifest/world/State.h>
#include <manifest/world/World.h>

using Manifest::Command::Actor;
using Manifest::Command::ActorKind;
using Manifest::Command::Receipt;
using Manifest::Command::Result;
using Manifest::World::BookingOutcome;
using Manifest::World::BookingState;
using Manifest::World::Failure;
using Manifest::World::Kind;
using Manifest::World::Leg;
using Manifest::World::PriorityClass;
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
const Actor kCy{ActorKind::Principal, "Cy"};
const Actor kDan{ActorKind::Principal, "Dan"};

// The governance scenario's owner of Dyflinn, a private highport, as these cases make one: a player
// who directs Cassiopea Mining, its operator, and has no company.
const Actor kOwen{ActorKind::Principal, "Owen"};
constexpr std::string_view kJorvik = "VenueJorvik";
constexpr std::string_view kDyflinn = "VenueDyflinn";

// Steps at 1/60 s, as the host runs: bounds a compressed journey between Glaukos and Cassiopea with
// room to spare, failing with its leg rather than hanging.
constexpr std::uint64_t kJourneySteps = std::uint64_t{60} * 60 * 12;


// The governance scenario as the host starts it, each player provisioned in order at Jorvik, so the
// n-th's company is Company<n> and ship Ship<n>, each ship cruising on its drive's time-compressed
// power law, and Owen directing Dyflinn's operator as bootstrap.
struct Hosted
{
	std::unique_ptr<Jettison::Host::Session> session;
	Jettison::Sim::SimWorld &world{session->World()};
	Manifest::Host::Services services{Manifest::Host::HostedServices(*session)};


	explicit Hosted(
	    std::vector<std::string> players = {"Ada"}, std::vector<std::filesystem::path> overlays = {})
	    : session{Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, std::move(overlays), "governance"})}
	{
		for (std::size_t at = 0; at < players.size(); ++at)
		{
			const std::string &name = players[at];
			REQUIRE(
			    Run(kHost, Company::kProvision, Company::kVersion,
			        Company::Provision{name, name, name + " Co", "Kestrel"}) == Result::Succeeded);
			world.Registry().get<Space::CruiseDrive>(Ship(ShipOf(at))).profile.reset();
		}
		entt::registry &registry = world.Registry();
		registry.emplace<World::Principal>(
		    services.identities.Create(registry, Kind::Principal, kOwen.id), kOwen.id);
		Organisation("OrganisationCassiopeaMining").principalId = kOwen.id;
	}


	static std::string ShipOf(std::size_t at)
	{
		return "Ship" + std::to_string(at + 1);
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


	Result SetTerms(
	    int priorityBps, std::vector<std::string> denied, const Actor &actor = kOwen,
	    std::string_view venueId = kDyflinn)
	{
		return Run(
		    actor, Travel::kSetTerms, Travel::kBookingVersion,
		    Travel::SetTerms{std::string{venueId}, priorityBps, std::move(denied)});
	}


	World::Terms Terms() const
	{
		return World::TermsOf(
		    world.Registry(), services.identities, kDyflinn,
		    services.fleet.Content().tuning.bookings.priorityBps);
	}


	// What a Book of the ship at Dyflinn costs at its fees and terms now.
	World::BookingPrice Quote(const std::string &shipId, PriorityClass priority) const
	{
		const Manifest::Content::ContentSet &content = services.fleet.Content();
		const World::Ship &record = world.Registry().get<World::Ship>(Ship(shipId));
		const std::optional<World::BookingPrice> price = World::PriceOf(
		    world.Registry().get<World::Fees>(Find(Kind::Market, std::string{kDyflinn})),
		    Terms().priorityBps, Manifest::Content::FeeClass(content, record.hullId),
		    Manifest::Content::FindHull(content, record.hullId)->occupants.value_or(0), true,
		    content.tuning.bookings.serviceHours, priority);
		REQUIRE(price);
		return *price;
	}


	Travel::Book Quoted(const std::string &shipId, PriorityClass priority = PriorityClass::Standard)
	{
		return {shipId, std::string{kDyflinn}, priority, Terms().revision, Quote(shipId, priority).cap};
	}


	Result Book(const Actor &actor, const Travel::Book &book)
	{
		return Run(actor, Travel::kBook, Travel::kBookingVersion, book);
	}


	Result Cancel(const Actor &actor, const std::string &shipId)
	{
		return Run(
		    actor, Travel::kCancelBooking, Travel::kBookingVersion, Travel::CancelBooking{shipId});
	}


	Result Go(const Actor &actor, const std::string &shipId, std::string_view venueId = kDyflinn)
	{
		return Run(
		    actor, Travel::kTravel, Travel::kVersion, Travel::Travel{shipId, std::string{venueId}});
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


	std::uint64_t HourSteps() const
	{
		return World::PeriodsOf(
		           world.FixedStep(), services.fleet.Content().tuning.economy.intervalSeconds)
		    .hourSteps;
	}


	// Passes to the end of the hour the world is in, when the berth fees and bookings are settled.
	void PassHour()
	{
		PassTo(World::LastStepOf(world.Clock().Step(), HourSteps()) + 1);
	}


	entt::entity Find(Kind kind, const std::string &id) const
	{
		const entt::entity found = services.identities.Find(kind, id);
		REQUIRE_MESSAGE(found != entt::null, id);
		return found;
	}


	entt::entity Ship(const std::string &shipId) const
	{
		return Find(Kind::Ship, shipId);
	}


	World::Organisation &Organisation(const std::string &id)
	{
		return world.Registry().get<World::Organisation>(Find(Kind::Organisation, id));
	}


	World::Booking &Booking(const std::string &shipId)
	{
		auto *pBooking = world.Registry().try_get<World::Booking>(Ship(shipId));
		REQUIRE(pBooking != nullptr);
		return *pBooking;
	}


	const World::Journey &Journey(const std::string &shipId) const
	{
		return world.Registry().get<World::Journey>(Ship(shipId));
	}


	std::int64_t &Balance(const std::string &companyId)
	{
		return world.Registry().get<World::Account>(Find(Kind::CompanyAccount, companyId)).balance;
	}


	// The venue's posted docking fee for the starter hull.
	std::int64_t PostedDocking(std::string_view venueId = kDyflinn) const
	{
		const World::ClassFees *pFees = World::Find(
		    world.Registry().get<World::Fees>(Find(Kind::Market, std::string{venueId})),
		    Manifest::Content::FeeClass(services.fleet.Content(), "HullLoneTraderStarter"));
		REQUIRE(pFees != nullptr);
		return pFees->docking;
	}


	void StepTo(const std::string &shipId, Leg leg)
	{
		for (std::uint64_t step = 0; step < kJourneySteps && Journey(shipId).leg != leg; ++step)
			Step();
		REQUIRE(Journey(shipId).leg == leg);
	}


	std::int64_t &Takings()
	{
		return world.Registry()
		    .get<World::Account>(Find(Kind::VenueAccount, std::string{kDyflinn}))
		    .balance;
	}


	// Steps until the ship's journey ends.
	void RunJourney(const std::string &shipId)
	{
		for (std::uint64_t step = 0; step < kJourneySteps && !Journey(shipId).Ended(); ++step)
			Step();
		REQUIRE(Journey(shipId).Ended());
	}


	// Fixture bootstrap: every pad at Dyflinn the starter fits held by a ship of no company's.
	std::vector<entt::entity> FillPads()
	{
		entt::registry &registry = world.Registry();
		const Travel::Fleet &fleet = services.fleet;
		std::vector<entt::entity> parked;
		for (entt::entity pad = fleet.FreePad(registry, kDyflinn, "HullLoneTraderStarter");
		     pad != entt::null; pad = fleet.FreePad(registry, kDyflinn, "HullLoneTraderStarter"))
		{
			const entt::entity other = registry.create();
			fleet.Park(world, other, pad, "HullLoneTraderStarter", "Company9");
			parked.push_back(other);
		}
		REQUIRE_FALSE(parked.empty());
		return parked;
	}


	// One of them leaves, flying on and out of the way once it has given its pad up.
	void Free(entt::entity parked)
	{
		world.Apply(Dock::ReleaseBerth{{}, parked, true});
		while (world.Registry().all_of<Dock::Docking>(parked))
			Step();
		world.Registry().destroy(parked);
	}


	// A connected ship's hour of berth at the venue, at its fees now.
	std::int64_t HourAt(std::string_view venueId, const std::string &shipId) const
	{
		const Manifest::Content::ContentSet &content = services.fleet.Content();
		const World::Ship &record = world.Registry().get<World::Ship>(Ship(shipId));
		const std::optional<World::BookingPrice> price = World::PriceOf(
		    world.Registry().get<World::Fees>(Find(Kind::Market, std::string{venueId})), 0,
		    Manifest::Content::FeeClass(content, record.hullId),
		    Manifest::Content::FindHull(content, record.hullId)->occupants.value_or(0), true, 1,
		    PriorityClass::Standard);
		REQUIRE(price);
		return price->perHour;
	}


	Dock::Stage Stage(const std::string &shipId) const
	{
		const auto *pDocking = world.Registry().try_get<Dock::Docking>(Ship(shipId));
		REQUIRE(pDocking != nullptr);
		return pDocking->stage;
	}
};
} // namespace


TEST_CASE("An owner's terms apply to later requests only, and an accepted booking keeps its price")
{
	Hosted hosted{{"Ada", "Bea"}};
	const std::int64_t adas = hosted.Balance("Company1");
	const Manifest::Content::BookingsTuning &tuning = hosted.services.fleet.Content().tuning.bookings;

	// Only Dyflinn's owner sets its terms, a private venue's alone, within the tuning's bounds.
	CHECK(hosted.SetTerms(0, {}, kAda) == Result::NotAuthorised);
	CHECK(hosted.SetTerms(0, {}, kOwen, "VenueNowhere") == Result::UnknownTarget);
	CHECK(hosted.SetTerms(0, {}, kOwen, kJorvik) == Result::NotAuthorised);
	hosted.Organisation("OrganisationGlaukosEastCouncil").principalId = kOwen.id;
	CHECK(hosted.SetTerms(0, {}, kOwen, kJorvik) == Result::NotBookable);
	CHECK(hosted.SetTerms(-1, {}) == Result::InvalidQuantity);
	CHECK(hosted.SetTerms(tuning.maxPriorityBps + 1, {}) == Result::RateTooHigh);
	CHECK(hosted.SetTerms(0, {"Company9"}) == Result::UnknownTarget);
	CHECK(hosted.Terms() == World::Terms{0, tuning.priorityBps, {}});

	// Ada books at the quote, its cap held from her account.
	const World::BookingPrice price = hosted.Quote("Ship1", PriorityClass::Standard);
	CHECK(price.cap == price.docking + price.perHour * tuning.serviceHours);
	REQUIRE(hosted.Book(kAda, hosted.Quoted("Ship1")) == Result::Succeeded);
	CHECK(hosted.Balance("Company1") == adas - price.cap);
	const World::Booking accepted = hosted.Booking("Ship1");
	CHECK(accepted.state == BookingState::Accepted);
	CHECK(accepted.companyId == "Company1");
	CHECK(accepted.lifeSupport);
	CHECK(accepted.cap == price.cap);
	CHECK(accepted.hours == tuning.serviceHours);

	// Then the owner denies both companies, makes priority dearer and doubles the berth fees.
	const Travel::Book stale = hosted.Quoted("Ship2");
	REQUIRE(hosted.SetTerms(20'000, {"Company2", "Company1", "Company2"}) == Result::Succeeded);
	CHECK(hosted.Terms() == World::Terms{1, 20'000, {"Company1", "Company2"}});
	World::Fees doubled =
	    hosted.world.Registry().get<World::Fees>(hosted.Find(Kind::Market, std::string{kDyflinn}));
	for (World::ClassFees &each : doubled.classes)
		each.berthPerHour *= 2;
	REQUIRE(
	    hosted.Run(
	        kOwen, Company::kSetFees, Company::kVersion,
	        Company::SetFees{std::string{kDyflinn}, doubled}) == Result::Succeeded);

	// Bea's quote is stale and her request is shown the new terms; at them she is denied, and so is
	// a journey there.
	CHECK(hosted.Book(kBea, stale) == Result::StaleRevision);
	const Manifest::Query::Snapshot seen =
	    Manifest::Query::Observe(hosted.world, hosted.services.identities, kBea);
	const auto market = std::ranges::find(
	    seen.markets, kDyflinn,
	    [](const Manifest::Query::MarketView &view) { return view.report.venueId; });
	if (market != seen.markets.end())
		CHECK(market->terms == hosted.Terms());
	CHECK(hosted.Book(kBea, hosted.Quoted("Ship2")) == Result::NotAuthorised);
	CHECK(hosted.Go(kBea, "Ship2") == Result::NotAuthorised);
	CHECK(hosted.Balance("Company2") == adas);

	// Ada's booking is honoured: she is admitted, pays no docking fee as she leaves, and her booking
	// takes the docking fee it was accepted at as she docks.
	CHECK(hosted.Booking("Ship1") == accepted);
	const std::int64_t takings = hosted.Takings();
	REQUIRE(hosted.Go(kAda, "Ship1") == Result::Succeeded);
	CHECK(hosted.Balance("Company1") == adas - price.cap);
	hosted.RunJourney("Ship1");
	REQUIRE(hosted.Journey("Ship1").leg == Leg::Arrived);
	CHECK(hosted.Booking("Ship1").state == BookingState::Visit);
	CHECK(hosted.Booking("Ship1").docked);
	CHECK(hosted.Booking("Ship1").taken == price.docking);
	CHECK(hosted.Takings() >= takings + price.docking);

	// Each hour of its stay is charged from the booking at its own price, not the doubled fees, and
	// none from her account.
	const std::int64_t before = hosted.Balance("Company1");
	hosted.PassHour();
	CHECK(hosted.Booking("Ship1").served == 1);
	CHECK(hosted.Booking("Ship1").taken == price.docking + price.perHour);
	CHECK(hosted.Balance("Company1") == before);

	// She leaves: the booking closes served as her berth is released, the rest of its cap returned to
	// her, and Jorvik charges her docking and her hour there.
	REQUIRE(hosted.Go(kAda, "Ship1", kJorvik) == Result::Succeeded);
	CHECK(
	    hosted.Balance("Company1") ==
	    before - hosted.PostedDocking(kJorvik) + price.cap - hosted.Booking("Ship1").taken);
	hosted.RunJourney("Ship1");
	const std::int64_t home = hosted.Balance("Company1") - hosted.HourAt(kJorvik, "Ship1");
	hosted.PassHour();
	const World::Booking &closed = hosted.Booking("Ship1");
	CHECK(closed.state == BookingState::Closed);
	CHECK(closed.outcome == BookingOutcome::Served);
	CHECK(closed.taken == price.docking + price.perHour * closed.served);
	CHECK(hosted.Balance("Company1") == home);
}


TEST_CASE("The owner's queue serves the priority class first, then by accepted order and ship ID")
{
	Hosted hosted{{"Ada", "Bea", "Cy", "Dan"}};
	std::vector<entt::entity> parked = hosted.FillPads();

	// Ada's and Cy's standard bookings are accepted in one step, Bea's priority one after; Dan has
	// none.
	const Travel::Book adas = hosted.Quoted("Ship1");
	const Travel::Book cys = hosted.Quoted("Ship3");
	const auto first =
	    hosted.services.requests.Submit(hosted.world, kCy, Travel::kBook, Travel::kBookingVersion, cys);
	const auto second = hosted.services.requests.Submit(
	    hosted.world, kAda, Travel::kBook, Travel::kBookingVersion, adas);
	hosted.Step();
	CHECK(hosted.services.requests.Outcome(kCy, first.sequence)->result == Result::Succeeded);
	CHECK(hosted.services.requests.Outcome(kAda, second.sequence)->result == Result::Succeeded);
	REQUIRE(hosted.Book(kBea, hosted.Quoted("Ship2", PriorityClass::Priority)) == Result::Succeeded);
	CHECK(hosted.Booking("Ship2").cap > hosted.Quote("Ship2", PriorityClass::Standard).cap);

	// Dan asks first, then the rest, and all wait.
	REQUIRE(hosted.Go(kDan, "Ship4") == Result::Succeeded);
	for (const auto &[actor, shipId] : {std::pair{kAda, "Ship1"}, {kBea, "Ship2"}, {kCy, "Ship3"}})
		REQUIRE(hosted.Go(actor, shipId) == Result::Succeeded);
	const std::vector<std::string> ships{"Ship1", "Ship2", "Ship3", "Ship4"};
	for (std::uint64_t step = 0;
	     step < kJourneySteps &&
	     std::ranges::any_of(
	         ships, [&](const std::string &each) { return hosted.Journey(each).leg != Leg::Arriving; });
	     ++step)
		hosted.Step();
	for (const std::string &shipId : ships)
		REQUIRE(hosted.Stage(shipId) == Dock::Stage::Queued);

	// Each pad freed goes to the next by the owner's rank.
	std::vector<std::string> served;
	for (std::size_t pad = 0; pad < ships.size(); ++pad)
	{
		hosted.Free(parked[pad]);
		for (int step = 0; step < 600 && served.size() == pad; ++step)
		{
			hosted.Step();
			for (const std::string &shipId : ships)
				if (hosted.Stage(shipId) != Dock::Stage::Queued &&
				    std::ranges::find(served, shipId) == served.end())
					served.push_back(shipId);
		}
	}
	CHECK(served == std::vector<std::string>{"Ship2", "Ship1", "Ship3", "Ship4"});
}


TEST_CASE("A booking closes cancelled, missed, refused or timed out, each its whole cap returned")
{
	SUBCASE("Cancelled, once")
	{
		Hosted hosted;
		const std::int64_t adas = hosted.Balance("Company1");
		REQUIRE(hosted.Book(kAda, hosted.Quoted("Ship1")) == Result::Succeeded);
		CHECK(hosted.Book(kAda, hosted.Quoted("Ship1")) == Result::AlreadyBooked);
		CHECK(hosted.Cancel(kOwen, "Ship1") == Result::NotAuthorised);
		REQUIRE(hosted.Cancel(kAda, "Ship1") == Result::Succeeded);
		CHECK(hosted.Booking("Ship1").outcome == BookingOutcome::Cancelled);
		CHECK(hosted.Balance("Company1") == adas);
		CHECK(hosted.Cancel(kAda, "Ship1") == Result::UnknownTarget);
	}
	SUBCASE("Missed: no visit in its arrival window")
	{
		// Fixture bootstrap: Owen runs Jorvik too, and berths it free, so the week Ada waits there
		// costs her nothing.
		Hosted hosted;
		hosted.Organisation("OrganisationGlaukosEastCouncil").principalId = kOwen.id;
		World::Fees free =
		    hosted.world.Registry().get<World::Fees>(hosted.Find(Kind::Market, std::string{kJorvik}));
		for (World::ClassFees &each : free.classes)
			each.berthPerHour = 0;
		free.berthPerOccupantHour = 0;
		REQUIRE(
		    hosted.Run(
		        kOwen, Company::kSetFees, Company::kVersion,
		        Company::SetFees{std::string{kJorvik}, free}) == Result::Succeeded);
		const std::int64_t adas = hosted.Balance("Company1");
		REQUIRE(hosted.Book(kAda, hosted.Quoted("Ship1")) == Result::Succeeded);
		const std::uint64_t arriveBy = hosted.Booking("Ship1").arriveBy;
		hosted.PassTo(arriveBy);
		CHECK(hosted.Booking("Ship1").state == BookingState::Accepted);
		hosted.PassTo(arriveBy + hosted.HourSteps() + 1);
		CHECK(hosted.Booking("Ship1").outcome == BookingOutcome::Missed);
		CHECK(hosted.Balance("Company1") == adas);
	}
	SUBCASE("Refused: the docks' own refusal, a hull no pad fits")
	{
		Hosted hosted;
		const std::int64_t adas = hosted.Balance("Company1");
		REQUIRE(hosted.Book(kAda, hosted.Quoted("Ship1")) == Result::Succeeded);
		REQUIRE(hosted.Go(kAda, "Ship1") == Result::Succeeded);
		while (hosted.Journey("Ship1").leg != Leg::Cruising)
			hosted.Step();

		// Fixture bootstrap: the ship made, to the docks, a vehicle no pad of Dyflinn's fits.
		const Manifest::Content::ContentSet &content = hosted.services.fleet.Content();
		const auto vast = std::ranges::find_if(
		    content.hulls, [&](const auto &hull)
		    { return !Manifest::Content::PadFits(content, kDyflinn, hull.hullId); });
		REQUIRE(vast != content.hulls.end());
		hosted.world.Registry().get<Dock::Vehicle>(hosted.Ship("Ship1")).definition =
		    Manifest::Content::RegistryName(vast->hullId);
		hosted.RunJourney("Ship1");
		CHECK(hosted.Journey("Ship1").failure == Failure::PadRefused);
		CHECK(hosted.Booking("Ship1").outcome == BookingOutcome::Refused);
		CHECK(hosted.Balance("Company1") == adas);
	}
	SUBCASE("Timed out: queued past its window, it gives its place up rather than wait on")
	{
		Hosted hosted;
		(void)hosted.FillPads();
		const std::int64_t adas = hosted.Balance("Company1");
		REQUIRE(hosted.Book(kAda, hosted.Quoted("Ship1")) == Result::Succeeded);
		REQUIRE(hosted.Go(kAda, "Ship1") == Result::Succeeded);
		while (hosted.Journey("Ship1").leg != Leg::Arriving)
			hosted.Step();
		REQUIRE(hosted.Stage("Ship1") == Dock::Stage::Queued);
		CHECK(hosted.Booking("Ship1").state == BookingState::Visit);

		// Fixture bootstrap: its queue window's end brought to now, rather than six hours queued.
		hosted.Booking("Ship1").queueBy = hosted.world.Clock().Step();
		hosted.RunJourney("Ship1");
		CHECK(hosted.Journey("Ship1").failure == Failure::QueueTimeout);
		CHECK(hosted.Booking("Ship1").outcome == BookingOutcome::TimedOut);
		CHECK(hosted.Balance("Company1") == adas);
		const auto *pDocking = hosted.world.Registry().try_get<Dock::Docking>(hosted.Ship("Ship1"));
		CHECK((pDocking == nullptr || pDocking->stage != Dock::Stage::Queued));
	}
}


TEST_CASE("A ship setting out takes nothing more aboard that step, and one loaded first flies with it")
{
	// Both requests run in one step, in the order sent, before the docks release the ship.
	const auto both = [](bool loadFirst)
	{
		Hosted hosted;
		entt::registry &registry = hosted.world.Registry();
		registry.get<World::Stock>(hosted.Find(Kind::Company, "Company1")).holdings = {
		    {std::string{kJorvik}, "ItemCopper", 5, 0}};
		registry.get<World::LifeSupport>(hosted.Ship("Ship1")).tanks.front() = 0.0;
		Manifest::Command::Requests &requests = hosted.services.requests;
		const auto go = [&]
		{
			return requests
			    .Submit(
			        hosted.world, kAda, Travel::kTravel, Travel::kVersion,
			        Travel::Travel{"Ship1", std::string{kDyflinn}})
			    .sequence;
		};
		const auto load = [&]
		{
			return requests
			    .Submit(
			        hosted.world, kAda, Company::kLoad, Company::kVersion,
			        Company::Move{"Ship1", std::string{kJorvik}, "ItemCopper", 2})
			    .sequence;
		};
		const std::uint64_t first = loadFirst ? load() : go();
		const std::uint64_t second = loadFirst ? go() : load();
		const std::uint64_t exchange = requests
		                                   .Submit(
		                                       hosted.world, kAda, Company::kExchange,
		                                       Company::kVersion, Company::Service{"Ship1"})
		                                   .sequence;
		hosted.Step();
		CHECK(requests.Outcome(kAda, first)->result == Result::Succeeded);
		CHECK(
		    requests.Outcome(kAda, second)->result ==
		    (loadFirst ? Result::Succeeded : Result::Travelling));
		CHECK(requests.Outcome(kAda, exchange)->result == Result::Travelling);
		CHECK(
		    registry.get<World::Cargo>(hosted.Ship("Ship1")).lots ==
		    (loadFirst ? std::vector<World::Lot>{{"ItemCopper", 2}} : std::vector<World::Lot>{}));
	};
	both(true);
	both(false);
}


TEST_CASE("A visit pays one docking fee, whatever becomes of its booking on the way")
{
	Hosted hosted;
	const std::int64_t adas = hosted.Balance("Company1");
	const std::int64_t posted = hosted.PostedDocking();
	REQUIRE(posted > 0);
	const auto setOut = [&]
	{
		REQUIRE(hosted.Go(kAda, "Ship1") == Result::Succeeded);
		hosted.StepTo("Ship1", Leg::Cruising);
	};
	const auto book = [&](PriorityClass priority)
	{ REQUIRE(hosted.Book(kAda, hosted.Quoted("Ship1", priority)) == Result::Succeeded); };
	const auto arrive = [&]
	{
		hosted.RunJourney("Ship1");
		REQUIRE(hosted.Journey("Ship1").leg == Leg::Arrived);
	};
	SUBCASE("Cancelled, it pays the fee posted as it set out, the same from a save")
	{
		book(PriorityClass::Standard);
		setOut();
		REQUIRE(hosted.Cancel(kAda, "Ship1") == Result::Succeeded);
		REQUIRE(hosted.Balance("Company1") == adas);
		Hosted loaded;
		loaded.world.Load(hosted.world.Save());
		arrive();
		loaded.RunJourney("Ship1");
		CHECK(hosted.Balance("Company1") == adas - posted);
		CHECK(loaded.world.StateHash() == hosted.world.StateHash());
	}
	SUBCASE("Missed, it pays as one unbooked")
	{
		book(PriorityClass::Standard);
		setOut();

		// Fixture bootstrap: its arrival window's end brought to now, rather than a week's cruise.
		hosted.Booking("Ship1").arriveBy = hosted.world.Clock().Step();
		arrive();
		CHECK(hosted.Booking("Ship1").outcome == BookingOutcome::Missed);
		CHECK(hosted.Balance("Company1") == adas - posted);
	}
	SUBCASE("Cancelled by a company that cannot pay, it owes the fee there")
	{
		book(PriorityClass::Standard);
		setOut();
		REQUIRE(hosted.Cancel(kAda, "Ship1") == Result::Succeeded);
		hosted.Balance("Company1") = posted - 1;
		arrive();
		CHECK(hosted.Balance("Company1") == 0);
		const auto *pArrears = hosted.world.Registry().try_get<World::Arrears>(hosted.Ship("Ship1"));
		REQUIRE(pArrears != nullptr);
		CHECK(pArrears->owed == 1);
		CHECK(pArrears->since + 1 == hosted.world.Clock().Step());
	}
	SUBCASE("Booked on the way, the fee it paid is credited to the booking")
	{
		setOut();
		REQUIRE(hosted.Balance("Company1") == adas - posted);
		book(PriorityClass::Priority);
		arrive();
		const World::Booking &booking = hosted.Booking("Ship1");
		CHECK(booking.docked);
		CHECK(booking.docking > posted);
		CHECK(booking.taken == booking.docking - posted);
	}
}


TEST_CASE("A booked visit ends as its ship leaves, and a return is asked for as any other's")
{
	Hosted hosted;
	REQUIRE(hosted.Book(kAda, hosted.Quoted("Ship1")) == Result::Succeeded);
	REQUIRE(hosted.Go(kAda, "Ship1") == Result::Succeeded);
	hosted.RunJourney("Ship1");
	REQUIRE(hosted.Booking("Ship1").docked);
	SUBCASE("Lifted by its pilot, and denied since")
	{
		REQUIRE(hosted.SetTerms(0, {"Company1"}) == Result::Succeeded);
		REQUIRE(
		    hosted.Run(kAda, Travel::kHelm, Travel::kHelmVersion, Travel::Helm{"Ship1", true}) ==
		    Result::Succeeded);
		REQUIRE(
		    hosted.Run(kAda, Travel::kUndock, Travel::kHelmVersion, Travel::Undock{"Ship1"}) ==
		    Result::Succeeded);
		CHECK(hosted.Booking("Ship1").outcome == BookingOutcome::Served);
		CHECK(hosted.Go(kAda, "Ship1") == Result::NotAuthorised);
	}
	SUBCASE("Setting out on a journey")
	{
		REQUIRE(hosted.Go(kAda, "Ship1", kJorvik) == Result::Succeeded);
		CHECK(hosted.Booking("Ship1").outcome == BookingOutcome::Served);
	}
}


TEST_CASE("A station that cannot connect the life support it sold refunds the booking, a breach")
{
	// Dyflinn with one connection, which Bea, unbooked, takes first.
	Hosted hosted{{"Ada", "Bea"}, {MANIFEST_BOOKINGS_OVERLAY}};
	REQUIRE(hosted.Go(kBea, "Ship2") == Result::Succeeded);
	hosted.RunJourney("Ship2");
	REQUIRE(hosted.Journey("Ship2").leg == Leg::Arrived);
	hosted.Step();
	REQUIRE(
	    hosted.world.Registry().get<World::LifeSupport>(hosted.Ship("Ship2")).connectedTo == kDyflinn);

	const std::int64_t adas = hosted.Balance("Company1");
	REQUIRE(hosted.Book(kAda, hosted.Quoted("Ship1")) == Result::Succeeded);
	REQUIRE(hosted.Booking("Ship1").lifeSupport);
	REQUIRE(hosted.Go(kAda, "Ship1") == Result::Succeeded);
	hosted.RunJourney("Ship1");
	REQUIRE(hosted.Journey("Ship1").leg == Leg::Arrived);
	const std::int64_t takings = hosted.Takings();
	const std::int64_t docking = hosted.Booking("Ship1").docking;
	REQUIRE(hosted.Booking("Ship1").taken == docking);

	// The hour finds it unconnected: everything it took comes back, the hour charged as any other
	// unconnected ship's.
	const World::ClassFees *pFees = World::Find(
	    hosted.world.Registry().get<World::Fees>(hosted.Find(Kind::Market, std::string{kDyflinn})),
	    Manifest::Content::FeeClass(hosted.services.fleet.Content(), "HullLoneTraderStarter"));
	REQUIRE(pFees != nullptr);
	hosted.PassHour();
	CHECK(hosted.Booking("Ship1").outcome == BookingOutcome::Breached);
	CHECK(hosted.Booking("Ship1").taken == 0);
	CHECK(hosted.Balance("Company1") == adas - pFees->berthPerHour);
	CHECK(hosted.Takings() < takings);
}


TEST_CASE("A ship denied while on its way is refused at the pad, its journey failing Denied")
{
	Hosted hosted;
	REQUIRE(hosted.Go(kAda, "Ship1") == Result::Succeeded);
	while (hosted.Journey("Ship1").leg != Leg::Cruising)
		hosted.Step();
	REQUIRE(hosted.SetTerms(0, {"Company1"}) == Result::Succeeded);
	hosted.RunJourney("Ship1");
	CHECK(hosted.Journey("Ship1").failure == Failure::Denied);
	CHECK(hosted.world.Registry().get<World::Ship>(hosted.Ship("Ship1")).dockedAt.empty());
}


TEST_CASE("A tug takes a ship past a nearer private port that denies its company")
{
	for (const bool denied : {false, true})
	{
		CAPTURE(denied);
		Hosted hosted;
		REQUIRE(hosted.Go(kAda, "Ship1") == Result::Succeeded);
		hosted.StepTo("Ship1", Leg::Cruising);
		if (denied)
			REQUIRE(hosted.SetTerms(0, {"Company1"}) == Result::Succeeded);
		hosted.RunJourney("Ship1");
		if (!denied)
		{
			// Lifted off at Dyflinn with no air, it is brought back there.
			REQUIRE(hosted.Go(kAda, "Ship1", "VenueJorvik") == Result::Succeeded);
			hosted.StepTo("Ship1", Leg::Clearing);
		}
		const entt::entity ship = hosted.Ship("Ship1");
		std::ranges::fill(hosted.world.Registry().get<World::LifeSupport>(ship).tanks, 0.0);
		hosted.Step();
		hosted.Step();
		REQUIRE(hosted.Journey("Ship1").Towed());
		CHECK((hosted.Journey("Ship1").venueId == kDyflinn) == !denied);
		hosted.RunJourney("Ship1");
		CHECK(hosted.Journey("Ship1").leg == Leg::Arrived);
	}
}


TEST_CASE("A standing job routes round a private port that denies its company")
{
	// The venues Ada's job chooses to trade between in its first minute, with Dyflinn denying her or
	// not.
	const auto chosen = [](bool denied)
	{
		Hosted hosted;
		if (denied)
			REQUIRE(hosted.SetTerms(0, {"Company1"}) == Result::Succeeded);
		REQUIRE(
		    hosted.Run(
		        kAda, Manifest::Policy::kSet, Manifest::Policy::kVersion,
		        Manifest::Policy::Set{"Ship1", true, 0, 0, 0, false, 0, 0}) == Result::Succeeded);
		std::vector<std::string> venues;
		for (int step = 0; step < 3'600; ++step)
		{
			hosted.Step();
			if (const auto *pJob = hosted.world.Registry().try_get<World::Job>(hosted.Ship("Ship1")))
				for (const std::string &venueId : {pJob->sourceId, pJob->destinationId})
					if (!venueId.empty() && std::ranges::find(venues, venueId) == venues.end())
						venues.push_back(venueId);
		}
		return venues;
	};
	const std::vector<std::string> open = chosen(false);
	CAPTURE(open);
	REQUIRE(std::ranges::find(open, kDyflinn) != open.end());
	const std::vector<std::string> closed = chosen(true);
	CAPTURE(closed);
	CHECK(std::ranges::find(closed, kDyflinn) == closed.end());
}


TEST_CASE("A booking saved on either side of its acceptance and of its visit loads as it was")
{
	Hosted hosted;
	const std::int64_t adas = hosted.Balance("Company1");
	const Travel::Book book = hosted.Quoted("Ship1");
	const auto submitted = hosted.services.requests.Submit(
	    hosted.world, kAda, Travel::kBook, Travel::kBookingVersion, book);
	const std::vector<std::byte> pending = hosted.world.Save();
	hosted.Step();
	REQUIRE(hosted.Booking("Ship1").state == BookingState::Accepted);
	const std::vector<std::byte> accepted = hosted.world.Save();

	// Loaded before it was accepted, it is accepted the same, and paid for once.
	Hosted early;
	early.world.Load(pending);
	early.Step();
	CHECK(early.world.StateHash() == hosted.world.StateHash());
	CHECK(early.Booking("Ship1") == hosted.Booking("Ship1"));
	CHECK(early.Balance("Company1") == adas - book.most);

	// The request retried is answered from the ledger and pays nothing more.
	const Receipt retried = early.services.requests.Admit(
	    early.world, kAda, submitted.sequence, std::string{Travel::kBook}, Travel::kBookingVersion,
	    Jettison::Serialise::BinaryArchive::Write(
	        book, Jettison::Serialise::FormatVersion{Travel::kBookingVersion}));
	CHECK(retried.status == Receipt::Status::Completed);
	CHECK(retried.result == Result::Succeeded);
	early.Step();
	CHECK(early.Balance("Company1") == adas - book.most);

	// Loaded after, its visit and its hours go as the one saved.
	Hosted late;
	late.world.Load(accepted);
	CHECK(late.Booking("Ship1") == hosted.Booking("Ship1"));
	for (Hosted *pEach : {&hosted, &late})
	{
		REQUIRE(pEach->Go(kAda, "Ship1") == Result::Succeeded);
		pEach->RunJourney("Ship1");
	}
	CHECK(late.world.StateHash() == hosted.world.StateHash());
	REQUIRE(hosted.Booking("Ship1").state == BookingState::Visit);
	const std::vector<std::byte> visiting = hosted.world.Save();
	Hosted docked;
	docked.world.Load(visiting);
	hosted.PassHour();
	docked.PassHour();
	CHECK(docked.world.StateHash() == hosted.world.StateHash());
	CHECK(docked.Booking("Ship1").served == 1);

	// After its visit, closed, as well.
	REQUIRE(hosted.Cancel(kAda, "Ship1") == Result::Succeeded);
	Hosted after;
	after.world.Load(hosted.world.Save());
	CHECK(after.Booking("Ship1") == hosted.Booking("Ship1"));
	CHECK(after.Booking("Ship1").outcome == BookingOutcome::Cancelled);
}


TEST_CASE("A save whose booking or terms break their rules does not load")
{
	Hosted hosted;
	REQUIRE(hosted.Book(kAda, hosted.Quoted("Ship1")) == Result::Succeeded);
	REQUIRE(hosted.SetTerms(0, {"Company1"}) == Result::Succeeded);
	World::Booking &booking = hosted.Booking("Ship1");
	const World::Booking kept = booking;
	const auto refused = [&]
	{
		Hosted loaded;
		CHECK_THROWS(loaded.world.Load(hosted.world.Save()));
	};
	booking.taken = booking.cap + 1;
	refused();
	booking = kept;
	booking.cap += 1;
	refused();
	booking = kept;
	booking.outcome = BookingOutcome::Served;
	refused();
	booking = kept;
	booking.companyId = "Company9";
	refused();
	booking = kept;
	World::Terms &terms =
	    hosted.world.Registry().get<World::Terms>(hosted.Find(Kind::Market, std::string{kDyflinn}));
	terms.denied = {"Company9"};
	refused();
	terms.denied = {"Company1", "Company1"};
	refused();
	terms.denied = {"Company1"};
	terms.priorityBps = -1;
	refused();
}
