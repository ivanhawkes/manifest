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
#include <manifest/travel/Customs.h>
#include <manifest/travel/Travel.h>
#include <manifest/world/Customs.h>
#include <manifest/world/Social.h>
#include <manifest/world/State.h>

using Manifest::Command::Actor;
using Manifest::Command::ActorKind;
using Manifest::Command::Result;
using Manifest::World::Kind;
namespace Company = Manifest::Company;
namespace Content = Manifest::Content;
namespace Travel = Manifest::Travel;
namespace World = Manifest::World;

namespace
{
const Actor kAda{ActorKind::Principal, "Ada"};
constexpr std::uint64_t kJourneySteps = std::uint64_t{60} * 60 * 12;

// Where Ada's ship starts, and the station it flies to, whose council governs the one region it serves.
constexpr std::string_view kHome = "VenueKaupangr";
constexpr std::string_view kDelta = "VenueAndvari";
constexpr std::string_view kCouncil = "OrganisationBriseisDeltaCouncil";
constexpr std::string_view kDeltaRegion = "RegionBriseisDelta";

// A good no scenario's government bans.
constexpr std::string_view kBanned = "ItemGlassware";
constexpr std::uint64_t kTotes = 8;


// The trading scenario with Ada's ship docked at its starter venue, its journeys minutes long (the
// drive's power law); every ship with contraband searched, or as the tuning has it.
struct Hosted
{
	std::unique_ptr<Jettison::Host::Session> session;
	Jettison::Sim::SimWorld &world{session->World()};
	Manifest::Host::Services services{Manifest::Host::HostedServices(*session)};


	explicit Hosted(bool certain = true)
	    : session{Manifest::Host::Start(
	          {MANIFEST_MOD_DIRECTORY,
	           certain ? std::vector<std::filesystem::path>{MANIFEST_CUSTOMS_OVERLAY}
	                   : std::vector<std::filesystem::path>{},
	           "trading"})}
	{
		REQUIRE(
		    Run({ActorKind::Administrator, "Host"}, Company::kProvision, Company::kVersion,
		        Company::Provision{"Ada", "Ada", "Ada Co", "Kestrel"}) == Result::Succeeded);
		world.Registry().get<Manifest::Space::CruiseDrive>(Ship()).profile.reset();
	}


	template <typename T>
	Result Run(const Actor &actor, std::string_view command, std::uint32_t version, const T &payload)
	{
		const auto submitted = services.requests.Submit(world, actor, command, version, payload);
		REQUIRE(submitted.receipt.status == Manifest::Command::Receipt::Status::Queued);
		world.Step();
		const auto completed = services.requests.Outcome(actor, submitted.sequence);
		REQUIRE(completed);
		return completed->result;
	}


	// Ada, or no one, directing the station's council.
	void Direct(const std::string &principalId)
	{
		world.Registry().get<World::Organisation>(Council()).principalId = principalId;
	}


	Result Ban(std::string_view itemId, bool banned)
	{
		return Run(
		    kAda, Travel::kSetBan, Travel::kVersion,
		    Travel::SetBan{std::string{kCouncil}, std::string{itemId}, banned});
	}


	// The good banned by a council no player directs.
	void Banned()
	{
		Direct("Ada");
		REQUIRE(Ban(kBanned, true) == Result::Succeeded);
		Direct("");
	}


	void Leave(std::string_view venueId = kDelta)
	{
		REQUIRE(
		    Run(kAda, Travel::kTravel, Travel::kVersion,
		        Travel::Travel{"Ship1", std::string{venueId}}) == Result::Succeeded);
	}


	void Arrive()
	{
		const std::uint64_t until = world.Clock().Step() + kJourneySteps;
		while (!Journey().Ended() && world.Clock().Step() < until)
			world.FastForward(until);
		REQUIRE(Journey().leg == World::Leg::Arrived);
	}


	entt::entity Ship() const
	{
		return services.identities.Find(Kind::Ship, "Ship1");
	}


	entt::entity Council() const
	{
		return services.identities.Require(Kind::Organisation, std::string{kCouncil});
	}


	std::vector<World::Lot> &Lots()
	{
		return world.Registry().get<World::Cargo>(Ship()).lots;
	}


	const World::Journey &Journey() const
	{
		return world.Registry().get<World::Journey>(Ship());
	}


	std::int64_t &Balance(Kind kind, std::string_view id)
	{
		return world.Registry().get<World::Account>(services.identities.Find(kind, id)).balance;
	}


	int Score() const
	{
		return World::ScoreOf(
		           world.Registry(), services.identities,
		           services.identities.Require(Kind::Company, "Company1"), world.Clock().Step())
		    .value();
	}


	Travel::CustomsRisk Risk() const
	{
		return Travel::RiskAt(world, services.identities, services.fleet, Ship(), kDelta);
	}


	// A contract by which Ada's ship carries the totes of the banned good.
	World::Freight &Carry(std::uint64_t totes)
	{
		entt::registry &registry = world.Registry();
		const entt::entity contract = registry.create();
		registry.emplace<World::Identity>(contract, Kind::Freight, "Freight1");
		auto &freight = registry.emplace<World::Freight>(contract);
		freight.itemId = kBanned;
		freight.totes = totes;
		freight.collected = totes;
		freight.state = World::TenderState::Awarded;
		freight.shipId = "Ship1";
		return freight;
	}
};


std::vector<World::Lot> Load(std::uint64_t totes = kTotes)
{
	return {{std::string{kBanned}, totes}};
}
} // namespace


TEST_CASE("The chance of a search grows with the hull and the contraband aboard, to a bound")
{
	const Hosted hosted{false};
	const Content::ContentSet &content = hosted.services.fleet.Content();
	const auto chance = [&](const std::string &hull, std::uint64_t totes)
	{
		const Jettison::Dock::VehicleDefinition &box = content.dockHulls.at(hull);
		return Travel::SearchBps(
		    content.tuning.customs, double{box.length} * double{box.beam} * double{box.height}, totes);
	};
	CHECK(chance("hull-compact-single", 0) == 0);
	CHECK(chance("hull-pulse-carrier", 0) == 0);

	// A little and a full hold, as docs/travel.md has them.
	CHECK(chance("hull-compact-single", 3) == 800);
	CHECK(chance("hull-compact-single", 32) == 1'800);
	CHECK(chance("hull-lone-trader-starter", 3) == 1'100);
	CHECK(chance("hull-lone-trader-starter", 160) == 2'600);
	CHECK(chance("hull-freighter-medium", 3) == 4'100);
	CHECK(chance("hull-freighter-medium", 4'000) == 6'600);
	CHECK(chance("hull-pulse-carrier", 3) == 5'300);
	CHECK(chance("hull-pulse-carrier", 160'000) == 9'000);
	CHECK(chance("hull-pulse-carrier", UINT64_MAX) == 9'000);
}


TEST_CASE("Searches come as often as their chance says, drawn from the step and the ship")
{
	Hosted hosted{false};
	hosted.Banned();
	hosted.Leave();
	World::Journey &journey = hosted.world.Registry().get<World::Journey>(hosted.Ship());
	hosted.Lots() = Load();
	const int bps = hosted.Risk().searchBps;
	REQUIRE(bps > 0);
	constexpr int kTries = 4'000;
	int searched = 0;
	for (int at = 0; at < kTries; ++at)
	{
		hosted.world.Step();
		hosted.Lots() = Load();
		(void)Travel::Search(
		    hosted.world, hosted.services.identities, hosted.services.fleet, hosted.Ship());
		const bool found = journey.customs.value().searched;
		CHECK(hosted.Lots().empty() == found);
		searched += found ? 1 : 0;

		// The same step and ship draw alike.
		hosted.Lots() = Load();
		(void)Travel::Search(
		    hosted.world, hosted.services.identities, hosted.services.fleet, hosted.Ship());
		CHECK(journey.customs.value().searched == found);
	}
	CHECK(searched * 10'000.0 / kTries == doctest::Approx(bps).epsilon(0.15));
}


TEST_CASE(
    "A smuggler caught loses the contraband and pays, and keeps the ship and the rest of its hold")
{
	Hosted hosted;
	hosted.Banned();
	hosted.Lots() = {{std::string{kBanned}, kTotes}, {"ItemSoap", 3}};
	const Travel::CustomsRisk told = hosted.Risk();
	CHECK(told.searchBps == 10'000);
	CHECK(told.contraband == Load());
	CHECK(std::ranges::find(told.banned, kBanned) != told.banned.end());
	CHECK(
	    told.fine ==
	    2 * hosted.services.fleet.Appraise(hosted.world, {}, std::string{kBanned}, kTotes));

	// Told of it with its other trips.
	const std::vector<Travel::Trip> trips = Travel::Trips(
	    hosted.world, hosted.services.identities, hosted.services.fleet, kAda,
	    Travel::Travel{"Ship1", {}});
	const auto trip = std::ranges::find(trips, kDelta, &Travel::Trip::venueId);
	REQUIRE(trip != trips.end());
	CHECK(trip->customs == told);

	hosted.Leave();
	hosted.Balance(Kind::CompanyAccount, "Company1") = 1'000'000;
	hosted.Arrive();
	CHECK(hosted.world.Registry().get<World::Ship>(hosted.Ship()).dockedAt == kDelta);
	CHECK(hosted.Journey().customs == World::Customs{true, Load(), told.fine});
	CHECK(hosted.Lots() == std::vector<World::Lot>{{"ItemSoap", 3}});
	CHECK(hosted.Score() == 440);
	const auto &score = hosted.world.Registry().get<World::SocialScore>(
	    hosted.services.identities.Require(Kind::Company, "Company1"));
	REQUIRE(score.marks.size() == 1);
	CHECK(score.marks[0].conduct == World::Conduct::Smuggling);
	CHECK(score.marks[0].otherId == kDelta);
	const std::int64_t spent = 1'000'000 - hosted.Balance(Kind::CompanyAccount, "Company1");
	CHECK(spent >= told.fine);
}


TEST_CASE("A fine for smuggling past a company's credits is owed, and a council owed takes its licence")
{
	Hosted hosted;
	hosted.Banned();
	const entt::entity company = hosted.services.identities.Require(Kind::Company, "Company1");
	hosted.world.Registry().emplace_or_replace<World::Licences>(
	    company, std::vector{std::string{kCouncil}});
	hosted.Lots() = Load();
	hosted.Leave();
	hosted.Balance(Kind::CompanyAccount, "Company1") = 0;
	hosted.Arrive();
	REQUIRE(hosted.Journey().customs);
	const auto *pDebts = hosted.world.Registry().try_get<World::Debts>(company);
	REQUIRE(pDebts != nullptr);
	const auto debt = std::ranges::find(pDebts->debts, kDeltaRegion, &World::Debt::id);
	REQUIRE(debt != pDebts->debts.end());
	CHECK(debt->kind == Kind::PublicAccount);
	CHECK(debt->owed == hosted.Journey().customs->fine);
	const auto *pLicences = hosted.world.Registry().try_get<World::Licences>(company);
	CHECK((pLicences == nullptr || pLicences->polities.empty()));
}


TEST_CASE("A ship with no contraband docks as if there were no customs, neither searched nor delayed")
{
	Hosted plain;
	Hosted held;
	held.Banned();
	plain.world.Step();
	REQUIRE(plain.world.Clock().Step() == held.world.Clock().Step());
	for (Hosted *pHosted : {&plain, &held})
	{
		pHosted->Lots() = {{"ItemSoap", 3}};
		CHECK(pHosted->Risk().searchBps == 0);
		CHECK(pHosted->Risk().fine == 0);
		pHosted->Leave();
		pHosted->Arrive();
		CHECK_FALSE(pHosted->Journey().customs);
		CHECK(pHosted->Lots().size() == 1);
		CHECK(pHosted->Score() == 500);
	}
	CHECK(plain.world.Clock().Step() == held.world.Clock().Step());
}


TEST_CASE("A ban holds the ships that set out after it, and one lifted holds none")
{
	Hosted hosted;
	hosted.Direct("Ada");
	hosted.Lots() = Load();
	hosted.Leave();
	hosted.world.FastForward(hosted.world.Clock().Step() + 60);
	REQUIRE_FALSE(hosted.Journey().Ended());
	REQUIRE(hosted.Ban(kBanned, true) == Result::Succeeded);
	hosted.Arrive();
	CHECK_FALSE(hosted.Journey().customs);
	CHECK(hosted.Lots() == Load());

	// Back again with it, it is searched for; and not once the ban is lifted on the way.
	hosted.Leave(kHome);
	hosted.Arrive();
	hosted.Leave();
	REQUIRE(hosted.Ban(kBanned, false) == Result::Succeeded);
	hosted.Arrive();
	CHECK_FALSE(hosted.Journey().customs);
	REQUIRE(hosted.Ban(kBanned, true) == Result::Succeeded);
	hosted.Leave(kHome);
	hosted.Arrive();
	CHECK_FALSE(hosted.Journey().customs);
	hosted.Leave();
	hosted.Arrive();
	REQUIRE(hosted.Journey().customs);
	CHECK(hosted.Lots().empty());
}


TEST_CASE("Contraband carried as freight is taken too, its carrier fined and its contract short by it")
{
	Hosted hosted;
	hosted.Banned();
	hosted.Leave();
	const World::Freight &freight = hosted.Carry(5);
	hosted.Lots() = Load(2);
	CHECK(hosted.Risk().contraband == Load(7));
	World::Journey &journey = hosted.world.Registry().get<World::Journey>(hosted.Ship());
	const std::int64_t fine =
	    Travel::Search(hosted.world, hosted.services.identities, hosted.services.fleet, hosted.Ship());
	CHECK(fine > 0);
	CHECK(journey.customs.value().taken == Load(7));
	CHECK(freight.raided == 5);
	CHECK(freight.Aboard() == 0);
	CHECK(hosted.Lots().empty());
}


TEST_CASE(
    "A licensed good is contraband without a licence of the station's polity, and lawful with one")
{
	Hosted hosted;
	hosted.Lots() = {{"ItemPulseUnits", 2}};
	CHECK(hosted.Risk().contraband == hosted.Lots());
	const std::vector<std::string> banned = hosted.Risk().banned;
	CHECK(std::ranges::find(banned, "ItemPulseUnits") == banned.end());
	auto &licences = hosted.world.Registry().emplace_or_replace<World::Licences>(
	    hosted.services.identities.Require(Kind::Company, "Company1"),
	    std::vector<std::string>{"OrganisationPhestosValeCouncil"});
	CHECK(hosted.Risk().contraband == hosted.Lots());
	licences.polities = {std::string{kCouncil}};
	CHECK(hosted.Risk().contraband.empty());
}


TEST_CASE("Goods a company still owes a tender at the station are no contraband there")
{
	Hosted hosted;
	hosted.Banned();
	entt::registry &registry = hosted.world.Registry();
	auto &tender = registry.emplace<World::Tender>(registry.create());
	tender.itemId = kBanned;
	tender.venueId = kDelta;
	tender.totes = 6;
	tender.delivered = 1;
	tender.state = World::TenderState::Awarded;
	tender.companyId = "Company1";
	hosted.Lots() = Load(5);
	CHECK(hosted.Risk().contraband.empty());
	hosted.Lots() = Load(8);
	CHECK(hosted.Risk().contraband == Load(3));
	tender.companyId = "Company2";
	CHECK(hosted.Risk().contraband == Load(8));
}


TEST_CASE("A player directing a polity bans and allows goods, but none that people or ships live on")
{
	Hosted hosted;
	const auto held = [&]() -> std::vector<World::Ban>
	{
		const auto *pBans = hosted.world.Registry().try_get<const World::Bans>(hosted.Council());
		return pBans != nullptr ? pBans->goods : std::vector<World::Ban>{};
	};
	const std::vector<World::Ban> before = held();
	CHECK(hosted.Ban(kBanned, true) == Result::NotAuthorised);
	hosted.Direct("Ada");
	CHECK(hosted.Ban("ItemNowhere", true) == Result::UnknownTarget);
	for (const char *pItem : {"ItemDrinkingWater", "ItemOxygen", "ItemPulseUnits", "ItemPassengers"})
		CHECK(hosted.Ban(pItem, true) == Result::NotBannable);
	CHECK(held() == before);
	REQUIRE(hosted.Ban(kBanned, true) == Result::Succeeded);
	const std::vector<World::Ban> after = held();
	REQUIRE(after.size() == before.size() + 1);
	const auto ban = std::ranges::find(after, kBanned, &World::Ban::itemId);
	REQUIRE(ban != after.end());
	CHECK(ban->from == hosted.world.Clock().Step());

	// Said twice, it is banned once, from the first; and a save keeps it.
	REQUIRE(hosted.Ban(kBanned, true) == Result::Succeeded);
	CHECK(held() == after);
	Hosted loaded;
	loaded.world.Load(hosted.world.Save());
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
	REQUIRE(hosted.Ban(kBanned, false) == Result::Succeeded);
	CHECK(held() == before);

	// A save whose bans are listed twice is refused.
	hosted.world.Registry().emplace_or_replace<World::Bans>(
	    hosted.Council(), std::vector<World::Ban>{{"ItemSoap", 0}, {"ItemSoap", 0}});
	CHECK_THROWS(loaded.world.Load(hosted.world.Save()));
}


TEST_CASE("A smuggler saved on its way, or flown a step at a time, is searched alike")
{
	Hosted hosted{false};
	hosted.Banned();
	hosted.Lots() = Load(150);
	hosted.Leave();
	hosted.world.FastForward(hosted.world.Clock().Step() + 60);
	Hosted loaded{false};
	loaded.world.Load(hosted.world.Save());
	hosted.Arrive();
	REQUIRE(hosted.Journey().customs);
	while (loaded.world.Clock().Step() < hosted.world.Clock().Step())
		loaded.world.Step();
	CHECK(loaded.Journey().customs == hosted.Journey().customs);
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
}
