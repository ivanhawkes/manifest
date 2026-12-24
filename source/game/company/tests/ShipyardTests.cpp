#include "TestHelpers.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <jettison/dock/Docks.h>
#include <jettison/host/Session.h>
#include <jettison/sim/SimWorld.h>

#include <manifest/company/Company.h>
#include <manifest/content/Content.h>
#include <manifest/host/Start.h>
#include <manifest/policy/Policy.h>
#include <manifest/query/Query.h>
#include <manifest/travel/Travel.h>
#include <manifest/world/State.h>
#include <manifest/world/World.h>

using Manifest::Command::Actor;
using Manifest::Command::ActorKind;
using Manifest::Command::Receipt;
using Manifest::Command::Result;
using Manifest::Query::CompanyView;
using Manifest::World::Kind;
namespace Company = Manifest::Company;
namespace Content = Manifest::Content;
namespace Dock = Jettison::Dock;
namespace Policy = Manifest::Policy;
namespace Travel = Manifest::Travel;
namespace World = Manifest::World;

namespace
{
const Actor kHost{ActorKind::Administrator, "Host"};
const Actor kAda{ActorKind::Principal, "Ada"};
const Actor kBea{ActorKind::Principal, "Bea"};
const std::string kYards = "VenueVingolf";
const std::string kHighport = "VenueKaupangr";
const std::string kStarter = "HullLoneTraderStarter";

constexpr std::int64_t kWealth = 20'000'000;
constexpr std::int64_t kStarterPrice = 60'000;
constexpr std::int64_t kStarterResale = 30'000;
constexpr std::int64_t kBid = 100;
constexpr std::uint64_t kHour = std::uint64_t{60} * 60 * 60;


// The scenario as the host starts it, the trading one unless told, Ada and Bea provisioned at the
// highport, Ada rich, with a second ship of hers, Ship3, bought at the yards.
struct Hosted
{
	std::string scenario{"trading"};
	std::unique_ptr<Jettison::Host::Session> session{
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, scenario})};
	Jettison::Sim::SimWorld &world{session->World()};
	Manifest::Host::Services services{Manifest::Host::HostedServices(*session)};


	// A world with no one in it yet, to load a save into.
	struct Bare
	{
	};

	explicit Hosted(Bare)
	{
	}


	explicit Hosted(std::string started = "trading") : scenario{std::move(started)}
	{
		for (const std::string name : {"Ada", "Bea"})
			REQUIRE(
			    Run(kHost, Company::kProvision,
			        Company::Provision{name, name, name + " Co", "Kestrel"}) == Result::Succeeded);
		Balance() = kWealth;
		REQUIRE(Buy() == Result::Succeeded);
	}


	template <typename T>
	Result Run(
	    const Actor &actor, std::string_view command, const T &payload,
	    std::uint32_t version = Company::kVersion)
	{
		const auto submitted = services.requests.Submit(world, actor, command, version, payload);
		REQUIRE(submitted.receipt.status == Receipt::Status::Queued);
		world.Step();
		const auto completed = services.requests.Outcome(actor, submitted.sequence);
		REQUIRE(completed);
		return completed->result;
	}


	Result Buy(const std::string &hullId = kStarter, std::int64_t price = kStarterPrice)
	{
		return Run(kAda, Company::kBuyShip, Company::BuyShip{kYards, hullId, price});
	}


	Result Sell(const std::string &shipId = "Ship3", const Actor &actor = kAda)
	{
		return Run(actor, Company::kSellShip, Company::SellShip{shipId});
	}


	entt::entity Find(Kind kind, const std::string &id) const
	{
		const entt::entity found = services.identities.Find(kind, id);
		REQUIRE_MESSAGE(found != entt::null, id);
		return found;
	}


	entt::entity Ship(const std::string &shipId = "Ship3") const
	{
		return Find(Kind::Ship, shipId);
	}


	std::int64_t &Balance(const std::string &companyId = "Company1")
	{
		return world.Registry().get<World::Account>(Find(Kind::CompanyAccount, companyId)).balance;
	}


	CompanyView Seen(const Actor &actor = kAda) const
	{
		const Manifest::Query::Snapshot snapshot =
		    Manifest::Query::Observe(world, services.identities, actor);
		REQUIRE(snapshot.companies.size() == 1);
		return snapshot.companies[0];
	}


	void PassTo(std::uint64_t step)
	{
		while (world.Clock().Step() < step)
			if (world.FastForward(step) == 0)
				world.Step();
	}
};


// The station a dry dock of its own, as its operator would have it built.
void AddDryDock(Hosted &hosted, const std::string &venueId)
{
	hosted.world.Registry()
	    .get<World::Systems>(hosted.Find(Kind::Market, venueId))
	    .fitted.push_back({"SkillYardDrydock", 1});
}
} // namespace


TEST_CASE("A ship is sold at a dry dock for half of its hull's list price and of each tier's (L48)")
{
	Hosted hosted;
	entt::registry &registry = hosted.world.Registry();
	const entt::entity sold = hosted.Ship();
	const entt::entity berth = registry.get<Dock::Docking>(sold).berth;
	REQUIRE(
	    hosted.Run(kAda, Company::kUpgrade, Company::Upgrade{"Ship3", "OfferCargoHolds", 1, 27'000}) ==
	    Result::Succeeded);

	// What is left of a tote opened for its air goes with it, as its fuel does.
	registry.get<World::Cargo>(sold).opened = {{"ItemOxygen", 1.0}};
	const std::int64_t before = hosted.Balance();
	(void)hosted.world.Events().Take();
	REQUIRE(hosted.Sell() == Result::Succeeded);
	CHECK(hosted.Balance() == before + kStarterResale + 13'500);
	CHECK_FALSE(registry.valid(sold));
	CHECK(hosted.services.identities.Find(Kind::Ship, "Ship3") == entt::null);
	const CompanyView seen = hosted.Seen();
	REQUIRE(seen.ships.size() == 1);
	CHECK(seen.ships[0].shipId == "Ship1");
	bool told = false;
	std::uint64_t opened = 0;
	for (const Jettison::Sim::SimEvent &raised : hosted.world.Events().Take())
	{
		if (const auto *pActivity = raised.event.try_cast<World::Activity>();
		    pActivity != nullptr && pActivity->what == "ship-sold")
			told = pActivity->shipId == "Ship3" && pActivity->placeId == kYards &&
			       pActivity->credits == kStarterResale + 13'500;
		if (const auto *pConsumed = raised.event.try_cast<World::Consumed>();
		    pConsumed != nullptr && pConsumed->venueId.empty() && pConsumed->itemId == "ItemOxygen")
			opened += pConsumed->totes;
	}
	CHECK(told);
	CHECK(opened == 1);

	// Nothing answers to it after, and its pad takes the next ship, of a number and a name of its own.
	CHECK(hosted.Sell() == Result::UnknownTarget);
	CHECK(
	    hosted.Run(kAda, Company::kLoad, Company::Move{"Ship3", kYards, "ItemCopper", 1}) ==
	    Result::UnknownTarget);
	REQUIRE(hosted.Buy() == Result::Succeeded);
	CHECK(registry.get<Dock::Docking>(hosted.Ship("Ship4")).berth == berth);
	CHECK(hosted.Seen().ships.back().displayName == "Ada Co 2");

	// One of two sold leaves the other's name taken, so the next passes it.
	REQUIRE(hosted.Buy() == Result::Succeeded);
	REQUIRE(hosted.Sell("Ship4") == Result::Succeeded);
	REQUIRE(hosted.Buy() == Result::Succeeded);
	CHECK(hosted.Seen().ships[1].displayName == "Ada Co 3");
	CHECK(hosted.Seen().ships[2].displayName == "Ada Co 4");
}


TEST_CASE(
    "A ship is named as it is bought and renamed at once, until an administrator names it (D-213)")
{
	Hosted hosted;
	const auto rename =
	    [&hosted](const Actor &actor, const std::string &shipId, const std::string &name)
	{ return hosted.Run(actor, Company::kRenameShip, Company::RenameShip{shipId, name}); };
	const auto moderate = [&hosted](const std::string &shipId, const std::string &name)
	{ return hosted.Run(kHost, Company::kModerateShipName, Company::RenameShip{shipId, name}); };
	const auto buy = [&hosted](const std::string &name)
	{
		return hosted.Run(
		    kAda, Company::kBuyShip, Company::BuyShip{kYards, kStarter, kStarterPrice, name});
	};
	CHECK(buy(std::string(33, 'A')) == Result::NameTooLong);
	CHECK(buy("A\n") == Result::NameNotPrintable);
	REQUIRE(buy("  Skylark ") == Result::Succeeded);
	CHECK(hosted.Seen().ships.back().displayName == "Skylark");

	// Another's, none's, and names no ship may have.
	CHECK(rename(kBea, "Ship3", "Mine") == Result::NotAuthorised);
	CHECK(rename(kAda, "Ship9", "Mine") == Result::UnknownTarget);
	CHECK(rename(kAda, "Ship3", "  ") == Result::NameEmpty);
	CHECK(rename(kAda, "Ship3", std::string(33, 'A')) == Result::NameTooLong);
	CHECK(rename(kAda, "Ship3", "A\n") == Result::NameNotPrintable);
	CHECK(rename(kAda, "Ship3", " Snipe ") == Result::Succeeded);
	CHECK(rename(kAda, "Ship3", "Teal") == Result::Succeeded);
	CHECK(hosted.Seen().ships[1].displayName == "Teal");
	CHECK_FALSE(hosted.Seen().ships[1].nameLocked);

	// The word filter, at admission: of a ship's name bought or renamed, and a company's.
	const auto refused = [&hosted](const Actor &actor, std::string_view command, const auto &payload)
	{
		const Receipt receipt =
		    hosted.services.requests.Submit(hosted.world, actor, command, Company::kVersion, payload)
		        .receipt;
		return receipt.status == Receipt::Status::Refused && receipt.result == Result::NameNotAllowed;
	};
	CHECK(refused(kAda, Company::kRenameShip, Company::RenameShip{"Ship3", "Sh1t"}));
	CHECK(refused(kAda, Company::kBuyShip, Company::BuyShip{kYards, kStarter, kStarterPrice, "Sh1t"}));
	CHECK(refused(kHost, Company::kProvision, Company::Provision{"Cy", "Cy", "Shit Co", "Kestrel"}));
	CHECK(refused(kHost, Company::kProvision, Company::Provision{"Cy", "Cy", "Cy Co", "Shit"}));

	// An administrator's name, which no filter holds, locks it to administrators, in a save too.
	CHECK(moderate("Ship9", "Ship") == Result::UnknownTarget);
	CHECK(moderate("Ship3", " ") == Result::NameEmpty);
	CHECK_FALSE(hosted.Seen().ships[1].nameLocked);
	const std::vector<std::byte> start = hosted.world.Save();
	hosted.world.SetRecording(true);
	CHECK(moderate("Ship3", "Dick") == Result::Succeeded);
	CHECK(hosted.Seen().ships[1].displayName == "Dick");
	CHECK(hosted.Seen().ships[1].nameLocked);
	CHECK(rename(kAda, "Ship3", "Teal") == Result::NameLocked);
	CHECK(rename(kAda, "Ship1", "Teal") == Result::Succeeded);
	CHECK(moderate("Ship3", "Ship 3") == Result::Succeeded);

	Hosted loaded{Hosted::Bare{}};
	loaded.world.Load(hosted.world.Save());
	CHECK(loaded.Seen().ships[1].displayName == "Ship 3");
	CHECK(loaded.Seen().ships[1].nameLocked);
	CHECK(
	    loaded.Run(kAda, Company::kRenameShip, Company::RenameShip{"Ship3", "Teal"}) ==
	    Result::NameLocked);
	Hosted replayed{Hosted::Bare{}};
	replayed.world.Load(start);
	for (const Jettison::Sim::AppliedCommand &applied : hosted.world.Recorded())
	{
		replayed.world.Commands().Push(applied.command);
		replayed.world.Step();
	}
	CHECK(replayed.world.StateHash() == hosted.world.StateHash());
}


TEST_CASE(
    "The compact flies the starter's trips on less, through a stargate and back on its tanks (L119)")
{
	Hosted hosted{"stargates"};
	REQUIRE(hosted.Buy("HullCompactSingle", 35'000) == Result::Succeeded);
	const auto quoted = [&hosted](const std::string &shipId, std::uint32_t thrustBps)
	{
		return Travel::Trips(
		    hosted.world, hosted.services.identities, hosted.services.fleet, kAda,
		    Travel::Travel{shipId, {}, thrustBps, Travel::kMilliGPerG});
	};
	constexpr double kKilogramsPerTonne = 1000.0;
	const Content::ShipClassSpec *pHull =
	    Content::FindHull(hosted.services.fleet.Content(), "HullCompactSingle");
	REQUIRE(pHull != nullptr);
	const double tanks =
	    pHull->baseStats.at(Manifest::Core::EffectStat::FuelCapacity) * kKilogramsPerTonne;
	int away = 0;
	for (const std::uint32_t thrustBps : {Travel::kFullThrustBps, Travel::kFullThrustBps / 4})
	{
		const std::vector<Travel::Trip> starter = quoted("Ship3", thrustBps);
		const std::vector<Travel::Trip> compact = quoted("Ship4", thrustBps);
		REQUIRE(starter.size() == compact.size());
		for (std::size_t at = 0; at < starter.size(); ++at)
		{
			CAPTURE(starter[at].venueId);
			CHECK(compact[at].result == starter[at].result);
			if (compact[at].result != Result::Succeeded)
				continue;
			CHECK(compact[at].needed.reactionMass < 0.42 * starter[at].needed.reactionMass);
			CHECK(compact[at].charges < starter[at].charges);
			CHECK(2.0 * compact[at].needed.reactionMass < tanks);
			CHECK(2.0 * compact[at].needed.pellets < pHull->pelletMagazine);
			away += compact[at].jumps > 0 ? 1 : 0;
		}
	}
	CHECK(away > 0);
}


TEST_CASE("The pads a sale frees take the next ship, though none was free")
{
	Hosted hosted;
	constexpr std::int64_t kCarrier = 6'000'000;
	REQUIRE(hosted.Buy("HullPulseCarrier", kCarrier) == Result::Succeeded);
	REQUIRE(hosted.Buy("HullPulseCarrier", kCarrier) == Result::Succeeded);
	CHECK(hosted.Buy("HullPulseCarrier", kCarrier) == Result::NoPadFree);
	REQUIRE(hosted.Sell("Ship4") == Result::Succeeded);
	CHECK(hosted.Buy("HullPulseCarrier", kCarrier) == Result::Succeeded);
}


TEST_CASE("A sale refused pays nothing, and the ship keeps what it holds")
{
	Hosted hosted;
	entt::registry &registry = hosted.world.Registry();
	const entt::entity ship = hosted.Ship();
	const auto refused =
	    [&](Result expected, const std::string &shipId = "Ship3", const Actor &actor = kAda)
	{
		CAPTURE(shipId);
		const std::int64_t before = hosted.Balance();
		CHECK(hosted.Sell(shipId, actor) == expected);
		CHECK(hosted.Balance() == before);
		CHECK(hosted.Seen().ships.size() == 2);
	};
	refused(Result::UnknownTarget, "Ship9");
	refused(Result::NotAuthorised, "Ship3", kBea);
	refused(Result::WrongVenue, "Ship1");

	// Cargo, a fine or a berth unpaid, a repair, a raid's claim, a booking and a freight contract are
	// each settled first.
	const auto encumbered = [&](const auto &component)
	{
		using Held = std::remove_cvref_t<decltype(component)>;
		registry.emplace_or_replace<Held>(ship, component);
		refused(Result::Encumbered);
		registry.remove<Held>(ship);
	};
	registry.get<World::Cargo>(ship).lots = {{"ItemCopper", 1}};
	refused(Result::Encumbered);
	registry.get<World::Cargo>(ship).lots.clear();
	encumbered(World::Arrears{.owed = 1, .since = hosted.world.Clock().Step()});
	encumbered(World::Damage{.bill = 1});
	encumbered(World::Insurance{.claim = 1});
	encumbered(
	    World::Booking{
	        .venueId = "VenueBreidablik",
	        .companyId = "Company1",
	        .arriveBy = hosted.world.Clock().Step() + kHour,
	        .hours = 1});
	const entt::entity freight =
	    hosted.services.identities.MustCreate(registry, Kind::Freight, "Freight1");
	registry.emplace<World::Freight>(
	    freight, World::Freight{
	                 .companyId = "Company2",
	                 .itemId = "ItemCopper",
	                 .originId = kYards,
	                 .destinationId = kHighport,
	                 .totes = 2,
	                 .state = World::TenderState::Awarded,
	                 .carrierId = "Company1",
	                 .deliveryClose = hosted.world.Clock().Step() + kHour,
	                 .shipId = "Ship3",
	                 .collected = 1,
	                 .delivered = 1});
	refused(Result::Encumbered);
	hosted.services.identities.Destroy(registry, freight);

	// The yard has it while a tank of its oxygen is exchanged, and with no dry dock buys none.
	registry.get<World::LifeSupport>(ship).servicedUntil = hosted.world.Clock().Step() + 10;
	refused(Result::InService);
	registry.get<World::LifeSupport>(ship).servicedUntil = 0;
	std::vector<World::Fitting> &fitted =
	    registry.get<World::Systems>(hosted.Find(Kind::Market, kYards)).fitted;
	const std::vector<World::Fitting> upgrades = fitted;
	std::erase_if(
	    fitted, [](const World::Fitting &each) { return each.skillId == "SkillYardDrydock"; });
	refused(Result::WrongVenue);
	fitted = upgrades;

	// Setting out in the same step, on its way, and under tow, no pad holds it.
	(void)hosted.services.requests.Submit(
	    hosted.world, kAda, Travel::kTravel, Travel::kVersion,
	    Travel::Travel{"Ship3", "VenueBreidablik"});
	CHECK(hosted.Sell() == Result::Travelling);
	hosted.PassTo(hosted.world.Clock().Step() + kHour);
	REQUIRE(registry.get<const World::Ship>(ship).dockedAt.empty());
	refused(Result::NotDocked);
	std::ranges::fill(registry.get<World::LifeSupport>(ship).tanks, 0.0);
	for (int step = 0; step < 3; ++step)
		hosted.world.Step();
	REQUIRE(registry.get<const World::Journey>(ship).Towed());
	refused(Result::NotDocked);
}


TEST_CASE("A company's last ship is not for sale")
{
	Hosted hosted;
	AddDryDock(hosted, kHighport);
	REQUIRE(hosted.Sell("Ship1") == Result::Succeeded);
	CHECK(hosted.Sell("Ship3") == Result::NotForSale);
	CHECK(hosted.Seen().ships.size() == 1);
}


TEST_CASE(
    "A ship sold with its helm held, its policy trading and its records closed leaves a world that "
    "steps, saves, loads and replays alike")
{
	// Every record that may name a ship without holding it: a pilot's helm and lease, a standing policy
	// and its job, a booking and a freight contract closed, insurance with nothing owed, an auction.
	const auto prepare = [](Hosted &hosted)
	{
		entt::registry &registry = hosted.world.Registry();
		const entt::entity ship = hosted.Ship();
		registry.emplace_or_replace<World::Insurance>(ship, World::Insurance{World::Insure::Always});
		registry.emplace_or_replace<World::Booking>(
		    ship, World::Booking{
		              .venueId = "VenueBreidablik",
		              .companyId = "Company1",
		              .state = World::BookingState::Closed,
		              .outcome = World::BookingOutcome::Cancelled,
		              .hours = 1});
		registry.emplace<World::Freight>(
		    hosted.services.identities.MustCreate(registry, Kind::Freight, "Freight1"),
		    World::Freight{
		        .companyId = "Company2",
		        .itemId = "ItemCopper",
		        .originId = kYards,
		        .destinationId = kHighport,
		        .totes = 1,
		        .budget = 1,
		        .bidClose = 1,
		        .deliveryDays = 1,
		        .state = World::TenderState::Fulfilled,
		        .closed = 2,
		        .award = World::Award::Lowest,
		        .carrierId = "Company1",
		        .price = 1,
		        .deliveryClose = 3,
		        .shipId = "Ship3",
		        .collected = 1,
		        .delivered = 1});

		// Goods seized from it once and bid on, whose auction closes after it is gone.
		registry.emplace<World::Auction>(
		    hosted.services.identities.MustCreate(registry, Kind::Auction, "Auction1"),
		    World::Auction{
		        .debtorId = "Company1",
		        .shipId = "Ship3",
		        .venueId = kYards,
		        .itemId = "ItemCopper",
		        .totes = 1,
		        .bidderId = "Company2",
		        .bid = kBid,
		        .least = kBid + 1,
		        .endStep = hosted.world.Clock().Step() + kHour});
		registry.emplace<World::Account>(
		    hosted.services.identities.MustCreate(registry, Kind::BondAccount, "Auction1"), kBid);
	};
	Hosted hosted;
	prepare(hosted);
	const std::vector<std::byte> start = hosted.world.Save();
	hosted.world.SetRecording(true);
	const std::uint64_t first = hosted.world.Clock().Step();
	REQUIRE(
	    hosted.Run(kAda, Travel::kHelm, Travel::Helm{"Ship3", true}, Travel::kHelmVersion) ==
	    Result::Succeeded);
	REQUIRE(
	    hosted.Run(
	        kAda, Travel::kFly, Travel::Fly{"Ship3", {0, 0, -127}, {}, true, kYards},
	        Travel::kHelmVersion) == Result::Succeeded);
	REQUIRE(
	    hosted.Run(
	        kAda, Policy::kSet, Policy::Set{.shipId = "Ship3", .enabled = true}, Policy::kVersion) ==
	    Result::Succeeded);
	(void)hosted.services.requests.Submit(
	    hosted.world, kAda, Company::kSellShip, Company::kVersion, Company::SellShip{"Ship3"});
	const std::vector<std::byte> pending = hosted.world.Save();
	const std::int64_t before = hosted.Balance();
	hosted.world.Step();
	CHECK(hosted.Balance() == before + kStarterResale);
	const std::vector<std::byte> sold = hosted.world.Save();

	// Saved with the sale pending, and with it done, the closed freight naming a ship no longer there.
	Hosted early{Hosted::Bare{}};
	early.world.Load(pending);
	early.world.Step();
	CHECK(early.world.StateHash() == hosted.world.StateHash());
	Hosted late{Hosted::Bare{}};
	late.world.Load(sold);
	Hosted replayed{Hosted::Bare{}};
	replayed.world.Load(start);
	while (replayed.world.Clock().Step() < hosted.world.Clock().Step())
	{
		for (const Jettison::Sim::AppliedCommand &applied : hosted.world.Recorded())
			if (applied.step == replayed.world.Clock().Step())
				replayed.world.Commands().Push(applied.command);
		replayed.world.Step();
	}
	CHECK(replayed.world.Clock().Step() > first);
	CHECK(replayed.world.StateHash() == hosted.world.StateHash());

	// A ship bought after takes the pad, and the days that follow are the same stepped and passed over.
	for (Hosted *pEach : {&hosted, &early, &late, &replayed})
		REQUIRE(pEach->Buy() == Result::Succeeded);
	const std::uint64_t until = hosted.world.Clock().Step() + 2 * kHour;
	for (int step = 0; step < 600; ++step)
		hosted.world.Step();
	for (Hosted *pEach : {&hosted, &early, &late, &replayed})
		pEach->PassTo(until);
	for (const Hosted *pEach : {&early, &late, &replayed})
		CHECK(pEach->world.StateHash() == hosted.world.StateHash());
	CHECK(hosted.Seen().ships.size() == 2);

	// The auction of the sold ship's goods closes as the day ends: the bidder has them, by its receipt.
	hosted.PassTo(24 * kHour + 1);
	CHECK(hosted.services.identities.Find(Kind::Auction, "Auction1") == entt::null);
	const auto warrants = hosted.world.Registry().view<const World::Warrant>();
	REQUIRE(warrants.size() == 1);
	CHECK(warrants.get<const World::Warrant>(warrants.front()).holderId == "Company2");
}


TEST_CASE("No one makes a credit buying a ship or a tier and selling it, whatever the share")
{
	Hosted hosted;
	const Content::ContentSet &content = hosted.services.fleet.Content();
	const Content::StationTuning &stations = content.tuning.stations;
	const std::vector<World::Fitting> refit{{"SkillYardOutfitting", 1}, {"SkillYardRefitDocks", 1}};
	for (int bps = stations.leastShareBps; bps <= stations.mostShareBps; bps += stations.shareStepBps)
	{
		CAPTURE(bps);

		// An operator is paid their own share, so what they are out is the price less it.
		for (const std::string &hullId : content.hullsForSale)
		{
			const Content::ShipClassSpec &hull = *Content::FindHull(content, hullId);
			const Company::UpgradeCharge charge = Company::HullPrice(content, hull, bps);
			CHECK(charge.price - charge.share > Company::ResalePrice(content, hull, {}));
		}
		const Content::ShipClassSpec &starter = *Content::FindHull(content, kStarter);
		for (const Content::OfferDefinition &offer : content.offers)
		{
			if (offer.target != Content::OfferTarget::Ship)
				continue;
			const Company::UpgradeCharge charge = Company::UpgradePrice(content, offer, refit, bps);
			const std::vector<World::Fitting> fitted{{offer.skillId, 1}};
			CHECK(
			    charge.price - charge.share > Company::ResalePrice(content, starter, fitted) -
			                                      Company::ResalePrice(content, starter, {}));
		}
	}
}
