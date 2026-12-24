#include "TestHelpers.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <jettison/host/Session.h>
#include <jettison/sim/SimWorld.h>
#include <manifest/space/Cruise.h>

#include <manifest/company/Company.h>
#include <manifest/content/Content.h>
#include <manifest/host/Start.h>
#include <manifest/policy/Policy.h>
#include <manifest/travel/Passengers.h>
#include <manifest/travel/Travel.h>
#include <manifest/world/LifeSupport.h>
#include <manifest/world/Social.h>
#include <manifest/world/State.h>

using Manifest::Command::Actor;
using Manifest::Command::ActorKind;
using Manifest::Command::Result;
using Manifest::World::Kind;
using Manifest::World::Party;
namespace Company = Manifest::Company;
namespace Policy = Manifest::Policy;
namespace Travel = Manifest::Travel;
namespace World = Manifest::World;

namespace
{
const Actor kAda{ActorKind::Principal, "Ada"};
const Actor kBea{ActorKind::Principal, "Bea"};
constexpr std::string_view kPhestos = "VenueKaupangr";
constexpr std::string_view kBriseis = "VenueBreidablik";
constexpr std::string_view kDeeps = "VenueHiminbjorg";
constexpr std::string_view kHighlands = "RegionPhestosHighlands";

// Steps of the host's sixtieth of a second.
constexpr std::uint64_t kHour = std::uint64_t{60} * 60 * 60;
constexpr std::uint64_t kDay = 24 * kHour;


// The trading scenario with Ada's ship, and Bea's, docked at Phestos, their journeys minutes long (the
// drive's power law).
struct Hosted
{
	std::unique_ptr<Jettison::Host::Session> session;
	Jettison::Sim::SimWorld &world{session->World()};
	Manifest::Host::Services services{Manifest::Host::HostedServices(*session)};

	// The companies' credits as their activities add up to, by what each was.
	std::map<std::string, std::int64_t, std::less<>> told;


	explicit Hosted(
	    const std::string &scenario = "trading", std::vector<std::filesystem::path> overlays = {})
	    : session{Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, std::move(overlays), scenario})}
	{
		for (const char *pName : {"Ada", "Bea"})
			REQUIRE(
			    Run({ActorKind::Administrator, "Host"}, Company::kProvision, Company::kVersion,
			        Company::Provision{pName, pName, std::string{pName} + " Co", "Kestrel"}) ==
			    Result::Succeeded);
		for (const char *pShip : {"Ship1", "Ship2"})
			Get<Manifest::Space::CruiseDrive>(pShip).profile.reset();
	}


	template <typename T>
	Result Run(const Actor &actor, std::string_view command, std::uint32_t version, const T &payload)
	{
		const auto submitted = services.requests.Submit(world, actor, command, version, payload);
		REQUIRE(submitted.receipt.status == Manifest::Command::Receipt::Status::Queued);
		world.Step();
		Take();
		const auto completed = services.requests.Outcome(actor, submitted.sequence);
		REQUIRE(completed);
		return completed->result;
	}


	void Take()
	{
		for (const Jettison::Sim::SimEvent &raised : world.Events().Take())
			if (const auto *pActivity = raised.event.try_cast<World::Activity>())
				told[std::string{pActivity->what}] += pActivity->credits;
	}


	Result Board(
	    const std::string &partyId, const Actor &actor = kAda, const std::string &ship = "Ship1")
	{
		return Run(actor, Travel::kBoard, Travel::kPassengersVersion, Travel::Board{partyId, ship});
	}


	Result PutOff(
	    const std::string &partyId, const Actor &actor = kAda, const std::string &ship = "Ship1")
	{
		return Run(actor, Travel::kPutOff, Travel::kPassengersVersion, Travel::PutOff{partyId, ship});
	}


	Result SetPolicy(bool enabled)
	{
		return Run(
		    kAda, Policy::kSet, Policy::kVersion, Policy::Set{.shipId = "Ship1", .enabled = enabled});
	}


	Result SetOut(std::string_view venueId)
	{
		return Run(
		    kAda, Travel::kTravel, Travel::kVersion, Travel::Travel{"Ship1", std::string{venueId}});
	}


	void Forward(std::uint64_t steps)
	{
		const std::uint64_t until = world.Clock().Step() + steps;
		while (world.Clock().Step() < until)
		{
			world.FastForward(until);
			Take();
		}
	}


	// To the end of the journey under way, docked there.
	void Land()
	{
		for (std::uint64_t step = 0; step < 12 * kHour && !Get<World::Journey>().Ended(); ++step)
		{
			world.Step();
			Take();
		}
		REQUIRE(Get<World::Journey>().leg == World::Leg::Arrived);
	}


	void Fly(std::string_view venueId)
	{
		REQUIRE(SetOut(venueId) == Result::Succeeded);
		Land();
	}


	template <typename T> T &Get(std::string_view shipId = "Ship1")
	{
		return world.Registry().get<T>(services.identities.Find(Kind::Ship, shipId));
	}


	std::int64_t &Balance(Kind kind, std::string_view id)
	{
		return world.Registry().get<World::Account>(services.identities.Find(kind, id)).balance;
	}


	const std::vector<Party> &At(Kind kind, std::string_view id) const
	{
		static const std::vector<Party> kNone;
		const auto *pParties =
		    world.Registry().try_get<const World::Parties>(services.identities.Find(kind, id));
		return pParties ? pParties->parties : kNone;
	}


	const std::vector<Party> &Aboard() const
	{
		return At(Kind::Ship, "Ship1");
	}


	// Fixture bootstrap: a party of the Highlands' waiting at Phestos, its fare taken from their
	// households as one the world lists is.
	std::string Wait(std::string_view to, std::uint32_t people = 2, std::int64_t fare = 2'000)
	{
		Balance(Kind::HouseholdAccount, kHighlands) -= fare;
		const std::string id = services.identities.MustIssue(Kind::Party);
		const std::uint64_t now = world.Clock().Step();
		world.Registry()
		    .get_or_emplace<World::Parties>(services.identities.Find(Kind::Market, kPhestos))
		    .parties.push_back(
		        {id, std::string{kHighlands}, std::string{kPhestos}, std::string{to}, people, fare,
		         now + 2 * kDay, now + 3 * kDay});
		return id;
	}


	// Every credit the world holds: the accounts', the buy orders' escrow, the wages reserved and the
	// fares.
	std::int64_t Credits() const
	{
		const entt::registry &registry = world.Registry();
		std::int64_t total = 0;
		for (const auto [entity, account] : registry.view<const World::Account>().each())
			total += account.balance;
		for (const auto [entity, order] : registry.view<const World::Order>().each())
			total += order.escrow;
		for (const auto [entity, production] : registry.view<const World::Production>().each())
			for (const World::Batch &batch : production.batches)
				total += batch.wages - batch.paid;
		for (const auto [entity, parties] : registry.view<const World::Parties>().each())
			for (const Party &party : parties.parties)
				total += party.fare;
		return total;
	}


	std::vector<World::Mark> Marks()
	{
		const auto *pSocial = world.Registry().try_get<const World::SocialScore>(
		    services.identities.Find(Kind::Company, "Company1"));
		return pSocial ? pSocial->marks : std::vector<World::Mark>{};
	}


	double AirDays()
	{
		return World::AirOf(
		           world.Registry(), services.fleet.Content(),
		           services.identities.Find(Kind::Ship, "Ship1"))
		    .Days();
	}
};
} // namespace


TEST_CASE("Each station lists a few parties, their fares taken from their regions and given back")
{
	Hosted hosted;
	const std::int64_t credits = hosted.Credits();
	double population = 0.0;
	for (const auto [entity, region] : hosted.world.Registry().view<const World::Region>().each())
		population += region.population;
	hosted.Forward(kHour);
	const Manifest::Content::ContentSet &content = hosted.services.fleet.Content();
	const Manifest::Content::ScenarioDefinition &scenario =
	    Manifest::Content::SelectedScenario(content);
	std::size_t waiting = 0;
	for (const Manifest::Content::VenueDefinition &venue : scenario.venues)
		for (const Party &party : hosted.At(Kind::Market, venue.venueId))
		{
			++waiting;
			CHECK(party.originId == venue.venueId);
			CHECK(party.destinationId != venue.venueId);
			CHECK(party.people >= 1);
			CHECK(party.people <= content.tuning.passengers.sizes.size());

			// Each pays more than a tenth of the good a person sells for, and is due after they would
			// have given up.
			CHECK(party.fare >= 250 * party.people);
			CHECK(party.until == kHour - 1 + 2 * kDay);
			CHECK(party.due > party.until + kDay);
		}
	CHECK(waiting >= scenario.venues.size() - 2);
	CHECK(hosted.Credits() == credits);

	std::map<std::string, std::size_t, std::less<>> seen;
	std::size_t most = 0;
	for (int hour = 0; hour < 72; ++hour)
	{
		hosted.Forward(kHour);
		for (const Manifest::Content::VenueDefinition &venue : scenario.venues)
		{
			const std::vector<Party> &here = hosted.At(Kind::Market, venue.venueId);
			most = std::max(most, here.size());
			for (const Party &party : here)
			{
				CHECK(party.until > hosted.world.Clock().Step() - 1);
				const auto *pTo = Manifest::Content::FindVenue(content, party.destinationId);
				seen[party.partyId] = pTo->planetId == venue.planetId ? 0 : 1;
			}
		}
	}
	CHECK(most == content.tuning.passengers.mostWaiting);
	const auto far = std::ranges::count(seen, 1U, [](const auto &each) { return each.second; });
	CHECK(far > static_cast<std::ptrdiff_t>(seen.size() / 2));
	CHECK(far < static_cast<std::ptrdiff_t>(seen.size()));
	CHECK(hosted.Credits() == credits);
	double after = 0.0;
	for (const auto [entity, region] : hosted.world.Registry().view<const World::Region>().each())
		after += region.population;
	CHECK(after == population);

	// The same world comes of the same start, stepped or passed over.
	Hosted again;
	again.Forward(73 * kHour);
	CHECK(again.world.StateHash() == hosted.world.StateHash());
}


TEST_CASE("A region too poor sends no one, and a scenario without passengers has none")
{
	Hosted hosted;
	for (const auto [entity, identity, account] :
	     hosted.world.Registry().view<const World::Identity, World::Account>().each())
		if (identity.kind == Kind::HouseholdAccount)
			account.balance = 0;
	hosted.Balance(Kind::HouseholdAccount, kHighlands) = 5'000'000;
	hosted.Forward(kHour);
	CHECK_FALSE(hosted.At(Kind::Market, kPhestos).empty());
	CHECK(hosted.At(Kind::Market, "VenueAndvari").empty());

	Hosted none{"governance"};
	none.Forward(2 * kHour);
	CHECK(none.world.Registry().view<const World::Parties>().empty());
	CHECK(none.services.identities.LastIssued(Kind::Party) == 0);
}


TEST_CASE("A party brought in time pays its fare, moves nobody and earns its carrier a mark")
{
	Hosted hosted;
	const std::string id = hosted.Wait(kBriseis);
	const std::int64_t credits = hosted.Credits();
	const double population =
	    hosted.world.Registry()
	        .get<const World::Region>(hosted.services.identities.Find(Kind::Region, kHighlands))
	        .population;
	REQUIRE(hosted.Board(id) == Result::Succeeded);
	REQUIRE(hosted.Aboard().size() == 1);
	CHECK(hosted.Aboard().front().partyId == id);

	// It calls elsewhere on the way, and they stay aboard.
	hosted.Fly(kDeeps);
	hosted.Forward(60);
	REQUIRE(hosted.Aboard().size() == 1);
	CHECK(hosted.told["fare"] == 0);
	hosted.Fly(kBriseis);
	CHECK(hosted.Aboard().empty());
	CHECK(hosted.told["fare"] == 2'000);
	CHECK(hosted.Credits() == credits);
	CHECK(
	    hosted.Marks() == std::vector<World::Mark>{
	                          {World::Conduct::PassengersBrought, 10, hosted.world.Clock().Step() - 1,
	                           std::string{kHighlands}}});
	CHECK(
	    hosted.world.Registry()
	        .get<const World::Region>(hosted.services.identities.Find(Kind::Region, kHighlands))
	        .population == population);

	// Another the same week pays as well and earns no second mark (D-215).
	hosted.Fly(kPhestos);
	REQUIRE(hosted.Board(hosted.Wait(kDeeps)) == Result::Succeeded);
	hosted.Fly(kDeeps);
	CHECK(hosted.told["fare"] == 4'000);
	CHECK(hosted.Marks().size() == 1);
}


TEST_CASE("A late party pays less by the hour, then nothing, and the rest is its region's again")
{
	constexpr std::uint64_t kLate = 2 * kDay;
	Party party{"Party1", "R", "A", "B", 1, 1'000, 0, 100};
	CHECK(World::FareAt(party, 100, kLate) == 1'000);
	CHECK(World::FareAt(party, 100 + kLate / 4, kLate) == 750);
	CHECK(World::FareAt(party, 100 + kLate, kLate) == 0);
	CHECK(World::FareAt(party, 100 + 9 * kLate, kLate) == 0);

	Hosted hosted;
	hosted.Forward(kLate);
	REQUIRE(hosted.Board(hosted.Wait(kBriseis)) == Result::Succeeded);
	const std::int64_t credits = hosted.Credits();
	REQUIRE(hosted.SetOut(kBriseis) == Result::Succeeded);
	Party &aboard = hosted.Get<World::Parties>().parties.front();
	aboard.until = 0;
	aboard.due = hosted.world.Clock().Step() - kLate / 2;
	hosted.Land();
	CHECK(hosted.Aboard().empty());
	CHECK(hosted.told["fare"] < 1'000);
	CHECK(hosted.told["fare"] > 900);
	CHECK(hosted.Credits() == credits);
	CHECK(hosted.Marks().empty());
}


TEST_CASE("A party put off short of its station, or never brought, pays nothing and costs a mark")
{
	Hosted hosted;
	const std::string id = hosted.Wait(kBriseis);
	const std::int64_t credits = hosted.Credits();
	REQUIRE(hosted.Board(id) == Result::Succeeded);
	CHECK(hosted.PutOff(id, kBea) == Result::NotAuthorised);
	CHECK(hosted.PutOff(id, kBea, "Ship2") == Result::UnknownTarget);
	CHECK(hosted.PutOff("Party99999") == Result::UnknownTarget);
	hosted.Fly(kDeeps);
	const std::int64_t households = hosted.Balance(Kind::HouseholdAccount, kHighlands);
	CHECK(hosted.PutOff(id) == Result::Succeeded);
	CHECK(hosted.Aboard().empty());
	CHECK(hosted.Balance(Kind::HouseholdAccount, kHighlands) >= households + 1'900);
	CHECK(hosted.told["fare"] == 0);
	REQUIRE(hosted.Marks().size() == 1);
	CHECK(hosted.Marks().front().conduct == World::Conduct::PassengersFailed);
	CHECK(hosted.Marks().front().points == -20);

	// One never brought leaves as its fare runs out, or, in space then, at the next dock.
	hosted.Fly(kPhestos);
	for (const bool inSpace : {false, true})
	{
		CAPTURE(inSpace);
		REQUIRE(hosted.Board(hosted.Wait(kBriseis)) == Result::Succeeded);
		if (inSpace)
			REQUIRE(hosted.SetOut(kDeeps) == Result::Succeeded);
		Party &aboard = hosted.Get<World::Parties>().parties.front();
		aboard.until = 0;
		aboard.due = hosted.world.Clock().Step() + 600 - 2 * kDay;
		hosted.Forward(599);
		CHECK(hosted.Aboard().size() == 1);
		hosted.Forward(2);
		CHECK(hosted.Aboard().size() == (inSpace ? 1 : 0));
		if (inSpace)
			hosted.Land();
		CHECK(hosted.Aboard().empty());
	}
	CHECK(hosted.Marks().size() == 3);
	CHECK(hosted.told["fare"] == 0);
	CHECK(hosted.Credits() == credits);
}


TEST_CASE("No carrier is marked for a party whose station has gone")
{
	Hosted hosted;
	const std::string id = hosted.Wait(kBriseis);
	REQUIRE(hosted.Board(id) == Result::Succeeded);
	hosted.world.Registry()
	    .get<World::Broker>(hosted.services.identities.Find(Kind::Broker, kBriseis))
	    .operatorId.clear();
	CHECK(hosted.PutOff(id) == Result::Succeeded);
	CHECK(hosted.Marks().empty());
}


TEST_CASE("The first company to take a party has it, on a ship with the room, the air and a pilot")
{
	Hosted hosted;
	const std::string id = hosted.Wait(kBriseis);
	CHECK(hosted.Board(id, kBea) == Result::NotAuthorised);
	CHECK(hosted.Board(id, kAda, "Ship99") == Result::UnknownTarget);
	CHECK(hosted.Board("Party99999") == Result::UnknownTarget);

	// Four totes a head.
	auto &cargo = hosted.Get<World::Cargo>();
	cargo.lots = {{"ItemFurs", 153}};
	CHECK(hosted.Board(id) == Result::CapacityExceeded);
	hosted.Get<World::Cargo>().lots = {{"ItemFurs", 152}};

	// Air for three to the station, and a day.
	std::vector<double> &cartridges = hosted.Get<World::LifeSupport>().cartridges;
	const std::vector<double> full = cartridges;
	std::ranges::fill(cartridges, 0.0);
	cartridges.front() = 2.9;
	CHECK(hosted.Board(id) == Result::InsufficientAir);
	hosted.Get<World::LifeSupport>().cartridges = full;

	REQUIRE(hosted.Board(id) == Result::Succeeded);
	CHECK(hosted.Board(id, kBea, "Ship2") == Result::Closed);
	CHECK(hosted.SetPolicy(true) == Result::OnPolicy);
	const entt::entity ship = hosted.services.identities.Find(Kind::Ship, "Ship1");
	CHECK(hosted.services.identities.FreeLitres(hosted.world.Registry(), ship) == 0);

	const std::string elsewhere = hosted.Wait(kDeeps);
	REQUIRE(hosted.SetOut(kBriseis) == Result::Succeeded);
	hosted.Forward(60 * 60);
	CHECK(hosted.Board(elsewhere) == Result::NotDocked);
	CHECK(hosted.PutOff(id) == Result::NotDocked);
	hosted.Land();
	CHECK(hosted.Board(elsewhere) == Result::WrongVenue);
}


TEST_CASE("A ship flying itself takes no one aboard")
{
	Hosted hosted;
	const std::string id = hosted.Wait(kBriseis);
	hosted.world.Registry()
	    .emplace_or_replace<World::Policy>(hosted.services.identities.Find(Kind::Ship, "Ship1"))
	    .enabled = true;
	CHECK(hosted.Board(id) == Result::OnPolicy);
}


TEST_CASE("Two companies asking for one party in one step: the first has it")
{
	Hosted hosted;
	const std::string id = hosted.Wait(kBriseis);
	const auto bea = hosted.services.requests.Submit(
	    hosted.world, kBea, Travel::kBoard, Travel::kPassengersVersion, Travel::Board{id, "Ship2"});
	const auto ada = hosted.services.requests.Submit(
	    hosted.world, kAda, Travel::kBoard, Travel::kPassengersVersion, Travel::Board{id, "Ship1"});
	hosted.world.Step();
	CHECK(hosted.services.requests.Outcome(kBea, bea.sequence)->result == Result::Succeeded);
	CHECK(hosted.services.requests.Outcome(kAda, ada.sequence)->result == Result::Closed);
	CHECK(hosted.At(Kind::Ship, "Ship2").size() == 1);
	CHECK(hosted.Aboard().empty());
}


TEST_CASE("Passengers breathe the ship's air, weigh on it, and are no cargo of its company's")
{
	Hosted hosted;
	const entt::entity ship = hosted.services.identities.Find(Kind::Ship, "Ship1");
	const auto tonnes = [&]
	{
		return Travel::TonnesAboard(
		    hosted.world.Registry(), hosted.services.identities, hosted.services.fleet.Content(), ship);
	};
	const double alone = hosted.AirDays();
	const double empty = tonnes();
	REQUIRE(hosted.Board(hosted.Wait(kBriseis)) == Result::Succeeded);
	CHECK(hosted.AirDays() == doctest::Approx(alone / 3.0));
	CHECK(tonnes() == doctest::Approx(empty + 0.2));
	CHECK(hosted.Get<World::Cargo>().lots.empty());
	CHECK(
	    hosted.Run(
	        kAda, Company::kUnload, Company::kVersion,
	        Company::Move{"Ship1", std::string{kPhestos}, "ItemPassengers", 1}) != Result::Succeeded);

	// Three draw in space what one did three times as long.
	REQUIRE(hosted.SetOut(kBriseis) == Result::Succeeded);
	hosted.Forward(60 * 60);
	REQUIRE(hosted.Get<World::Ship>().dockedAt.empty());
	const double before = hosted.Get<World::LifeSupport>().cartridges.front();
	hosted.Forward(600);
	CHECK(
	    before - hosted.Get<World::LifeSupport>().cartridges.front() ==
	    doctest::Approx(3.0 * 600.0 / static_cast<double>(kDay)));
}


TEST_CASE("A rescued ship's passengers come with it, and are left air of their own")
{
	Hosted hosted;
	REQUIRE(hosted.Board(hosted.Wait(kBriseis)) == Result::Succeeded);
	REQUIRE(hosted.SetOut(kBriseis) == Result::Succeeded);
	hosted.Forward(60 * 60);
	std::ranges::fill(hosted.Get<World::LifeSupport>().tanks, 0.0);
	hosted.Forward(2);
	REQUIRE(hosted.Get<World::Journey>().Towed());
	hosted.Land();
	const std::string &at = hosted.Get<World::Ship>().dockedAt;
	if (at != kBriseis)
	{
		CHECK(hosted.Aboard().size() == 1);
		CHECK(hosted.AirDays() == doctest::Approx(10.0));
		hosted.Fly(kBriseis);
	}
	CHECK(hosted.Aboard().empty());
	CHECK(hosted.told["fare"] > 0);
}


TEST_CASE("Raiders take cargo and leave the passengers")
{
	Hosted hosted{"trading", {MANIFEST_RAIDERS_OVERLAY}};
	REQUIRE(hosted.Board(hosted.Wait(kBriseis)) == Result::Succeeded);
	hosted.Get<World::Cargo>().lots = {{"ItemFurs", 8}};
	hosted.Fly(kBriseis);
	CHECK_FALSE(hosted.Get<World::Journey>().raided.empty());
	CHECK(hosted.told["fare"] == 2'000);
}


TEST_CASE("A ride saved half way ends as it would have")
{
	Hosted hosted;
	REQUIRE(hosted.Board(hosted.Wait(kBriseis)) == Result::Succeeded);
	(void)hosted.Wait(kDeeps, 1, 300);
	REQUIRE(hosted.SetOut(kBriseis) == Result::Succeeded);

	// Out of the docks' reach, whose contacts a save does not hold.
	hosted.Forward(3 * 60 * 60);
	REQUIRE(hosted.Get<World::Journey>().leg == World::Leg::Cruising);
	const std::vector<std::byte> saved = hosted.world.Save();
	Hosted loaded;
	loaded.world.Load(saved);
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
	CHECK(loaded.Aboard() == hosted.Aboard());
	CHECK(loaded.At(Kind::Market, kPhestos) == hosted.At(Kind::Market, kPhestos));
	hosted.Land();
	loaded.Land();
	CHECK(loaded.told["fare"] == 2'000);
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());

	// A save whose party is in two places, or was never issued, is refused.
	auto &waiting = hosted.world.Registry().get<World::Parties>(
	    hosted.services.identities.Find(Kind::Market, kPhestos));
	const Party kept = waiting.parties.front();
	waiting.parties.push_back(kept);
	CHECK_THROWS(loaded.world.Load(hosted.world.Save()));
	waiting.parties.back().partyId = "Party99999";
	CHECK_THROWS(loaded.world.Load(hosted.world.Save()));
	waiting.parties.pop_back();
	loaded.world.Load(hosted.world.Save());
}
