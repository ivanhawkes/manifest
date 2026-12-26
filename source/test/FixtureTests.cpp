// The trading fixture's whole loop through the public command and query boundary (W09,
// docs/history/stage-4-trading-plan.md, "Acceptance scenario and delivery"): bought at Phestos, loaded,
// flown to Briseis through the engine's departure, cruise and docking, resupplied from the hold,
// unloaded, sold and the ship upgraded, with the economy, life support and observations running
// throughout. Nothing after the bootstrap writes the world but a command.

#include "FlownThrust.h"
#include "TestHelpers.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <jettison/ai/Steering.h>
#include <jettison/dock/Docks.h>
#include <jettison/host/Session.h>
#include <jettison/physics/Components.h>
#include <jettison/physics/PhysicsWorld.h>
#include <jettison/serialise/Archive.h>
#include <jettison/sim/SimWorld.h>
#include <jettison/transit/Path.h>
#include <jettison/transit/Profile.h>
#include <manifest/space/Cruise.h>

#include <glm/geometric.hpp>

#include <manifest/company/Company.h>
#include <manifest/host/Journal.h>
#include <manifest/host/Start.h>
#include <manifest/host/WorldDirectory.h>
#include <manifest/policy/Policy.h>
#include <manifest/procurement/Procurement.h>
#include <manifest/query/Query.h>
#include <manifest/trade/Trade.h>
#include <manifest/travel/Travel.h>
#include <manifest/world/Haulage.h>
#include <manifest/world/State.h>

using Jettison::Serialise::BinaryArchive;
using Jettison::Serialise::FormatVersion;
using Manifest::Command::Actor;
using Manifest::Command::ActorKind;
using Manifest::Command::Receipt;
using Manifest::Command::Result;
using Manifest::Query::CompanyView;
using Manifest::Query::MarketView;
using Manifest::Query::ShipView;
using Manifest::World::Kind;
using Manifest::World::Leg;
using Manifest::World::Side;
namespace Company = Manifest::Company;
namespace Trade = Manifest::Trade;
namespace Travel = Manifest::Travel;
namespace World = Manifest::World;

namespace
{
const Actor kHost{ActorKind::Administrator, "Host"};
const Actor kAda{ActorKind::Principal, "Ada"};
constexpr std::string_view kPhestos = "VenueKaupangr";
constexpr std::string_view kBriseis = "VenueBreidablik";

// The loop's good, made at Phestos and wanted at Briseis, its best run for a starter (W19's balance).
constexpr std::string_view kGood = "ItemCopper";
constexpr std::string_view kOxygen = "ItemOxygen";
constexpr std::string_view kCartridges = "ItemCarbonScrubberCartridge";

// OfferCargoHolds' tier 1 (D-096), the one credit sink of the loop.
constexpr std::int64_t kHoldsCost = 27000;

// What of it leaves the economy: the station's operator takes a fifth.
constexpr std::int64_t kHoldsSunk = 21600;

// A journey from Phestos to Briseis on the power law is minutes, so this bounds one with room to spare.
constexpr std::uint64_t kJourneySteps = std::uint64_t{60} * 60 * 12;

// What a command of the stream did: the step it ran in, its result and the world's hash after it.
struct Outcome
{
	std::uint64_t step{0};
	std::string command;
	Result result{Result::Succeeded};
	std::uint64_t hash{0};


	bool operator==(const Outcome &) const = default;
};


// The credits the world holds: every account, a buy order's escrow, a batch's wages not yet paid and
// the fares of those waiting for a ride or aboard one.
std::int64_t Credits(const entt::registry &registry)
{
	std::int64_t total = 0;
	for (const auto &[entity, account] : registry.view<const World::Account>().each())
		total += account.balance;
	for (const auto &[entity, order] : registry.view<const World::Order>().each())
		total += order.escrow;
	for (const auto &[entity, production] : registry.view<const World::Production>().each())
		for (const World::Batch &batch : production.batches)
			total += batch.wages - batch.paid;
	for (const auto &[entity, parties] : registry.view<const World::Parties>().each())
		for (const World::Party &party : parties.parties)
			total += party.fare;
	return total;
}


// Each company's credits, its buy orders' escrow with them, as its activities should add up to.
std::map<std::string, std::int64_t> CompanyCredits(const entt::registry &registry)
{
	std::map<std::string, std::int64_t> credits;
	for (const auto &[entity, identity, account] :
	     registry.view<const World::Identity, const World::Account>().each())
		if (identity.kind == Kind::CompanyAccount)
			credits[identity.id] += account.balance;
	for (const auto &[entity, order] : registry.view<const World::Order>().each())
		if (order.ownerKind == Kind::Company)
			credits[order.ownerId] += order.escrow;
	return credits;
}


// The whole totes of each item the world holds: every owner's holdings, reserved ones among them, what
// lies on the ground or is on its way between it and a warehouse (L49), and every hold's lots and the
// totes opened for a ship's life support, each still a tote.
std::map<std::string, std::int64_t> Totes(const entt::registry &registry)
{
	std::map<std::string, std::int64_t> totes;
	for (const auto &[entity, stock] : registry.view<const World::Stock>().each())
		for (const World::Holding &holding : stock.holdings)
			totes[holding.itemId] += static_cast<std::int64_t>(holding.available + holding.reserved);
	const auto hauled = [&totes](const std::vector<World::Hauled> &goods)
	{
		for (const World::Hauled &each : goods)
			totes[each.itemId] += static_cast<std::int64_t>(each.ground + each.moving);
	};
	for (const auto &[entity, production] : registry.view<const World::Production>().each())
	{
		hauled(production.made);
		hauled(production.store);
	}
	for (const auto &[entity, project] : registry.view<const World::Project>().each())
		hauled(project.store);
	for (const auto &[entity, pantry] : registry.view<const World::Pantry>().each())
		hauled(pantry.store);
	for (const auto &[entity, cargo] : registry.view<const World::Cargo>().each())
	{
		for (const World::Lot &lot : cargo.lots)
			totes[lot.itemId] += static_cast<std::int64_t>(lot.totes);
		for (const World::Opened &opened : cargo.opened)
			totes[opened.itemId] += 1;
	}
	return totes;
}

using Batches = std::map<std::pair<std::string, std::string>, World::Batch>;


Batches Underway(const entt::registry &registry)
{
	Batches batches;
	for (const auto &[entity, production] : registry.view<const World::Production>().each())
		for (const World::Batch &batch : production.batches)
			batches.emplace(std::pair{batch.venueId, batch.itemId}, batch);
	return batches;
}


// The totes of each item the batches before a step delivered in it: a batch that has gone, or been
// followed by the next, its work begun again.
std::map<std::string, std::int64_t> Delivered(const Batches &before, const Batches &after)
{
	std::map<std::string, std::int64_t> made;
	for (const auto &[key, batch] : before)
	{
		const auto next = after.find(key);
		if (next == after.end() || next->second.progress < batch.progress)
			made[batch.itemId] += static_cast<std::int64_t>(batch.totes);
	}
	return made;
}


// The trading scenario as the host starts it, from the staged directory or its pack under the overlay
// whose batches are minutes, stepped only through Step, which checks the ledger as it goes.
struct Hosted
{
	std::unique_ptr<Jettison::Host::Session> session;
	Jettison::Sim::SimWorld &world{session->World()};
	Manifest::Host::Services services{Manifest::Host::HostedServices(*session)};
	std::vector<Outcome> trace;

	// What the loop has spent on purpose: the credits it holds and these make what it started with.
	std::int64_t sunk{0};
	std::int64_t credits{0};

	// The first step at which credits or goods appeared or went unaccounted for.
	std::optional<std::uint64_t> creditBreach;
	std::optional<std::uint64_t> goodsBreach;

	// The first step a company's credits changed by other than what its activities say.
	std::optional<std::uint64_t> activityBreach;

	// The totes batches delivered, and the steps something used goods up in (Trade::Consumed): each
	// source and sink the ledger allows for, there to be seen happening.
	std::int64_t made{0};
	std::uint64_t consumptions{0};

	// Steps through the journal when given, as a server does.
	Manifest::Host::Journal *pJournal{nullptr};


	explicit Hosted(
	    const std::string &content,
	    std::vector<std::filesystem::path> overlays = {MANIFEST_FIXTURE_OVERLAY},
	    std::string scenario = "trading")
	    : session{Manifest::Host::Start({content, std::move(overlays), std::move(scenario)})},
	      credits{Credits(world.Registry())}
	{
	}


	// The fixture's bootstrap: Ada provisioned at Phestos by the host, and her ship's cruise the
	// drive's power law Astralis keeps (D-088), so that Phestos to Briseis is minutes rather than the
	// Manifest mode's days (D-090).
	void Bootstrap()
	{
		REQUIRE(
		    Run(kHost, Company::kProvision, Company::kVersion,
		        Company::Provision{"Ada", "Ada", "Ada Co", "Kestrel"}) == Result::Succeeded);
		world.Registry().get<Manifest::Space::CruiseDrive>(Ship()).profile.reset();

		// The company's starting credits are made by provisioning, so the ledger starts after it.
		credits = Credits(world.Registry());
		creditBreach.reset();
	}


	// After a load, the ledger is checked from the state loaded.
	void Load(const std::vector<std::byte> &save)
	{
		world.Load(save);
		credits = Credits(world.Registry());
	}


	void Step()
	{
		const entt::registry &registry = world.Registry();
		const std::map<std::string, std::int64_t> totes = Totes(registry);
		const Batches batches = Underway(registry);
		std::map<std::string, std::int64_t> companies = CompanyCredits(registry);

		if (pJournal != nullptr)
			pJournal->Advance(world, 1);
		else
			world.Step();

		// What the step used up, as each sink raised it.
		std::map<std::string, std::int64_t> consumed;
		for (const Jettison::Sim::SimEvent &raised : world.Events().Take())
			if (const auto *pConsumed = raised.event.try_cast<Manifest::Trade::Consumed>())
				consumed[pConsumed->itemId] += static_cast<std::int64_t>(pConsumed->totes);
			else if (const auto *pActivity = raised.event.try_cast<World::Activity>())
				companies[pActivity->companyId] += pActivity->credits;

		const std::uint64_t step = world.Clock().Step();
		if (companies != CompanyCredits(registry) && !activityBreach)
			activityBreach = step;
		if (Credits(registry) + sunk != credits && !creditBreach)
			creditBreach = step;

		// Each item's totes change by exactly what batches delivered less what the step used up.
		const std::map<std::string, std::int64_t> delivered = Delivered(batches, Underway(registry));
		consumptions += consumed.empty() ? 0 : 1;
		for (const auto &[item, count] : delivered)
			made += count;
		std::map<std::string, std::int64_t> now = Totes(registry);
		for (const auto &[item, count] : totes)
			now.try_emplace(item, 0);
		for (const auto &[item, count] : consumed)
			now.try_emplace(item, 0);
		for (const auto &[item, count] : delivered)
			now.try_emplace(item, 0);
		for (const auto &[item, count] : now)
		{
			const auto was = totes.find(item);
			const std::int64_t change = count - (was == totes.end() ? 0 : was->second);
			const auto found = delivered.find(item);
			const auto used = consumed.find(item);
			const std::int64_t expected = (found == delivered.end() ? 0 : found->second) -
			                              (used == consumed.end() ? 0 : used->second);
			if (change != expected && !goodsBreach)
				goodsBreach = step;
		}
	}


	// The request admitted as the actor's next and run in the next step, its outcome traced.
	template <typename T>
	Result Run(const Actor &actor, std::string_view command, std::uint32_t version, const T &payload)
	{
		const Manifest::Command::Submitted submitted =
		    services.requests.Submit(world, actor, command, version, payload);
		REQUIRE(submitted.receipt.status == Receipt::Status::Queued);
		Step();
		const auto completed = services.requests.Outcome(actor, submitted.sequence);
		REQUIRE(completed);
		trace.push_back(
		    {world.Clock().Step(), std::string{command}, completed->result, world.StateHash()});
		return completed->result;
	}


	Result Place(
	    std::string_view venueId, std::string_view itemId, Side side, std::uint64_t totes,
	    std::int64_t limit)
	{
		return Run(
		    kAda, Trade::kPlace, Trade::kVersion,
		    Trade::Place{std::string{venueId}, std::string{itemId}, side, totes, limit});
	}


	Result Move(
	    std::string_view command, std::string_view venueId, std::string_view itemId,
	    std::uint64_t totes)
	{
		return Run(
		    kAda, command, Company::kVersion,
		    Company::Move{"Ship1", std::string{venueId}, std::string{itemId}, totes});
	}


	Result Service(std::string_view command)
	{
		return Run(kAda, command, Company::kVersion, Company::Service{"Ship1"});
	}


	// Ada's company and her markets, as her query shows them.
	CompanyView Seen() const
	{
		const Manifest::Query::Snapshot snapshot =
		    Manifest::Query::Observe(world, services.identities, kAda);
		REQUIRE(snapshot.companies.size() == 1);
		return snapshot.companies[0];
	}


	ShipView Ship1() const
	{
		const CompanyView company = Seen();
		REQUIRE(company.ships.size() == 1);
		return company.ships[0];
	}


	MarketView Market(std::string_view venueId) const
	{
		for (const MarketView &market :
		     Manifest::Query::Observe(world, services.identities, kAda).markets)
			if (market.report.venueId == venueId)
				return market;
		FAIL("no report of " << venueId);
		return {};
	}


	// The good's line of Ada's report of the venue.
	World::Line Quote(std::string_view venueId, std::string_view itemId) const
	{
		for (const World::Line &line : Market(venueId).report.lines)
			if (line.itemId == itemId)
				return line;
		FAIL("no line of " << itemId << " at " << venueId);
		return {};
	}


	entt::entity Ship() const
	{
		return services.identities.Find(Kind::Ship, "Ship1");
	}


	// Steps until the ship's journey ends.
	void RunJourney()
	{
		for (std::uint64_t step = 0; step < kJourneySteps && !Ship1().journey->Ended(); ++step)
			Step();
		REQUIRE(Ship1().journey->Ended());
	}
};


// The company's totes of the item at the venue, available and reserved, 0 where it holds none.
World::Holding HoldingOf(const CompanyView &company, std::string_view venueId, std::string_view itemId)
{
	for (const World::Holding &holding : company.holdings)
		if (holding.venueId == venueId && holding.itemId == itemId)
			return holding;
	return {std::string{venueId}, std::string{itemId}, 0, 0};
}


// What a refused command must leave as it was: the company's credits, goods and orders and its ship's
// hold. Its clock, journey and life support move on with the step.
struct Business
{
	std::int64_t credits{0};
	std::vector<World::Holding> holdings;
	std::vector<World::Lot> cargo;
	std::vector<World::Opened> opened;
	std::size_t orders{0};


	explicit Business(const CompanyView &company)
	    : credits{company.credits}, holdings{company.holdings}, cargo{company.ships.at(0).cargo},
	      opened{company.ships.at(0).opened}, orders{company.orders.size()}
	{
	}


	bool operator==(const Business &) const = default;
};


// At Phestos: bought at the asks of Ada's live report, loaded, a bid left resting at Briseis, and the
// ship sent off, run until its cruise begins.
void ToCruise(Hosted &hosted)
{
	// At the start Phestos is live, where the ship is docked, and Briseis's published.
	CHECK(hosted.Market(kPhestos).live);
	CHECK(hosted.Market(kBriseis).report.source == World::Source::Published);
	CHECK_FALSE(hosted.Market(kBriseis).live);

	// Bought: the goods are the company's at Phestos, and the hold is as it was.
	const CompanyView start = hosted.Seen();
	CHECK(start.credits == 25000);
	REQUIRE(
	    hosted.Place(kPhestos, kGood, Side::Buy, 2, hosted.Quote(kPhestos, kGood).Ask()) ==
	    Result::Succeeded);
	CHECK(hosted.Seen().credits == 7833);
	REQUIRE(
	    hosted.Place(kPhestos, kOxygen, Side::Buy, 1, hosted.Quote(kPhestos, kOxygen).Ask()) ==
	    Result::Succeeded);
	REQUIRE(
	    hosted.Place(kPhestos, kCartridges, Side::Buy, 1, hosted.Quote(kPhestos, kCartridges).Ask()) ==
	    Result::Succeeded);
	const CompanyView bought = hosted.Seen();
	CHECK(HoldingOf(bought, kPhestos, kGood).available == 2);
	CHECK(HoldingOf(bought, kPhestos, kOxygen).available == 1);
	CHECK(HoldingOf(bought, kPhestos, kCartridges).available == 1);
	CHECK(bought.ships[0].cargo.empty());
	CHECK(bought.orders.empty());

	// Loaded, within the hold, from what the company has there.
	CHECK(hosted.Move(Company::kLoad, kPhestos, kGood, 3) == Result::InsufficientStock);
	for (const std::string_view item : {kGood, kOxygen, kCartridges})
		REQUIRE(
		    hosted.Move(Company::kLoad, kPhestos, item, item == kGood ? 2 : 1) == Result::Succeeded);
	const CompanyView loaded = hosted.Seen();
	CHECK(loaded.holdings.empty());
	CHECK(Aboard(loaded.ships[0], kGood) == 2);
	CHECK(Aboard(loaded.ships[0], kOxygen) == 1);
	CHECK(Aboard(loaded.ships[0], kCartridges) == 1);

	// A bid under Briseis's market rests, its escrow held, over the journey and the save.
	REQUIRE(hosted.Place(kBriseis, kGood, Side::Buy, 1, 1'000'000) == Result::Succeeded);
	const CompanyView resting = hosted.Seen();
	REQUIRE(resting.orders.size() == 1);
	CHECK(resting.orders[0].order.escrow > 0);
	CHECK(resting.credits + resting.orders[0].order.escrow == loaded.credits);

	REQUIRE(
	    hosted.Run(
	        kAda, Travel::kTravel, Travel::kVersion, Travel::Travel{"Ship1", std::string{kBriseis}}) ==
	    Result::Succeeded);
	CHECK(hosted.Ship1().journey->leg == Leg::Departing);
	CHECK(hosted.Ship1().dockedAt.empty());
	const std::uint64_t left = hosted.world.Clock().Step();

	// Refused in transit, each leaving the business as it was.
	const Business before{hosted.Seen()};
	CHECK(hosted.Move(Company::kLoad, kPhestos, kGood, 1) == Result::NotDocked);
	CHECK(hosted.Move(Company::kUnload, kBriseis, kGood, 1) == Result::NotDocked);
	CHECK(
	    hosted.Run(
	        kAda, Company::kUpgrade, Company::kVersion,
	        Company::Upgrade{"Ship1", "OfferCargoHolds", 1}) == Result::NotDocked);
	CHECK(Business{hosted.Seen()} == before);

	// Phestos's report is the published one once the ship has left its pad.
	CHECK_FALSE(hosted.Market(kPhestos).live);
	CHECK(hosted.Market(kPhestos).report.observed < left);

	for (std::uint64_t step = 0; step < kJourneySteps && hosted.Ship1().journey->leg != Leg::Cruising;
	     ++step)
		hosted.Step();
	REQUIRE(hosted.Ship1().journey->leg == Leg::Cruising);
}


// Cruising: the tanks refilled from the hold in flight, then docked at Briseis, the cartridge replaced,
// the copper unloaded and sold, the resting bid cancelled and the holds bought.
void FromCruise(Hosted &hosted)
{
	const ShipView cruising = hosted.Ship1();
	CHECK(cruising.lifeSupport.connectedTo.empty());
	REQUIRE(cruising.lifeSupport.tanks[0] < 10.0);
	CHECK(hosted.Service(Company::kRefill) == Result::Succeeded);
	const ShipView refilled = hosted.Ship1();

	// Full, less the step's use drawn after the command.
	MANIFEST_CHECK_NEAR(refilled.lifeSupport.tanks[0], 10.0, 1e-6);
	CHECK(refilled.lifeSupport.tanks[1] == 10.0);
	CHECK(refilled.lifeSupport.tanks[2] == 10.0);
	CHECK(Aboard(refilled, kOxygen) == 0);
	REQUIRE(refilled.opened.size() == 1);
	CHECK(refilled.opened[0].itemId == kOxygen);
	MANIFEST_CHECK_NEAR(
	    refilled.opened[0].quantity, 128.25 - (10.0 - cruising.lifeSupport.tanks[0]), 1e-6);

	hosted.RunJourney();
	const ShipView arrived = hosted.Ship1();
	CHECK(arrived.journey->leg == Leg::Arrived);
	CHECK(arrived.dockedAt == kBriseis);
	CHECK(arrived.lifeSupport.connectedTo == kBriseis);

	// The cargo stayed with the ship.
	CHECK(Aboard(arrived, kGood) == 2);
	CHECK(Aboard(arrived, kCartridges) == 1);

	// Briseis is live now, and Phestos published.
	CHECK(hosted.Market(kBriseis).live);
	CHECK(hosted.Market(kBriseis).report.source == World::Source::Docked);
	CHECK_FALSE(hosted.Market(kPhestos).live);

	const Business before{hosted.Seen()};
	CHECK(hosted.Move(Company::kUnload, kPhestos, kGood, 2) == Result::WrongVenue);
	CHECK(Business{hosted.Seen()} == before);

	// A fresh cartridge from the hold's tote, the other kept opened in it.
	CHECK(hosted.Service(Company::kReplace) == Result::Succeeded);
	const ShipView replaced = hosted.Ship1();
	CHECK(replaced.lifeSupport.cartridges[0] == 30.0);
	CHECK(Aboard(replaced, kCartridges) == 0);

	// Unloaded and sold down the bids of the live report to the level its second tote takes: the
	// proceeds are the company's, the copper the broker's, and no sell rests.
	REQUIRE(hosted.Move(Company::kUnload, kBriseis, kGood, 2) == Result::Succeeded);
	CHECK(HoldingOf(hosted.Seen(), kBriseis, kGood).available == 2);
	const std::int64_t unloaded = hosted.Seen().credits;
	std::uint64_t reach = 0;
	std::int64_t limit = 0;
	for (const World::Level &level : hosted.Quote(kBriseis, kGood).bids)
		if (reach < 2)
		{
			reach += level.totes;
			limit = level.price;
		}
	REQUIRE(reach >= 2);
	REQUIRE(hosted.Place(kBriseis, kGood, Side::Sell, 2, limit) == Result::Succeeded);
	const CompanyView sold = hosted.Seen();
	CHECK(sold.credits > unloaded);
	CHECK(
	    HoldingOf(sold, kBriseis, kGood) ==
	    World::Holding{std::string{kBriseis}, std::string{kGood}, 0, 0});
	REQUIRE(sold.orders.size() == 1);
	CHECK(sold.orders[0].order.side == Side::Buy);

	// The resting bid cancelled, its escrow given back.
	const std::int64_t escrow = sold.orders[0].order.escrow;
	REQUIRE(
	    hosted.Run(kAda, Trade::kCancel, Trade::kVersion, Trade::Cancel{sold.orders[0].orderId}) ==
	    Result::Succeeded);
	const CompanyView cancelled = hosted.Seen();
	CHECK(cancelled.orders.empty());
	CHECK(cancelled.credits == sold.credits + escrow);

	// The holds, bought with what the run earned, their capacity the ship's.
	const Company::Upgrade holds{"Ship1", "OfferCargoHolds", 1, kHoldsCost};
	const std::uint64_t sequence = hosted.services.requests.NextSequence(kAda);
	hosted.sunk += kHoldsSunk;
	REQUIRE(hosted.Run(kAda, Company::kUpgrade, Company::kVersion, holds) == Result::Succeeded);
	const CompanyView upgraded = hosted.Seen();
	CHECK(upgraded.credits == cancelled.credits - kHoldsCost);
	CHECK(upgraded.ships[0].hold == 2560);
	CHECK(upgraded.ships[0].systems == std::vector<World::Fitting>{{"SkillShipCargoHolds", 1}});

	// Retried, it is answered as it ran; asked again, refused; neither pays or fits.
	const Receipt retried = hosted.services.requests.Admit(
	    hosted.world, kAda, sequence, std::string{Company::kUpgrade}, Company::kVersion,
	    BinaryArchive::Write(holds, FormatVersion{Company::kVersion}));
	CHECK(retried.status == Receipt::Status::Completed);
	CHECK(retried.result == Result::Succeeded);
	CHECK(hosted.Run(kAda, Company::kUpgrade, Company::kVersion, holds) == Result::AlreadyFitted);
	CHECK(hosted.Seen() == upgraded);
}

void CheckLedger(const Hosted &hosted)
{
	CHECK_MESSAGE(
	    !hosted.creditBreach, "credits unaccounted for from step ", hosted.creditBreach.value_or(0));
	CHECK_MESSAGE(
	    !hosted.activityBreach, "a company's credits not its activities' from step ",
	    hosted.activityBreach.value_or(0));
	CHECK_MESSAGE(
	    !hosted.goodsBreach, "goods unaccounted for from step ", hosted.goodsBreach.value_or(0));

	// Each source and sink the ledger allows for was seen at work.
	CHECK(hosted.made > 0);
	CHECK(hosted.consumptions > 0);
}
} // namespace


TEST_CASE("The trading fixture's loop, saved in flight with a bid resting and replayed, ends alike")
{
	Hosted hosted{MANIFEST_MOD_DIRECTORY};
	hosted.Bootstrap();
	const std::vector<std::byte> start = hosted.world.Save();
	const std::uint64_t first = hosted.world.Clock().Step();
	hosted.world.SetRecording(true);
	ToCruise(hosted);
	const std::vector<std::byte> inFlight = hosted.world.Save();
	const std::size_t traced = hosted.trace.size();
	FromCruise(hosted);
	CheckLedger(hosted);

	// Loaded in flight, the bid resting, it goes on to the same outcomes and world.
	Hosted loaded{MANIFEST_MOD_DIRECTORY};
	loaded.Load(inFlight);
	REQUIRE(loaded.Seen().orders.size() == 1);
	REQUIRE(loaded.Ship1().journey->leg == Leg::Cruising);
	FromCruise(loaded);
	CheckLedger(loaded);
	CHECK(
	    loaded.trace ==
	    std::vector<Outcome>(
	        hosted.trace.begin() + static_cast<std::ptrdiff_t>(traced), hosted.trace.end()));
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());

	// Replayed from the bootstrap, the recorded commands reach the same world, the holds bought in the
	// step they were.
	const auto bought = std::ranges::find_if(
	    hosted.trace, [](const Outcome &outcome)
	    { return outcome.command == Company::kUpgrade && outcome.result == Result::Succeeded; });
	REQUIRE(bought != hosted.trace.end());
	Hosted replayed{MANIFEST_MOD_DIRECTORY};
	replayed.Load(start);
	for (std::uint64_t step = first; step < hosted.world.Clock().Step(); ++step)
	{
		for (const Jettison::Sim::AppliedCommand &applied : hosted.world.Recorded())
			if (applied.step == step)
				replayed.world.Commands().Push(applied.command);
		if (step + 1 == bought->step)
			replayed.sunk += kHoldsSunk;
		replayed.Step();
	}
	CheckLedger(replayed);
	CHECK(replayed.world.StateHash() == hosted.world.StateHash());

	// The same in every build the gate runs: Debug, Release, sanitised and the TUI off. It moves with
	// what a save holds, the fixture's content or stream, or the engine's movement or save format.
	CHECK(hosted.world.StateHash() == 0x4851fbc5a4aad95bULL);
}


TEST_CASE("The trading fixture's loop, backed up in flight with a bid resting and restored, ends alike")
{
	namespace Host = Manifest::Host;
	const Jettison::Test::Scratch scratch{"fixture-backup"};

	Hosted hosted{MANIFEST_MOD_DIRECTORY};
	const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Directory() / "world");
	Host::Journal journal{
	    directory, Host::RunningIdentity(*hosted.session), {}, {}, {scratch.Directory() / "backups"}};
	hosted.pJournal = &journal;
	hosted.Bootstrap();
	ToCruise(hosted);

	// The server stopped in flight: its snapshot, and the backup of it.
	journal.Stop(hosted.world);
	std::vector<std::filesystem::path> backups;
	for (const std::filesystem::directory_entry &entry :
	     std::filesystem::directory_iterator{scratch.Directory() / "backups"})
		backups.push_back(entry.path());
	REQUIRE(backups.size() == 1);

	Hosted restored{MANIFEST_MOD_DIRECTORY};
	const Host::WorldDirectory into = Host::OpenWorldDirectory(scratch.Directory() / "restored");
	Host::Journal again =
	    Host::Restore(backups[0], into, Host::RunningIdentity(*restored.session), restored.world);
	restored.credits = Credits(restored.world.Registry());
	restored.pJournal = &again;
	CHECK(restored.world.StateHash() == hosted.world.StateHash());

	// The bid resting with its escrow, the ship cruising and every request's outcome as it was.
	const CompanyView company = restored.Seen();
	REQUIRE(company.orders.size() == 1);
	CHECK(company.orders[0].order.escrow == hosted.Seen().orders[0].order.escrow);
	CHECK(restored.Ship1().journey->leg == Leg::Cruising);
	const std::uint64_t next = hosted.services.requests.NextSequence(kAda);
	CHECK(restored.services.requests.NextSequence(kAda) == next);
	for (std::uint64_t sequence = 1; sequence < next; ++sequence)
	{
		const auto was = hosted.services.requests.Outcome(kAda, sequence);
		const auto is = restored.services.requests.Outcome(kAda, sequence);
		REQUIRE(was != nullptr);
		REQUIRE(is != nullptr);
		CHECK(is->result == was->result);
		CHECK(is->step == was->step);
	}

	// Served on from the restore, through the journal, it reaches the loop's own world.
	FromCruise(restored);
	CheckLedger(restored);
	CHECK(restored.world.StateHash() == 0x4851fbc5a4aad95bULL);
}


TEST_CASE("The trading fixture's loop from the pack is the one from the directory, step for step")
{
	const auto identity = [](const std::string &content)
	{
		return Manifest::Host::Validate({content, {MANIFEST_FIXTURE_OVERLAY}, "trading"})
		    .identity.manifest;
	};
	CHECK(identity(MANIFEST_MOD_PACK) == identity(MANIFEST_MOD_DIRECTORY));

	Hosted directory{MANIFEST_MOD_DIRECTORY};
	Hosted pack{MANIFEST_MOD_PACK};
	for (Hosted *hosted : {&directory, &pack})
	{
		hosted->Bootstrap();
		ToCruise(*hosted);
		FromCruise(*hosted);
		CheckLedger(*hosted);
	}
	CHECK(pack.trace == directory.trace);
	CHECK(pack.world.Clock().Step() == directory.world.Clock().Step());
	CHECK(pack.world.StateHash() == directory.world.StateHash());
}


TEST_CASE("The trading fixture's cruise fast-forwarded is the one stepped, at every stop")
{
	Hosted forwarded{MANIFEST_MOD_DIRECTORY};
	Hosted stepped{MANIFEST_MOD_DIRECTORY};
	for (Hosted *hosted : {&forwarded, &stepped})
	{
		hosted->Bootstrap();
		ToCruise(*hosted);
	}
	REQUIRE(forwarded.world.Save() == stepped.world.Save());

	// The cruise passed over between what wakes a system (its arrival, a batch finishing, the bid's
	// lapse, a turn), the economy working and the crew breathing throughout, then docking stepped; and
	// each stop the world stepping reaches.
	std::uint64_t calls = 0;
	const auto forward = [&](std::uint64_t until)
	{
		forwarded.world.FastForward(until);
		(void)forwarded.world.Events().Take();
		++calls;
		while (stepped.world.Clock().Step() < forwarded.world.Clock().Step())
		{
			stepped.world.Step();
			(void)stepped.world.Events().Take();
		}
		REQUIRE(forwarded.world.Save() == stepped.world.Save());
	};
	const std::uint64_t end = forwarded.world.Clock().Step() + kJourneySteps;
	while (!forwarded.Ship1().journey->Ended() && forwarded.world.Clock().Step() < end)
		forward(end);
	REQUIRE(forwarded.Ship1().journey->leg == Leg::Arrived);
	const std::uint64_t steps = forwarded.world.Clock().Step() - (end - kJourneySteps);
	MESSAGE(steps << " steps to Briseis in " << calls << " calls");
	CHECK(calls * 4 < steps);

	// An hour docked at Briseis passed over too, its venue's report the one stepping leaves, observed
	// at the clock (L28).
	REQUIRE_FALSE(forwarded.Ship1().dockedAt.empty());
	calls = 0;
	const std::uint64_t hour = forwarded.world.Clock().Step() + std::uint64_t{60} * 60;
	while (forwarded.world.Clock().Step() < hour)
		forward(hour);
	MESSAGE("an hour docked in " << calls << " calls");
	CHECK(calls * 4 < std::uint64_t{60} * 60);
}


// Nia's ship and Ada's, the trader the overlay adds and the player.
const std::vector<std::string> kTraderShips{"Ship1", "Ship2"};


// With no client connected, a scenario's NPC trader and a player whose ship has its standing policy
// trade as the server's loop steps the world (D-097), passing over what it may (Jettison::Sim::Quiet).
TEST_CASE("An NPC and a player with no client trade alone, saved mid-job, loaded and replayed alike")
{
	const std::vector<std::filesystem::path> overlays{
	    MANIFEST_FIXTURE_OVERLAY, MANIFEST_TRADER_OVERLAY};
	Hosted hosted{MANIFEST_MOD_DIRECTORY, overlays};
	REQUIRE(
	    hosted.Run(
	        kHost, Company::kProvision, Company::kVersion,
	        Company::Provision{"Ada", "Ada", "Ada Co", "Kestrel"}) == Result::Succeeded);
	entt::registry &registry = hosted.world.Registry();
	const auto ship = [&](const Hosted &on, const std::string &id)
	{ return on.services.identities.Find(Kind::Ship, id); };

	// Both cruises on the drive's power law, as the bootstrap's, so that a trade is minutes (D-090).
	for (const std::string &id : kTraderShips)
		registry.get<Manifest::Space::CruiseDrive>(ship(hosted, id)).profile.reset();
	const std::vector<std::byte> start = hosted.world.Save();
	const std::uint64_t first = hosted.world.Clock().Step();
	hosted.world.SetRecording(true);
	REQUIRE(
	    hosted.Run(
	        kAda, Manifest::Policy::kSet, Manifest::Policy::kVersion,
	        Manifest::Policy::Set{"Ship2", true, 0, 0}) == Result::Succeeded);
	CHECK(registry.get<const World::Principal>(hosted.services.identities.Find(Kind::Principal, "Nia"))
	          .npc);

	// Each lot a job sells or keeps after selling, and its company's credits as the run ends.
	const auto balance = [&](const Hosted &on, const std::string &id)
	{
		const entt::entity company = on.services.identities.Find(
		    Kind::CompanyAccount, on.world.Registry().get<const World::Ship>(ship(on, id)).companyId);
		return on.world.Registry().get<const World::Account>(company).balance;
	};
	std::map<std::string, int> sales;
	std::map<std::string, World::Job> jobs;
	std::optional<std::vector<std::byte>> midJob;
	std::uint64_t saved = 0;
	std::uint64_t calls = 0;
	bool padLost = false;
	const std::uint64_t end = first + std::uint64_t{60} * 60 * 25;
	while (hosted.world.Clock().Step() < end)
	{
		hosted.world.FastForward(end);
		(void)hosted.world.Events().Take();
		++calls;
		for (const std::string &id : kTraderShips)
		{
			const World::Job &job = registry.get<const World::Job>(ship(hosted, id));
			const World::Job &was = jobs[id];
			sales[id] += was.totes > 0 && job.totes < was.totes && job.phase != World::Phase::Buying;
			jobs[id] = job;
			const auto *journey = registry.try_get<const World::Journey>(ship(hosted, id));
			padLost = padLost || (journey && journey->failure == World::Failure::PadLost);
		}

		// Saved with Ada's lot aboard and under way to its buyer.
		const auto *pJourney = registry.try_get<const World::Journey>(ship(hosted, "Ship2"));
		if (!midJob && jobs["Ship2"].phase == World::Phase::ToDestination && pJourney &&
		    pJourney->leg == Leg::Cruising)
		{
			midJob = hosted.world.Save();
			saved = hosted.world.Clock().Step();
		}
	}
	for (const std::string &id : kTraderShips)
	{
		CHECK_MESSAGE(sales[id] > 0, id);

		// What it holds counted at what it paid, since the run may end with a lot aboard.
		const World::Job &job = registry.get<const World::Job>(ship(hosted, id));
		CHECK_MESSAGE(balance(hosted, id) + (job.totes > 0 ? job.cost : 0) > 25000, id);
	}

	// Every arrival docked: none circled the point above its pad until the pad lapsed, as one did
	// before Jettison's docks stopped a ship out along its pad's normal first.
	CHECK_FALSE(padLost);
	REQUIRE(midJob);
	const std::uint64_t steps = end - first;
	MESSAGE(steps << " steps in " << calls << " calls");

	// The cruises passed over. A ship flown in a station's frame is steered every step, and here each
	// docked wait has the other ship so flown: choosing per hour, both hop between the stations of
	// Phestos's one orbit (W21), so most of the run is flown so.
	CHECK(calls < steps);

	// Loaded mid-job, and compared below.
	Hosted loaded{MANIFEST_MOD_DIRECTORY, overlays};
	loaded.world.Load(*midJob);
	REQUIRE(loaded.world.Clock().Step() == saved);
	Manifest::Host::ForwardTo(loaded.world, end, Manifest::Host::kDropEvents);

	// Replayed from the start through every step, the one command recorded, it reaches the same world
	// with the ledger kept: nothing the fast-forward passed over was a decision.
	Hosted replayed{MANIFEST_MOD_DIRECTORY, overlays};
	replayed.Load(start);
	for (std::uint64_t step = first; step < end; ++step)
	{
		for (const Jettison::Sim::AppliedCommand &applied : hosted.world.Recorded())
			if (applied.step == step)
				replayed.world.Commands().Push(applied.command);
		replayed.Step();
	}
	CheckLedger(replayed);
	CHECK(replayed.world.StateHash() == hosted.world.StateHash());

	// The same in every build the gate runs; it moves as the fixture's does.
	CHECK(hosted.world.StateHash() == 0xe6ed6af4e365fb12ULL);

	// Loaded mid-job, it went on to the same world, but for how near the last ship to land at a pad now
	// free came to it: a load drifts a ship near a station by a hair (docs/persistence.md).
	for (Hosted *pWorld : {&hosted, &loaded})
		for (const auto [entity, pad] : pWorld->world.Registry().view<Jettison::Dock::Berth>().each())
			if (pad.state == Jettison::Dock::BerthState::Free)
				pad.nearest = 0.0;
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
}

// The step's per-item work shared over threads (SimWorld::ComputeThenApply: the brokers' requotes, the
// regions' production and payroll) leaves the world as the stepping thread alone does, to the bit.
TEST_CASE("The traders' day on the stepping thread alone is the one shared over threads")
{
	const std::vector<std::filesystem::path> overlays{
	    MANIFEST_FIXTURE_OVERLAY, MANIFEST_TRADER_OVERLAY};
	Hosted alone{MANIFEST_MOD_DIRECTORY, overlays};
	Hosted shared{MANIFEST_MOD_DIRECTORY, overlays};
	alone.world.SetWorkerThreads(0);
	shared.world.SetWorkerThreads(3);
	for (Hosted *pHosted : {&alone, &shared})
	{
		REQUIRE(
		    pHosted->Run(
		        kHost, Company::kProvision, Company::kVersion,
		        Company::Provision{"Ada", "Ada", "Ada Co", "Kestrel"}) == Result::Succeeded);

		// Both cruises on the drive's power law, as the NPC run's above, so the day holds several
		// trades.
		for (const std::string &id : kTraderShips)
			pHosted->world.Registry()
			    .get<Manifest::Space::CruiseDrive>(pHosted->services.identities.Find(Kind::Ship, id))
			    .profile.reset();
		REQUIRE(
		    pHosted->Run(
		        kAda, Manifest::Policy::kSet, Manifest::Policy::kVersion,
		        Manifest::Policy::Set{"Ship2", true, 0, 0}) == Result::Succeeded);
		const std::uint64_t end = pHosted->world.Clock().Step() + std::uint64_t{60} * 60 * 24;
		Manifest::Host::ForwardTo(pHosted->world, end, Manifest::Host::kDropEvents);
	}
	REQUIRE(shared.world.Workers().Threads() == 3);
	CHECK(alone.world.Workers().Threads() == 0);
	CHECK(shared.world.StateHash() == alone.world.StateHash());
}


// Fast-forwards the world to the step, passing over what it may.
// Through the journal when given, as a server steps.
void ForwardTo(Hosted &hosted, std::uint64_t step)
{
	while (hosted.world.Clock().Step() < step)
	{
		if (hosted.pJournal != nullptr)
			hosted.pJournal->Advance(hosted.world, step - hosted.world.Clock().Step());
		else
			hosted.world.FastForward(step);
		(void)hosted.world.Events().Take();
	}
}


// Ada provisioned at Phestos on the manned drive, her reports Phestos's Highport and Briseis's alone,
// as Trader's, so her lot is copper to Briseis; the rest of her hold, for a heavy run, full of copper
// of her own; her tanks 16 totes of reaction mass short, so she refuels as she leaves; and her ship's
// standing policy on. Its ledger of credits starts after provisioning, as the bootstrap's; a ship
// refuelling turns totes into its tanks' kilograms, so the ledger of goods is not kept.
void Manned(Hosted &hosted, bool fullHold)
{
	REQUIRE(
	    hosted.Run(
	        kHost, Company::kProvision, Company::kVersion,
	        Company::Provision{"Ada", "Ada", "Ada Co", "Kestrel"}) == Result::Succeeded);
	entt::registry &registry = hosted.world.Registry();
	hosted.credits = Credits(registry);
	hosted.creditBreach.reset();
	const std::uint64_t ballast = fullHold ? hosted.Ship1().hold - 2 : 0;
	std::erase_if(
	    registry.get<World::Reports>(*registry.view<World::Reports>().begin()).reports,
	    [](const World::Report &report)
	    { return report.venueId != kPhestos && report.venueId != kBriseis; });
	if (ballast > 0)
		registry.patch<World::Cargo>(
		    hosted.Ship(),
		    [&](World::Cargo &cargo) { cargo.lots.push_back({std::string{kGood}, ballast}); });
	const double tote = 112.5;
	registry.patch<World::Fuel>(
	    hosted.Ship(), [&](World::Fuel &fuel) { fuel.reactionMass -= 16 * tote; });
	REQUIRE(
	    hosted.Run(
	        kAda, Manifest::Policy::kSet, Manifest::Policy::kVersion,
	        Manifest::Policy::Set{"Ship1", true, 0, 0}) == Result::Succeeded);
}

// The ship's policy's lot, and its cruise to it as it set out.
struct Departed
{
	World::Job job;
	Manifest::Space::Cruising cruising;
	World::Fuel fuel;
	double seconds{0.0};
};


// Stepped, the ledger of credits kept, until the ship's policy has bought its lot, loaded it and set
// out on its cruise: refuelled full as it left, its tanks less what the job is to charge to the lot,
// the share of the cruise it thrusts its job's.
Departed Depart(Hosted &hosted)
{
	const entt::registry &registry = hosted.world.Registry();
	for (std::uint64_t step = 0;
	     step < kJourneySteps && !registry.all_of<Manifest::Space::Cruising>(hosted.Ship()); ++step)
		hosted.Step();
	REQUIRE(registry.all_of<Manifest::Space::Cruising>(hosted.Ship()));
	CHECK_FALSE(hosted.creditBreach);
	CHECK_FALSE(hosted.activityBreach);
	const Departed departed{
	    registry.get<const World::Job>(hosted.Ship()),
	    registry.get<const Manifest::Space::Cruising>(hosted.Ship()), hosted.Ship1().fuel};
	const World::Job &job = departed.job;
	CHECK(job.itemId == kGood);
	CHECK(job.sourceId == kPhestos);
	CHECK(job.destinationId == kBriseis);
	CHECK(job.totes == 2);
	const World::Fuel tanks = hosted.Ship1().fuelTanks;
	CHECK(job.reactionMassKilograms > 0.0);
	CHECK(
	    departed.fuel.reactionMass + job.reactionMassKilograms == doctest::Approx(tanks.reactionMass));
	CHECK(job.pelletKilograms > 0.0);
	CHECK(departed.fuel.pellets + job.pelletKilograms == doctest::Approx(tanks.pellets));
	REQUIRE(departed.cruising.profile);
	CHECK(
	    departed.cruising.profile->thrustShare.value_or(1.0f) ==
	    doctest::Approx(job.thrustBps / double{World::kFullThrustBps}));
	Departed timed = departed;
	timed.seconds =
	    static_cast<double>(departed.cruising.arrivalStep - departed.cruising.departureStep) *
	    hosted.world.FixedStep();
	return timed;
}


// Two minutes about the step, stepped in a world loaded from the save before them, are the world
// fast-forwarded across them, to the byte.
void Across(Hosted &forwarded, std::uint64_t step)
{
	const std::uint64_t minute = std::uint64_t{60} * 60;
	ForwardTo(forwarded, step - minute);
	Hosted stepped{MANIFEST_MOD_DIRECTORY};
	stepped.world.Load(forwarded.world.Save());
	while (stepped.world.Clock().Step() < step + minute)
	{
		stepped.world.Step();
		(void)stepped.world.Events().Take();
	}
	ForwardTo(forwarded, step + minute);
	CHECK(forwarded.world.Save() == stepped.world.Save());
}


// Fast-forwarded until the ship's journey has docked at Briseis.
void Arrive(Hosted &hosted, const Departed &departed)
{
	const std::uint64_t end = departed.cruising.arrivalStep + kJourneySteps;
	while (!hosted.Ship1().journey->Ended() && hosted.world.Clock().Step() < end)
	{
		hosted.world.FastForward(end);
		(void)hosted.world.Events().Take();
	}
	REQUIRE(hosted.Ship1().journey->leg == Leg::Arrived);
	CHECK(hosted.Ship1().dockedAt == kBriseis);
}


// The burn a hard run is a decision of (W21, D-107, D-108), on the manned drive rather than the
// fixture's power law: Ada's policy carries two totes of copper from Phestos to Briseis, once with her
// hold otherwise empty and once with it full, and, choosing the most an hour, flies the light lot
// at half thrust, its pellets now sold there and so charged for (L132), and the heavy one at the little
// its tanks reach, each refuelled as it leaves, the fuel it burns kept for the lot's charge and its
// time as long as its thrust makes it. Days of cruise are passed over, so stepping is compared across
// each switch of thrust and a save mid-coast.
TEST_CASE(
    "On the manned drive a policy flies a light lot faster than a heavy one, fast-forwarded to "
    "the bytes stepping leaves")
{
	Hosted light{MANIFEST_MOD_DIRECTORY};
	Manned(light, false);
	const Departed fast = Depart(light);
	CHECK(fast.job.thrustBps == World::kFullThrustBps / 2);

	// Across its boost's end, at twice the thrust it holds after.
	const Jettison::Transit::ThrustSeconds fastThrust = Jettison::Transit::Thrust(
	    *fast.cruising.profile, Jettison::Transit::Length(fast.cruising.course));
	REQUIRE(fastThrust.boost > 0.0);
	Across(
	    light, fast.cruising.departureStep + static_cast<std::uint64_t>(std::llround(
	                                             fastThrust.boost / light.world.FixedStep())));

	// Docked, its policy charges the lot its fuel and sells it.
	Arrive(light, fast);
	for (std::uint64_t step = 0; step < kJourneySteps && Aboard(light.Ship1(), kGood) > 0; ++step)
		light.Step();
	CHECK(Aboard(light.Ship1(), kGood) == 0);
	CHECK_FALSE(light.creditBreach);
	CHECK_FALSE(light.activityBreach);

	Hosted heavy{MANIFEST_MOD_DIRECTORY};
	Manned(heavy, true);
	const Departed slow = Depart(heavy);

	// Below the least of the shares listed: the most its tanks reach.
	CHECK(slow.job.thrustBps < 1000);
	CHECK(slow.job.reactionMassKilograms > fast.job.reactionMassKilograms);
	CHECK(slow.seconds > 2 * fast.seconds);
	MESSAGE(
	    "light at " << fast.job.thrustBps << " bps, " << fast.seconds / 86400 << " days, "
	                << fast.job.reactionMassKilograms << " kg; heavy at " << slow.job.thrustBps
	                << " bps, " << slow.seconds / 86400 << " days, " << slow.job.reactionMassKilograms
	                << " kg");

	// Across its thrust's end, where it starts to coast.
	const Jettison::Transit::ThrustSeconds slowThrust = Jettison::Transit::Thrust(
	    *slow.cruising.profile, Jettison::Transit::Length(slow.cruising.course));
	Across(
	    heavy, slow.cruising.departureStep +
	               static_cast<std::uint64_t>(std::llround(
	                   (slowThrust.boost + slowThrust.sustained) / heavy.world.FixedStep())));

	// Its policy off, so that it leaves Briseis on its owner's command alone.
	REQUIRE(
	    heavy.Run(
	        kAda, Manifest::Policy::kSet, Manifest::Policy::kVersion,
	        Manifest::Policy::Set{"Ship1", false, 0, 0}) == Result::Succeeded);

	// Saved mid-coast and loaded, it docks to the world it would have.
	const std::uint64_t midway = (slow.cruising.departureStep + slow.cruising.arrivalStep) / 2;
	ForwardTo(heavy, midway);
	Hosted loaded{MANIFEST_MOD_DIRECTORY};
	loaded.world.Load(heavy.world.Save());
	Arrive(heavy, slow);
	ForwardTo(loaded, heavy.world.Clock().Step());
	CHECK(loaded.world.Save() == heavy.world.Save());

	// Docked with its tanks all but dry, a leg back is refused with refuelling off, and with it on is
	// refuelled and flown.
	REQUIRE(
	    heavy.Run(kAda, Company::kSetRefuel, Company::kVersion, Company::SetRefuel{"Ship1", false}) ==
	    Result::Succeeded);
	const Travel::Travel back{"Ship1", std::string{kPhestos}, 100};
	const World::Fuel dry = heavy.Ship1().fuel;
	CHECK(heavy.Run(kAda, Travel::kTravel, Travel::kVersion, back) == Result::InsufficientFuel);
	CHECK(heavy.Ship1().fuel == dry);
	REQUIRE(
	    heavy.Run(kAda, Company::kSetRefuel, Company::kVersion, Company::SetRefuel{"Ship1", true}) ==
	    Result::Succeeded);
	CHECK(heavy.Run(kAda, Travel::kTravel, Travel::kVersion, back) == Result::Succeeded);
	CHECK(heavy.Ship1().fuel.reactionMass > dry.reactionMass);
	CHECK_FALSE(heavy.creditBreach);
	CHECK_FALSE(heavy.activityBreach);
}


TEST_CASE(
    "A hauler crosses its drive's 1,000 km on thrusters at each end, burning deuterium only between")
{
	Hosted hosted{MANIFEST_MOD_DIRECTORY, {MANIFEST_FIXTURE_OVERLAY, MANIFEST_FREIGHTER_OVERLAY}};
	REQUIRE(
	    hosted.Run(
	        kHost, Company::kProvision, Company::kVersion,
	        Company::Provision{"Ada", "Ada", "Ada Co", "Kestrel"}) == Result::Succeeded);
	entt::registry &registry = hosted.world.Registry();
	const entt::entity ship = hosted.Ship();
	CHECK(registry.get<const World::Ship>(ship).hullId == "HullFreighterMedium");
	const Manifest::Space::CruiseDrive drive = registry.get<const Manifest::Space::CruiseDrive>(ship);
	CHECK(drive.departureClearance == 998'000.0);
	CHECK(drive.arrivalClearance == 998'000.0);
	CHECK(hosted.Ship1().fuel == World::Fuel{400'000.0, 100.0});

	// A magazine at 4 kg takes the totes its 96 kg of room needs, eight of 12.5 kg, as the journey
	// refuels before it starts; the 4 kg of the last left in its opened tote stay in the hold.
	registry.patch<World::Fuel>(ship, [](World::Fuel &fuel) { fuel.pellets = 4.0; });
	const World::Fuel before = hosted.Ship1().fuel;

	// To Vale, a station of Phestos's, at the hauler's sustained 0.3 g.
	constexpr std::string_view kVale = "VenueThingvellir";
	const double metres = glm::distance(
	    registry.get<const Jettison::Sim::Transform>(ship).position,
	    registry
	        .get<const Jettison::Sim::Transform>(
	            Travel::StationOf(registry, hosted.services.fleet.Content(), kVale))
	        .position);
	REQUIRE(
	    hosted.Run(
	        kAda, Travel::kTravel, Travel::kVersion,
	        Travel::Travel{"Ship1", std::string{kVale}, World::kFullThrustBps, 300}) ==
	    Result::Succeeded);
	const World::Fuel after = hosted.Ship1().fuel;
	const World::Fuel burned{before.reactionMass - after.reactionMass, before.pellets - after.pellets};

	const Manifest::Content::DriveDefinition &hauler =
	    *Manifest::Content::DriveOf(hosted.services.fleet.Content(), "HullFreighterMedium");
	CHECK(hauler.pelletItemId == "ItemDeuteriumPellets");
	CHECK(
	    registry.get<const World::Journey>(ship).paid.reactionMass ==
	    doctest::Approx(burned.reactionMass));
	CHECK(after.pellets < 100.0);
	CHECK(after.pellets > 90.0);
	const World::Cargo &hold = registry.get<const World::Cargo>(ship);
	const auto opened = std::ranges::find(hold.opened, "ItemDeuteriumPellets", &World::Opened::itemId);
	REQUIRE(opened != hold.opened.end());
	CHECK(opened->quantity == doctest::Approx(4.0));
	CHECK(std::ranges::find(hold.lots, "ItemDeuteriumPellets", &World::Lot::itemId) == hold.lots.end());

	for (std::uint64_t step = 0; step < kJourneySteps && hosted.Ship1().journey->leg != Leg::Cruising;
	     ++step)
		hosted.Step();
	REQUIRE(hosted.Ship1().journey->leg == Leg::Cruising);
	const Manifest::Space::Cruising cruising = registry.get<const Manifest::Space::Cruising>(ship);
	CHECK(cruising.departureClearance >= 998'000.0);
	CHECK(cruising.arrivalClearance >= 998'000.0);

	// Leaving and arriving with the two stations' orbital velocities about Phestos (L37).
	CHECK(glm::length(cruising.departureVelocity) == doctest::Approx(5763.4).epsilon(0.02));
	CHECK(glm::length(cruising.arrivalVelocity) == doctest::Approx(5763.4).epsilon(0.02));

	// Settled as it set out, what its tanks gave is what the journey paid.
	const World::Journey journey = registry.get<const World::Journey>(ship);
	CHECK(
	    before.reactionMass - hosted.Ship1().fuel.reactionMass ==
	    doctest::Approx(journey.paid.reactionMass));
	const double tonnes =
	    Travel::TonnesAboard(
	        registry, hosted.services.identities, hosted.services.fleet.Content(), ship) +
	    ((journey.paid.reactionMass + journey.paid.pellets) / 1000.0);
	const double seconds =
	    static_cast<double>(cruising.arrivalStep - cruising.departureStep) * hosted.world.FixedStep();
	const double crossing = 2.0 * std::sqrt(998'000.0 / 15.0);
	CHECK(seconds > 2.0 * crossing);
	MESSAGE(
	    "Kaupangr to Vale by hauler: " << metres / 1000.0 << " km, cruising " << seconds / 3600.0
	                                   << " h, two crossings of " << crossing << " s each, "
	                                   << burned.reactionMass << " kg of reaction mass and "
	                                   << burned.pellets << " kg of deuterium");

	// What the drive thrusts between its crossings, as the ship is flown about Phestos, is what burns;
	// the crossings burn nothing.
	const Manifest::Space::StarSystem &system = hosted.services.fleet.Content().systems.front();
	REQUIRE(cruising.carrier == "PlanetPhestos");
	const World::Fuel flown = Travel::Burned(
	    hauler,
	    Manifest::Test::FlownThrust(
	        cruising, hosted.world.FixedStep(),
	        [&](std::uint64_t step)
	        {
		        ForwardTo(hosted, step);
		        return registry.get<const Jettison::Sim::Transform>(ship).position -
		               Manifest::Space::EvaluateBody(
		                   system, static_cast<std::size_t>(system.Find("PlanetPhestos")),
		                   hosted.world.Clock().Now());
	        }),
	    tonnes);
	CHECK(journey.paid.reactionMass == doctest::Approx(flown.reactionMass).epsilon(0.01));
	CHECK(journey.paid.pellets == doctest::Approx(flown.pellets).epsilon(0.01));

	ForwardTo(hosted, cruising.arrivalStep - 1);
	hosted.RunJourney();
	CHECK(hosted.Ship1().journey->leg == Leg::Arrived);
	CHECK(hosted.Ship1().dockedAt == kVale);
}


// Bo, a player whose company is given a million credits for the purpose, buys every ask resting at
// the venue for the item, a turn at a time, until its broker has none left to post: a shortage made
// through the book, the broker's next quotes at an empty stock.
void Hoard(
    Hosted &hosted, const Manifest::Content::ContentSet &content, std::string_view venueId,
    std::string_view itemId)
{
	const Actor bo{ActorKind::Principal, "Bo"};
	REQUIRE(
	    hosted.Run(
	        kHost, Company::kProvision, Company::kVersion,
	        Company::Provision{"Bo", "Bo", "Bo Co", "Kestrel"}) == Result::Succeeded);
	entt::registry &registry = hosted.world.Registry();
	const entt::entity account = hosted.services.identities.Find(
	    Kind::CompanyAccount,
	    registry.get<const World::Ship>(hosted.services.identities.Find(Kind::Ship, "Ship1"))
	        .companyId);
	registry.patch<World::Account>(account, [](World::Account &funds) { funds.balance = 1'000'000; });
	const auto turn = static_cast<std::uint64_t>(
	    std::llround(content.tuning.economy.intervalSeconds / hosted.world.FixedStep()));
	for (int round = 0; round < 4; ++round)
	{
		std::int64_t limit = 0;
		std::uint64_t totes = 0;
		for (const auto &[entity, order] : registry.view<const World::Order>().each())
			if (order.venueId == venueId && order.itemId == itemId && order.side == Side::Sell)
			{
				limit = std::max(limit, order.limit);
				totes += order.remaining;
			}
		if (totes == 0)
			break;
		REQUIRE(
		    hosted.Run(
		        bo, Trade::kPlace, Trade::kVersion,
		        Trade::Place{std::string{venueId}, std::string{itemId}, Side::Buy, totes, limit}) ==
		    Result::Succeeded);
		const std::uint64_t requoted = (hosted.world.Clock().Step() / turn + 1) * turn;
		while (hosted.world.Clock().Step() < requoted)
			hosted.Step();
	}
}


// A glut: the venue's broker given the totes, a windfall, and every broker requoted.
void Glut(
    Hosted &hosted, const Manifest::Content::ContentSet &content, std::string_view venueId,
    std::string_view itemId, std::uint64_t totes)
{
	entt::registry &registry = hosted.world.Registry();
	const entt::entity broker = hosted.services.identities.Find(Kind::Broker, std::string{venueId});
	registry.patch<World::Stock>(
	    broker,
	    [&](World::Stock &stock)
	    {
		    for (World::Holding &holding : stock.holdings)
			    if (holding.itemId == itemId)
				    holding.available += totes;
	    });
	Trade::Quote(hosted.world, hosted.services.identities, content);
}


// The totes of the item the venue's broker holds, free or in its asks.
std::uint64_t BrokerTotes(const Hosted &hosted, std::string_view venueId, std::string_view itemId)
{
	const entt::entity broker = hosted.services.identities.Find(Kind::Broker, std::string{venueId});
	for (const World::Holding &holding :
	     hosted.world.Registry().get<const World::Stock>(broker).holdings)
		if (holding.itemId == itemId)
			return holding.available + holding.reserved;
	return 0;
}


// Ada provisioned at Phestos, the reports published the markets as they stand, Phestos's Highport and
// Briseis's alone, so her trades are between the planets rather than hops round Phestos's orbit, which
// make more an hour (W21), and her ship's standing policy on: the ship's ID, its cruise the drive's
// power law.
std::string Trader(Hosted &hosted)
{
	Trade::Publish(hosted.world, hosted.services.identities, hosted.services.fleet.Content());
	REQUIRE(
	    hosted.Run(
	        kHost, Company::kProvision, Company::kVersion,
	        Company::Provision{"Ada", "Ada", "Ada Co", "Kestrel"}) == Result::Succeeded);
	entt::registry &registry = hosted.world.Registry();
	std::string shipId;
	for (const auto &[entity, identity, ship] :
	     registry.view<const World::Identity, const World::Ship>().each())
		if (registry
		        .get<const World::Company>(
		            hosted.services.identities.Find(Kind::Company, ship.companyId))
		        .principalId == "Ada")
		{
			shipId = identity.id;
			registry.get<Manifest::Space::CruiseDrive>(entity).profile.reset();
		}
	REQUIRE_FALSE(shipId.empty());
	std::erase_if(
	    registry.get<World::Reports>(*registry.view<World::Reports>().begin()).reports,
	    [](const World::Report &report)
	    { return report.venueId != kPhestos && report.venueId != kBriseis; });
	REQUIRE(
	    hosted.Run(
	        kAda, Manifest::Policy::kSet, Manifest::Policy::kVersion,
	        Manifest::Policy::Set{shipId, true, 0, 0}) == Result::Succeeded);
	return shipId;
}


// Prices moved by stock (W19, D-102), as a trader's standing policy meets them in the trading fixture:
// unshocked, Ada's first job carries copper from Phestos to Briseis.
TEST_CASE(
    "A shortage pulls a cargo in and a glut sends one away, fast-forwarded to the bytes stepping "
    "leaves")
{
	const std::vector<std::filesystem::path> overlays{MANIFEST_FIXTURE_OVERLAY};
	const Manifest::Content::ContentSet content =
	    Manifest::Host::Validate({MANIFEST_MOD_DIRECTORY, overlays, "trading"});
	Hosted unshocked{MANIFEST_MOD_DIRECTORY, overlays};
	const std::string unshockedShip = Trader(unshocked);
	const auto job = [](const Hosted &hosted, const std::string &shipId) -> const World::Job &
	{
		return hosted.world.Registry().get<const World::Job>(
		    hosted.services.identities.Find(Kind::Ship, shipId));
	};
	while (job(unshocked, unshockedShip).itemId.empty())
		unshocked.Step();
	const World::Job &usual = job(unshocked, unshockedShip);
	REQUIRE(usual.itemId == kGood);
	REQUIRE(usual.sourceId == kPhestos);
	REQUIRE(usual.destinationId == kBriseis);

	// Each shock made alike in a world fast-forwarded and one stepped; the first lot fast-forwarded
	// until it sells, the stepped world stepped as far, and the two the same to the byte.
	const auto firstLot = [&](const auto &shock, std::string_view venueId, std::string_view itemId)
	{
		Hosted forwarded{MANIFEST_MOD_DIRECTORY, overlays};
		Hosted stepped{MANIFEST_MOD_DIRECTORY, overlays};
		std::string shipId;
		for (Hosted *hosted : {&forwarded, &stepped})
		{
			shock(*hosted);
			shipId = Trader(*hosted);
		}
		REQUIRE(forwarded.world.Save() == stepped.world.Save());
		const std::uint64_t before = BrokerTotes(forwarded, venueId, itemId);
		const std::uint64_t end = forwarded.world.Clock().Step() + std::uint64_t{60} * 60 * 24;
		World::Job lot;
		while (forwarded.world.Clock().Step() < end &&
		       (lot.totes == 0 || job(forwarded, shipId).totes > 0))
		{
			forwarded.world.FastForward(end);
			(void)forwarded.world.Events().Take();
			if (job(forwarded, shipId).totes > 0)
				lot = job(forwarded, shipId);
		}
		REQUIRE(lot.totes > 0);
		REQUIRE(job(forwarded, shipId).totes == 0);
		while (stepped.world.Clock().Step() < forwarded.world.Clock().Step())
		{
			stepped.world.Step();
			(void)stepped.world.Events().Take();
		}
		CHECK(forwarded.world.Save() == stepped.world.Save());
		return std::tuple{lot, before, BrokerTotes(forwarded, venueId, itemId)};
	};

	SUBCASE(
	    "Briseis's furs bought out, Ada carries Phestos's furs to Briseis instead, for more than "
	    "copper")
	{
		const auto [lot, before, after] = firstLot(
		    [&](Hosted &hosted) { Hoard(hosted, content, kBriseis, "ItemFurs"); }, kBriseis,
		    "ItemFurs");
		CHECK(before == 0);
		CHECK(lot.itemId == "ItemFurs");
		CHECK(lot.sourceId == kPhestos);
		CHECK(lot.destinationId == kBriseis);
		CHECK(lot.estimate > usual.estimate);
		CHECK(after == lot.totes);
	}
	SUBCASE("Briseis's copper at five times its target, Ada buys it there and carries it away")
	{
		const std::uint64_t target = 13;
		const auto [lot, before, after] = firstLot(
		    [&](Hosted &hosted) { Glut(hosted, content, kBriseis, kGood, 5 * target); }, kBriseis,
		    kGood);
		CHECK(before > 5 * target);
		CHECK(lot.itemId == kGood);
		CHECK(lot.sourceId == kBriseis);
		CHECK(lot.destinationId != kBriseis);
		CHECK(after == before - lot.totes);
	}
}


TEST_CASE("A standing policy flies the medium freighter on a trade, at its drive's sustained 0.3 g")
{
	Hosted hosted{MANIFEST_MOD_DIRECTORY, {MANIFEST_FIXTURE_OVERLAY, MANIFEST_FREIGHTER_OVERLAY}};
	REQUIRE(
	    hosted.Run(
	        kHost, Company::kProvision, Company::kVersion,
	        Company::Provision{"Ada", "Ada", "Ada Co", "Kestrel"}) == Result::Succeeded);
	entt::registry &registry = hosted.world.Registry();
	const entt::entity ship = hosted.Ship();
	REQUIRE(registry.get<const World::Ship>(ship).hullId == "HullFreighterMedium");

	// Fixture bootstrap: every venue's fees for a destroyer pad a skiff's, as their operators may post
	// them, since no trade of the fixture's small markets pays a freighter's 18,000 a docking.
	for (const auto [entity, fees] : registry.view<World::Fees>().each())
		for (World::ClassFees &each : fees.classes)
			if (each.padClass == "destroyer")
			{
				each.docking = 100;
				each.berthPerHour = 20;
			}

	// Its trade chosen, bought and flown at once: a journey at 1 g, past the hauler's 0.3 g, was
	// refused at every retry.
	REQUIRE(
	    hosted.Run(
	        kAda, Manifest::Policy::kSet, Manifest::Policy::kVersion,
	        Manifest::Policy::Set{"Ship1", true, 0, 0}) == Result::Succeeded);
	const World::Job &job = registry.get<const World::Job>(ship);
	REQUIRE(job.phase == World::Phase::ToDestination);
	REQUIRE(job.totes > 0);
	const World::Job lot = job;
	const std::optional<Jettison::Transit::MotionProfile> flown =
	    registry.get<const Manifest::Space::CruiseDrive>(ship).profile;
	REQUIRE(flown);
	CHECK(flown->sustainedAcceleration == doctest::Approx(2.941995));

	// Flown there and sold, its lot gone from the hold.
	const std::uint64_t end = hosted.world.Clock().Step() + std::uint64_t{60} * 60 * 24 * 30;
	while (hosted.world.Clock().Step() < end && job.totes > 0)
	{
		hosted.world.FastForward(end);
		(void)hosted.world.Events().Take();
	}
	CHECK(hosted.Ship1().journey->leg == Leg::Arrived);
	CHECK(hosted.Ship1().dockedAt == lot.destinationId);
	CHECK(job.totes == 0);
	CHECK(Aboard(hosted.Ship1(), lot.itemId) == 0);
	MESSAGE(
	    "The freighter's trade: " << lot.totes << " totes of " << lot.itemId << " from " << lot.sourceId
	                              << " to " << lot.destinationId << " at " << lot.thrustBps
	                              << " basis points, estimated at " << lot.estimate);
}


TEST_CASE("A standing policy flies the pulse carrier between the yards, passing over the highports")
{
	Hosted hosted{MANIFEST_MOD_DIRECTORY, {MANIFEST_FIXTURE_OVERLAY, MANIFEST_CARRIER_OVERLAY}};
	entt::registry &registry = hosted.world.Registry();
	const Manifest::Content::ContentSet &content = hosted.services.fleet.Content();
	const Actor bo{ActorKind::Principal, "Bo"};

	// Fixture bootstrap: Bo, funded for it, bids at Briseis's yards for a carrier's hold of rice, which
	// Phestos's yards have in store, and at Briseis's highport for copper, glutted at Phestos's
	// highport, a far better trade for a hull that docks there; Ada, provisioned after, reports both,
	// and is funded for a carrier's lot.
	REQUIRE(
	    hosted.Run(
	        kHost, Company::kProvision, Company::kVersion,
	        Company::Provision{"Bo", "Bo", "Bo Co", "Kestrel"}) == Result::Succeeded);
	const auto fund = [&](const std::string &companyId, std::int64_t credits)
	{
		registry.patch<World::Account>(
		    hosted.services.identities.Find(Kind::CompanyAccount, companyId),
		    [&](World::Account &account) { account.balance = credits; });
	};
	fund("Company1", 1'000'000'000);
	Glut(hosted, content, kPhestos, kGood, 20'000);
	REQUIRE(
	    hosted.Run(
	        bo, Trade::kPlace, Trade::kVersion,
	        Trade::Place{"VenueHeidabaer", "ItemRice", Side::Buy, 2'000, 3'000'000'000}) ==
	    Result::Succeeded);
	REQUIRE(
	    hosted.Run(
	        bo, Trade::kPlace, Trade::kVersion,
	        Trade::Place{
	            std::string{kBriseis}, std::string{kGood}, Side::Buy, 2'000, 50'000'000'000}) ==
	    Result::Succeeded);
	// Bo's bids rest until filled, past the cruise a carrier takes to reach them.
	for (const auto [entity, order] : registry.view<const World::Order>().each())
		if (order.ownerKind == Kind::Company && order.ownerId == "Company1")
			registry.patch<World::Order>(
			    entity, [](World::Order &each)
			    { each.expiresStep = std::numeric_limits<std::uint64_t>::max(); });
	Trade::Publish(hosted.world, hosted.services.identities, content);
	REQUIRE(
	    hosted.Run(
	        kHost, Company::kProvision, Company::kVersion,
	        Company::Provision{"Ada", "Ada", "Ada Co", "Kestrel"}) == Result::Succeeded);
	const CompanyView ada = hosted.Seen();
	fund(ada.companyId, 50'000'000);
	REQUIRE(ada.ships.size() == 1);
	const std::string shipId = ada.ships[0].shipId;
	const entt::entity ship = hosted.services.identities.Find(Kind::Ship, shipId);
	REQUIRE(registry.get<const World::Ship>(ship).hullId == "HullPulseCarrier");
	CHECK(hosted.Ship1().dockedAt == "VenueVingolf");
	CHECK(hosted.Ship1().fuel == World::Fuel{0.0, 2.5e6});
	CHECK(hosted.Quote(kBriseis, kGood).Bid() == 50'000'000'000);

	// No pad of a highport takes it.
	CHECK(
	    hosted.Run(
	        kAda, Travel::kTravel, Travel::kVersion,
	        Travel::Travel{shipId, std::string{kPhestos}, 1000, 500}) == Result::NoPadFits);

	// Its policy takes the rice to Briseis's yards, held to a thrust its magazine reaches with some to
	// spare: at the most it reaches, some 397 basis points, an override's longer burn is past it.
	const double before = hosted.Ship1().fuel.pellets;
	REQUIRE(
	    hosted.Run(
	        kAda, Manifest::Policy::kSet, Manifest::Policy::kVersion,
	        Manifest::Policy::Set{shipId, true, 0, 0, 350}) == Result::Succeeded);
	const World::Job &job = registry.get<const World::Job>(ship);
	CHECK(job.itemId == "ItemRice");
	CHECK(job.sourceId == "VenueVingolf");
	CHECK(job.destinationId == "VenueHeidabaer");
	REQUIRE(job.phase == World::Phase::ToDestination);
	REQUIRE(job.totes > 0);
	const World::Job lot = job;
	const std::uint64_t departed = hosted.world.Clock().Step();

	// It lights its drive within its radius: the hours that saves are worth more than the fine.
	const World::Journey &journey = registry.get<const World::Journey>(ship);
	CHECK(journey.override);
	CHECK(journey.fine == 2800);

	// Flown there and sold to Bo's bid, its fuel and time shown.
	const double burnt = before - hosted.Ship1().fuel.pellets;
	const std::uint64_t end = departed + std::uint64_t{60} * 86'400 * 120;
	while (hosted.world.Clock().Step() < end && job.totes == lot.totes)
	{
		hosted.world.FastForward(end);
		(void)hosted.world.Events().Take();
	}
	CHECK(hosted.Ship1().dockedAt == "VenueHeidabaer");
	CHECK(job.totes < lot.totes / 10);
	const double days = static_cast<double>(hosted.world.Clock().Step() - departed) *
	                    hosted.world.FixedStep() / 86'400.0;
	MESSAGE(
	    "The pulse carrier, Phestos's yards to Briseis's: "
	    << lot.totes << " totes of rice at " << lot.thrustBps << " basis points, " << days << " days, "
	    << burnt / 100.0 << " pulse units, estimated at " << lot.estimate);
}


// Ada provisioned in the pulse carrier at Phestos's yards, her company funded for a licence and a lot,
// her magazine spent: its ship's ID.
std::string Carrier(Hosted &hosted)
{
	REQUIRE(
	    hosted.Run(
	        kHost, Company::kProvision, Company::kVersion,
	        Company::Provision{"Ada", "Ada", "Ada Co", "Kestrel"}) == Result::Succeeded);
	entt::registry &registry = hosted.world.Registry();
	const CompanyView ada = hosted.Seen();
	registry.patch<World::Account>(
	    hosted.services.identities.Find(Kind::CompanyAccount, ada.companyId),
	    [](World::Account &account) { account.balance = 10'000'000; });
	registry.patch<World::Fuel>(
	    hosted.services.identities.Find(Kind::Ship, ada.ships.at(0).shipId),
	    [](World::Fuel &fuel) { fuel.pellets = 0.0; });
	return ada.ships.at(0).shipId;
}


TEST_CASE(
    "Pulse units are sold only under their venue's polity's licence, by command and by refuelling")
{
	Hosted hosted{MANIFEST_MOD_DIRECTORY, {MANIFEST_FIXTURE_OVERLAY, MANIFEST_CARRIER_OVERLAY}};
	const std::string shipId = Carrier(hosted);
	entt::registry &registry = hosted.world.Registry();
	const Manifest::Content::ContentSet &content = hosted.services.fleet.Content();
	const entt::entity ship = hosted.services.identities.Find(Kind::Ship, shipId);
	const std::string companyId = hosted.Seen().companyId;
	constexpr std::string_view kYards = "VenueVingolf";
	constexpr std::string_view kUnits = "ItemPulseUnits";
	constexpr std::string_view kAuthority = "OrganisationAlbaPortAuthority";
	const std::int64_t ask = hosted.Quote(kYards, kUnits).Ask();
	const Travel::Travel away{shipId, "VenueHeidabaer", 20, 500};
	const auto estimated = [&]
	{
		return Manifest::Policy::EstimateRoute(
		           registry, hosted.services.identities, content, ship, hosted.world.Clock().Now(), {},
		           "VenueHeidabaer", 20, 0.0)
		    .fuelled;
	};

	// Unlicensed: a buy refused, a refuel that buys none, the leg estimated unfuelled, and its policy
	// loading nothing.
	CHECK(hosted.Place(kYards, kUnits, Side::Buy, 10, ask) == Result::NotAuthorised);
	CHECK(hosted.Run(kAda, Travel::kTravel, Travel::kVersion, away) == Result::InsufficientFuel);
	CHECK(hosted.Ship1().fuel.pellets == 0.0);
	CHECK(hosted.Ship1().cargo.empty());
	CHECK_FALSE(estimated());

	// Licensed by the Port Authority, which governs no region, so its fee is paid to no one.
	const std::int64_t before = hosted.Seen().credits;
	REQUIRE(
	    hosted.Run(kAda, Company::kApply, Company::kVersion, Company::Apply{std::string{kAuthority}}) ==
	    Result::Succeeded);
	CHECK(hosted.Seen().credits == before - content.tuning.licence.feeCredits);
	CHECK(hosted.Seen().licences == std::vector<std::string>{std::string{kAuthority}});
	CHECK(
	    hosted.Run(kAda, Company::kApply, Company::kVersion, Company::Apply{std::string{kAuthority}}) ==
	    Result::AlreadyLicensed);
	CHECK(
	    hosted.Run(kAda, Company::kApply, Company::kVersion, Company::Apply{"OrganisationNowhere"}) ==
	    Result::UnknownTarget);
	CHECK(estimated());

	// A buy fills; its units are not the company's to sell back.
	REQUIRE(hosted.Place(kYards, kUnits, Side::Buy, 10, ask) == Result::Succeeded);
	CHECK(HoldingOf(hosted.Seen(), kYards, kUnits).available == 10);
	CHECK(hosted.Place(kYards, kUnits, Side::Sell, 10, ask) == Result::NotAuthorised);

	// Revoked, its buy resting at the yards is cancelled, its escrow returned, and with its magazine
	// spent the carrier is estimated unfuelled again and its policy loads nothing.
	const std::int64_t resting = hosted.Seen().credits;
	REQUIRE(hosted.Place(kYards, kUnits, Side::Buy, 100, 1) == Result::Succeeded);
	REQUIRE(hosted.Seen().orders.size() == 1);
	CHECK(hosted.Seen().credits < resting);
	Company::Revoke(
	    hosted.world, hosted.services.identities, content, companyId, std::string{kAuthority});
	CHECK(hosted.Seen().orders.empty());
	CHECK(hosted.Seen().credits == resting);
	CHECK(hosted.Seen().licences.empty());
	CHECK_FALSE(estimated());
	REQUIRE(
	    hosted.Run(
	        kAda, Manifest::Policy::kSet, Manifest::Policy::kVersion,
	        Manifest::Policy::Set{shipId, true, 0, 0}) == Result::Succeeded);
	CHECK(hosted.Ship1().cargo.empty());
	CHECK(registry.get<const World::Job>(ship).totes == 0);
	REQUIRE(
	    hosted.Run(
	        kAda, Manifest::Policy::kSet, Manifest::Policy::kVersion,
	        Manifest::Policy::Set{shipId, false, 0, 0}) == Result::Succeeded);

	// Licensed again, a journey refuels its magazine by the unit and flies.
	REQUIRE(
	    hosted.Run(kAda, Company::kApply, Company::kVersion, Company::Apply{std::string{kAuthority}}) ==
	    Result::Succeeded);
	CHECK(hosted.Run(kAda, Travel::kTravel, Travel::kVersion, away) == Result::Succeeded);
	CHECK(hosted.Ship1().fuel.pellets > 0.0);
}


TEST_CASE("A player's polity grants a company its licence and revokes it, through a save")
{
	Hosted hosted{MANIFEST_MOD_DIRECTORY};
	hosted.Bootstrap();
	entt::registry &registry = hosted.world.Registry();
	const std::string companyId = hosted.Seen().companyId;
	registry.patch<World::Account>(
	    hosted.services.identities.Find(Kind::CompanyAccount, companyId),
	    [](World::Account &account) { account.balance = 1'000'000; });
	REQUIRE(
	    hosted.Run(
	        kAda, Company::kFound, Company::kVersion,
	        Company::Found{"RegionPhestosHighlands", companyId, "Highlands"}) == Result::Succeeded);
	const std::string polity = registry
	                               .get<const World::Region>(hosted.services.identities.Find(
	                                   Kind::Region, "RegionPhestosHighlands"))
	                               .governorId;

	// Its director grants it, free, and no one else may; an AI polity's licence is applied for.
	const std::int64_t before = hosted.Seen().credits;
	const Actor bea{ActorKind::Principal, "Bea"};
	REQUIRE(
	    hosted.Run(
	        kHost, Company::kProvision, Company::kVersion,
	        Company::Provision{"Bea", "Bea", "Bea Co", "Kestrel"}) == Result::Succeeded);
	CHECK(
	    hosted.Run(
	        bea, Company::kSetLicence, Company::kVersion,
	        Company::SetLicence{polity, companyId, true}) == Result::NotAuthorised);
	REQUIRE(
	    hosted.Run(
	        kAda, Company::kSetLicence, Company::kVersion,
	        Company::SetLicence{polity, companyId, true}) == Result::Succeeded);
	CHECK(hosted.Seen().licences == std::vector<std::string>{polity});
	CHECK(hosted.Seen().credits == before);
	CHECK(
	    hosted.Run(kAda, Company::kApply, Company::kVersion, Company::Apply{polity}) ==
	    Result::NotAuthorised);

	// Saved and loaded, it holds; then revoked.
	Hosted loaded{MANIFEST_MOD_DIRECTORY};
	loaded.Load(hosted.world.Save());
	CHECK(loaded.Seen().licences == std::vector<std::string>{polity});
	REQUIRE(
	    loaded.Run(
	        kAda, Company::kSetLicence, Company::kVersion,
	        Company::SetLicence{polity, companyId, false}) == Result::Succeeded);
	CHECK(loaded.Seen().licences.empty());

	// A save holding a licence of no polity is refused.
	registry.get<World::Licences>(hosted.services.identities.Find(Kind::Company, companyId))
	    .polities = {"OrganisationNowhere"};
	Hosted refused{MANIFEST_MOD_DIRECTORY};
	CHECK_THROWS_WITH_AS(
	    refused.world.Load(hosted.world.Save()), doctest::Contains("no polity"),
	    Jettison::Serialise::FormatError);
}


TEST_CASE(
    "A company claims the freighter, flies it and refuels its deuterium, and claims it once, through a "
    "save")
{
	Hosted hosted{MANIFEST_MOD_DIRECTORY};
	hosted.Bootstrap();
	entt::registry &registry = hosted.world.Registry();
	const std::string companyId = hosted.Seen().companyId;
	const auto fund = [&](Hosted &on, const std::string &id, std::int64_t credits)
	{
		on.world.Registry().patch<World::Account>(
		    on.services.identities.Find(Kind::CompanyAccount, id),
		    [&](World::Account &account) { account.balance = credits; });
	};

	// Short of the price, refused; funded, claimed at Phestos's highport, the price paid to no one.
	CHECK(
	    hosted.Run(kAda, Company::kClaim, Company::kVersion, Company::Claim{"GrantFreighterMedium"}) ==
	    Result::InsufficientFunds);
	fund(hosted, companyId, 1'000'000);
	CHECK(
	    hosted.Run(kAda, Company::kClaim, Company::kVersion, Company::Claim{"GrantNowhere"}) ==
	    Result::UnknownTarget);
	REQUIRE(
	    hosted.Run(kAda, Company::kClaim, Company::kVersion, Company::Claim{"GrantFreighterMedium"}) ==
	    Result::Succeeded);
	const CompanyView claimed = hosted.Seen();
	CHECK(claimed.credits == 600'000);
	CHECK(claimed.claims == std::vector<std::string>{"GrantFreighterMedium"});
	REQUIRE(claimed.ships.size() == 2);
	const ShipView &freighter = claimed.ships[1];
	CHECK(freighter.hullId == "HullFreighterMedium");
	CHECK(freighter.displayName == claimed.displayName + " 2");
	CHECK(freighter.dockedAt == kPhestos);
	CHECK(freighter.fuel == World::Fuel{400'000.0, 100.0});
	CHECK(freighter.lifeSupport.connectedTo == kPhestos);
	CHECK(
	    hosted.Run(kAda, Company::kClaim, Company::kVersion, Company::Claim{"GrantFreighterMedium"}) ==
	    Result::AlreadyClaimed);

	// Saved and loaded, a second claim is still refused.
	Hosted loaded{MANIFEST_MOD_DIRECTORY};
	loaded.Load(hosted.world.Save());
	CHECK(loaded.Seen().claims == std::vector<std::string>{"GrantFreighterMedium"});
	CHECK(
	    loaded.Run(kAda, Company::kClaim, Company::kVersion, Company::Claim{"GrantFreighterMedium"}) ==
	    Result::AlreadyClaimed);

	// Its magazine part spent, it flies to Vale at its 0.3 g, refuelled by the totes of deuterium the
	// magazine needs, which Phestos's highport sells.
	const entt::entity ship = loaded.services.identities.Find(Kind::Ship, freighter.shipId);
	loaded.world.Registry().patch<World::Fuel>(ship, [](World::Fuel &fuel) { fuel.pellets = 4.0; });
	REQUIRE(
	    loaded.Run(
	        kAda, Travel::kTravel, Travel::kVersion,
	        Travel::Travel{freighter.shipId, "VenueThingvellir", World::kFullThrustBps, 300}) ==
	    Result::Succeeded);
	const ShipView flown = loaded.Seen().ships[1];
	CHECK(flown.fuel.pellets > 90.0);
	CHECK(
	    std::ranges::find(flown.opened, "ItemDeuteriumPellets", &World::Opened::itemId) !=
	    flown.opened.end());

	// A save claiming no grant of the scenario is refused.
	registry.get<World::Claims>(hosted.services.identities.Find(Kind::Company, companyId)).grants = {
	    "GrantNowhere"};
	Hosted refused{MANIFEST_MOD_DIRECTORY};
	CHECK_THROWS_WITH_AS(
	    refused.world.Load(hosted.world.Save()), doctest::Contains("no grant of the scenario"),
	    Jettison::Serialise::FormatError);
}


TEST_CASE(
    "The carrier overrides from Phestos's yards to Briseis's, fined for each sphere and harming, its "
    "licence kept")
{
	Hosted hosted{MANIFEST_MOD_DIRECTORY, {MANIFEST_FIXTURE_OVERLAY, MANIFEST_CARRIER_OVERLAY}};
	const std::string shipId = Carrier(hosted);
	entt::registry &registry = hosted.world.Registry();
	const Manifest::Content::ContentSet &content = hosted.services.fleet.Content();
	const World::Identities &identities = hosted.services.identities;
	const entt::entity ship = identities.Find(Kind::Ship, shipId);
	const std::string companyId = hosted.Seen().companyId;
	registry.patch<World::Fuel>(ship, [](World::Fuel &fuel) { fuel.pellets = 2.5e6; });
	registry.patch<World::Account>(
	    identities.Find(Kind::CompanyAccount, companyId),
	    [](World::Account &account) { account.balance = 50'000'000; });
	REQUIRE(
	    hosted.Run(
	        kAda, Company::kApply, Company::kVersion,
	        Company::Apply{"OrganisationAlbaPortAuthority"}) == Result::Succeeded);

	// What every venue and region holds before, and how the regions stand.
	const auto balance = [&](Kind kind, const std::string &id)
	{ return registry.get<const World::Account>(identities.Find(kind, id)).balance; };
	std::map<std::string, std::int64_t> venues;
	std::map<std::string, std::int64_t> treasuries;
	std::map<std::string, World::Region> regions;
	for (const Manifest::Content::VenueDefinition &venue : content.scenarios.at("trading").venues)
		venues[venue.venueId] = balance(Kind::VenueAccount, venue.venueId);
	for (const auto [entity, region, identity] :
	     registry.view<const World::Region, const World::Identity>().each())
	{
		treasuries[identity.id] = balance(Kind::PublicAccount, identity.id);
		regions[identity.id] = region;
	}
	const std::int64_t credits = hosted.Seen().credits;
	constexpr std::int64_t each = 200;
	const std::int64_t docking =
	    Manifest::World::Find(
	        registry.get<const World::Fees>(identities.Find(Kind::Market, "VenueHeidabaer")),
	        Manifest::Content::FeeClass(content, "HullPulseCarrier"))
	        ->docking;

	// A drive with no override record may not; the carrier's lights within its radius.
	REQUIRE(
	    hosted.Run(
	        kAda, Travel::kTravel, Travel::kVersion,
	        Travel::Travel{shipId, "VenueHeidabaer", 20, 500, true}) == Result::Succeeded);
	const ShipView seen = hosted.Ship1();
	REQUIRE(seen.journey);
	CHECK(seen.journey->override);
	const std::int64_t fine = seen.journey->fine;
	REQUIRE(fine > 0);
	CHECK(fine % each == 0);
	const std::int64_t spheres = fine / each;
	CHECK(spheres == 14);
	CHECK(credits - hosted.Seen().credits == docking + fine);
	CHECK(registry.get<const Manifest::Space::CruiseDrive>(ship).departureClearance == 0.0);

	// Each fine reached its station's account or its planet's treasuries, the yards' and each planet's
	// once, the docking fee aside.
	std::int64_t reached = 0;
	for (const auto &[venueId, was] : venues)
	{
		const std::int64_t gained =
		    balance(Kind::VenueAccount, venueId) - was - (venueId == "VenueHeidabaer" ? docking : 0);
		CAPTURE(venueId);
		CHECK(gained % each == 0);
		if (venueId == "VenueVingolf" || venueId == "VenueHeidabaer")
			CHECK(gained == each);
		reached += gained;
	}
	std::map<std::string, std::int64_t> planets;
	for (const auto &[regionId, was] : treasuries)
	{
		const std::int64_t gained = balance(Kind::PublicAccount, regionId) - was;
		planets[regions[regionId].planetId] += gained;
		reached += gained;
	}
	CHECK(planets["PlanetPhestos"] == each);
	CHECK(planets["PlanetBriseis"] == each);
	CHECK(reached == fine);

	// Every region of both planets harmed, and the Port Authority's licence, the yards', kept.
	for (const auto &[regionId, was] : regions)
	{
		CAPTURE(regionId);
		const World::Region &now =
		    registry.get<const World::Region>(identities.Find(Kind::Region, regionId));
		CHECK(now.health == doctest::Approx(std::max(0.0, was.health - 2.5)).epsilon(0.01));
		CHECK(now.happiness == doctest::Approx(std::max(0.0, was.happiness - 5.0)).epsilon(0.01));
	}
	CHECK(hosted.Seen().licences == std::vector<std::string>{"OrganisationAlbaPortAuthority"});
	MESSAGE(
	    "The carrier's override, Phestos's yards to Briseis's: "
	    << spheres << " spheres at " << each << " credits each, " << fine << " in all");
}


TEST_CASE("A planet's sickest region raises what an override is fined there")
{
	Hosted hosted{MANIFEST_MOD_DIRECTORY, {MANIFEST_FIXTURE_OVERLAY, MANIFEST_CARRIER_OVERLAY}};
	const std::string shipId = Carrier(hosted);
	entt::registry &registry = hosted.world.Registry();
	const World::Identities &identities = hosted.services.identities;
	registry.patch<World::Fuel>(
	    identities.Find(Kind::Ship, shipId), [](World::Fuel &fuel) { fuel.pellets = 2.5e6; });
	registry.patch<World::Region>(
	    identities.Find(Kind::Region, "RegionBriseisShoals"),
	    [](World::Region &region) { region.health = 30.0; });
	const auto yards = [&]
	{
		return registry.get<const World::Account>(identities.Find(Kind::VenueAccount, "VenueVingolf"))
		    .balance;
	};
	const std::int64_t before = yards();
	REQUIRE(
	    hosted.Run(
	        kAda, Travel::kTravel, Travel::kVersion,
	        Travel::Travel{shipId, "VenueHeidabaer", 20, 500, true}) == Result::Succeeded);

	// Phestos's seven spheres at 200 credits each, Briseis's seven at twice that.
	REQUIRE(hosted.Ship1().journey);
	CHECK(hosted.Ship1().journey->fine == 7 * 200 + 7 * 400);
	CHECK(yards() - before == 200);
}


TEST_CASE("A drive with no override record may not override")
{
	Hosted hosted{MANIFEST_MOD_DIRECTORY};
	hosted.Bootstrap();
	hosted.world.Registry().get<Manifest::Space::CruiseDrive>(hosted.Ship()).profile =
	    Jettison::Transit::MotionProfile{19.6133f, 7200.0f, 9.80665f};
	CHECK(
	    hosted.Run(
	        kAda, Travel::kTravel, Travel::kVersion,
	        Travel::Travel{"Ship1", std::string{kBriseis}, World::kFullThrustBps, 1000, true}) ==
	    Result::InvalidQuantity);
}


// Prices settling over a long run (D-102): with Ada and Nia trading on their standing policies,
// eight days leave every broker's stock of every good, so its prices, about its target, the
// seeded stock: never below half of it, a tote spared a small target's rounding, nor past twice it.
TEST_CASE("A laden policy's burn is one its tanks fly once refuelled by whole totes")
{
	Hosted hosted{MANIFEST_MOD_DIRECTORY};
	REQUIRE(
	    hosted.Run(
	        kHost, Company::kProvision, Company::kVersion,
	        Company::Provision{"Ada", "Ada", "Ada Co", "Kestrel"}) == Result::Succeeded);
	entt::registry &registry = hosted.world.Registry();
	hosted.credits = Credits(registry);
	hosted.creditBreach.reset();

	// Fixture bootstrap: Phestos and Briseis her only reports, her hold all but full and her tanks low,
	// so whole totes of reaction mass leave them short of full.
	std::erase_if(
	    registry.get<World::Reports>(*registry.view<World::Reports>().begin()).reports,
	    [](const World::Report &report)
	    { return report.venueId != kPhestos && report.venueId != kBriseis; });
	registry.get<World::Cargo>(hosted.Ship())
	    .lots.push_back({std::string{kGood}, hosted.Ship1().hold - 2});
	registry.get<World::Fuel>(hosted.Ship()).reactionMass = 2'140.0;
	REQUIRE(
	    hosted.Run(
	        kAda, Manifest::Policy::kSet, Manifest::Policy::kVersion,
	        Manifest::Policy::Set{"Ship1", true, 0, 0}) == Result::Succeeded);
	const World::Job job = registry.get<World::Job>(hosted.Ship());

	// Once estimated as tanks filled to the brim, it chose a burn the whole totes could not fly and
	// was refused at every retry.
	CHECK(job.phase != World::Phase::Blocked);
	REQUIRE(registry.all_of<World::Journey>(hosted.Ship()));
	CHECK(registry.get<World::Journey>(hosted.Ship()).leg != Leg::Failed);
	CHECK(job.thrustBps > 0);
}


TEST_CASE("The ledger finds a tote lost in a step the households consume in")
{
	Hosted hosted{MANIFEST_MOD_DIRECTORY};
	hosted.Bootstrap();
	const auto turn = static_cast<std::uint64_t>(std::llround(
	    hosted.services.fleet.Content().tuning.economy.intervalSeconds / hosted.world.FixedStep()));
	ForwardTo(hosted, turn * 11 - 1);
	REQUIRE_FALSE(hosted.goodsBreach);

	// A system no sink of the game's: a tote of the first holding with one, taken.
	bool lost = false;
	hosted.world.RegisterSystem(
	    {.name = "test.lose",
	     .phase = Jettison::Ecs::TickPhase::Simulation,
	     .access = Jettison::Ecs::Access::Of<World::Stock>().Writing<World::Stock>(),
	     .after = {std::string{Trade::kObserve}},
	     .run = [&](entt::registry &registry, double)
	     {
		     for (auto [entity, stock] : registry.view<World::Stock>().each())
			     for (World::Holding &holding : stock.holdings)
				     if (!lost && holding.available > 0)
				     {
					     --holding.available;
					     lost = true;
				     }
	     }});
	hosted.Step();
	REQUIRE(lost);
	CHECK(hosted.consumptions == 1);
	CHECK(hosted.goodsBreach);
}


TEST_CASE("The ledger finds a batch's totes lost where its item was held nowhere")
{
	Hosted hosted{MANIFEST_MOD_DIRECTORY};
	hosted.Bootstrap();
	entt::registry &registry = hosted.world.Registry();

	// Fixture bootstrap: copper held nowhere and none of it on order or on the ground, and a batch of
	// it a tenth of a step from done.
	std::vector<entt::entity> orders;
	for (const auto [entity, order] : registry.view<World::Order>().each())
		if (order.itemId == kGood)
			orders.push_back(entity);
	for (const entt::entity entity : orders)
		hosted.services.identities.Destroy(registry, entity);
	for (auto [entity, stock] : registry.view<World::Stock>().each())
		std::erase_if(
		    stock.holdings, [](const World::Holding &holding) { return holding.itemId == kGood; });
	bool finishing = false;
	for (auto [entity, production] : registry.view<World::Production>().each())
	{
		std::erase_if(production.made, [](const World::Hauled &made) { return made.itemId == kGood; });
		for (World::Batch &batch : production.batches)
			if (batch.itemId == kGood)
			{
				batch.progress = batch.duration - hosted.world.FixedStep() * 0.1;
				finishing = true;
			}
	}
	REQUIRE(finishing);
	REQUIRE_FALSE(Totes(registry).contains(std::string{kGood}));
	hosted.credits = Credits(registry);
	hosted.creditBreach.reset();

	// A system no sink of the game's: the batch's copper, taken from the ground as it is made.
	std::uint64_t lost = 0;
	hosted.world.RegisterSystem(
	    {.name = "test.loseFresh",
	     .phase = Jettison::Ecs::TickPhase::Simulation,
	     .access = Jettison::Ecs::Access::Of<World::Production>().Writing<World::Production>(),
	     .after = {std::string{Trade::kObserve}},
	     .run = [&](entt::registry &state, double)
	     {
		     for (auto [entity, production] : state.view<World::Production>().each())
			     std::erase_if(
			         production.made,
			         [&](const World::Hauled &made)
			         {
				         if (made.itemId != kGood)
					         return false;
				         lost += made.ground + made.moving;
				         return true;
			         });
	     }});
	hosted.Step();
	REQUIRE(lost > 0);
	CHECK(hosted.goodsBreach);
}


TEST_CASE("Eight days of two traders keep every broker's stock within half and twice its target")
{
	const std::vector<std::filesystem::path> overlays{
	    MANIFEST_FIXTURE_OVERLAY, MANIFEST_TRADER_OVERLAY};
	Hosted hosted{MANIFEST_MOD_DIRECTORY, overlays};
	(void)Trader(hosted);
	entt::registry &registry = hosted.world.Registry();
	for (const std::string &id : kTraderShips)
		registry.get<Manifest::Space::CruiseDrive>(hosted.services.identities.Find(Kind::Ship, id))
		    .profile.reset();
	std::map<std::string, std::uint64_t> targets;
	for (const auto &[entity, identity, broker, stock] :
	     registry.view<const World::Identity, const World::Broker, const World::Stock>().each())
		for (const World::Holding &holding : stock.holdings)
			targets[identity.id + "/" + holding.itemId] = holding.available + holding.reserved;
	REQUIRE_FALSE(targets.empty());

	// Every tote made and used up over the days accounts for each item's change, and no credit is made
	// or lost, whatever leg of the chain the goods are on (L49).
	std::map<std::string, std::int64_t> expected = Totes(registry);
	const std::int64_t credits = Credits(registry);
	const auto count = [&expected](const std::vector<Jettison::Sim::SimEvent> &events)
	{
		for (const Jettison::Sim::SimEvent &raised : events)
			if (const auto *pMade = raised.event.try_cast<Trade::Produced>())
				expected[pMade->itemId] += static_cast<std::int64_t>(pMade->totes);
			else if (const auto *pUsed = raised.event.try_cast<Trade::Consumed>())
				expected[pUsed->itemId] -= static_cast<std::int64_t>(pUsed->totes);
	};
	(void)hosted.world.Events().Take();
	const std::uint64_t first = hosted.world.Clock().Step();
	const std::uint64_t day = std::uint64_t{60} * 60 * 24;
	for (std::uint64_t days = 1; days <= 8; ++days)
	{
		const std::uint64_t end = first + days * day;
		Manifest::Host::ForwardTo(hosted.world, end, count);
		CHECK(Credits(registry) == credits);
		const std::map<std::string, std::int64_t> totes = Totes(registry);
		for (const auto &[item, total] : expected)
		{
			const auto now = totes.find(item);
			CHECK_MESSAGE((now == totes.end() ? 0 : now->second) == total, item << " day " << days);
		}
		for (const auto &[entity, identity, broker, stock] :
		     registry.view<const World::Identity, const World::Broker, const World::Stock>().each())
			for (const World::Holding &holding : stock.holdings)
			{
				const std::string key = identity.id + "/" + holding.itemId;
				const std::uint64_t held = holding.available + holding.reserved;

				// A good first stocked after the start has no target to hold to.
				if (!targets.contains(key))
					continue;
				CHECK_MESSAGE(2 * (held + 1) >= targets[key], key << " day " << days << ": " << held);
				CHECK_MESSAGE(held <= 2 * targets[key], key << " day " << days << ": " << held);
			}
	}
}


// Jettison's station traffic lanes, measured (2026-11-22): ships flown both ways between two
// neighbouring stations of Phestos's one orbit, two sent in one step as a policy sends them, and two
// leaving one station as two come in, none within a steered hull's clearance of another, between
// steps as well as at them. While this holds, the lanes are not built.
namespace
{
constexpr std::string_view kVale = "VenueThingvellir";

struct Flown
{
	Actor actor;
	std::string shipId;
	entt::entity ship{entt::null};
	std::uint64_t sent{0};
	std::uint64_t cruised{0};
	std::uint64_t came{0};
	std::uint64_t docked{0};
};


Flown Provisioned(Hosted &hosted, const std::string &principal)
{
	REQUIRE(
	    hosted.Run(
	        kHost, Company::kProvision, Company::kVersion,
	        Company::Provision{principal, principal, principal + " Co", "Kestrel"}) ==
	    Result::Succeeded);
	const entt::registry &registry = hosted.world.Registry();
	for (const auto &[entity, identity, ship] :
	     registry.view<const World::Identity, const World::Ship>().each())
		if (registry
		        .get<const World::Company>(
		            hosted.services.identities.Find(Kind::Company, ship.companyId))
		        .principalId == principal)
			return {Actor{ActorKind::Principal, principal}, identity.id, entity};
	FAIL("no ship of " << principal);
	return {};
}


// The travel admitted as the actor's next, to run in the next step.
void Admit(Hosted &hosted, const Flown &flown, std::string_view venueId)
{
	REQUIRE(
	    hosted.services.requests
	        .Submit(
	            hosted.world, flown.actor, Travel::kTravel, Travel::kVersion,
	            Travel::Travel{flown.shipId, std::string{venueId}})
	        .receipt.status == Receipt::Status::Queued);
}


bool Arrived(const Hosted &hosted, const Flown &flown)
{
	const auto *journey = hosted.world.Registry().try_get<const World::Journey>(flown.ship);
	return journey && journey->leg == Leg::Arrived;
}
} // namespace


TEST_CASE("Ships flown both ways between neighbouring stations of one orbit keep clear of each other")
{
	Hosted hosted{MANIFEST_MOD_DIRECTORY};
	const entt::registry &registry = hosted.world.Registry();
	const Jettison::Physics::PhysicsWorld &physics = hosted.services.fleet.Physics();
	std::vector<Flown> ships;
	ships.reserve(6);
	for (const std::string principal : {"Ada", "Bo", "Cy", "Di"})
		ships.push_back(Provisioned(hosted, principal));
	const auto send = [&](std::initializer_list<Flown *> sent, std::string_view venueId)
	{
		for (Flown *flown : sent)
			Admit(hosted, *flown, venueId);
		hosted.Step();
		for (Flown *flown : sent)
		{
			REQUIRE(registry.get<const World::Journey>(flown->ship).leg != Leg::Failed);
			flown->sent = hosted.world.Clock().Step();
			flown->cruised = flown->came = flown->docked = 0;
		}
	};

	// Three hours of steps.
	constexpr std::uint64_t kBound = std::uint64_t{60} * 60 * 60 * 3;

	// Bo and Di first flown to Vale; Highport's pads hold four starters, so Eve and Fay are
	// provisioned once they have gone.
	send({&ships[1], &ships[3]}, kVale);
	for (std::uint64_t step = 0;
	     step < kBound && !(Arrived(hosted, ships[1]) && Arrived(hosted, ships[3])); ++step)
		hosted.world.Step();
	REQUIRE(Arrived(hosted, ships[1]));
	REQUIRE(Arrived(hosted, ships[3]));
	for (const std::string principal : {"Eve", "Fay"})
		ships.push_back(Provisioned(hosted, principal));

	// Ada and Cy to Vale in one step, as Bo and Di leave it for Highport; Eve and Fay from Highport
	// as Bo comes out of its cruise there, leaving as the two come in.
	send({&ships[0], &ships[2]}, kVale);
	send({&ships[1], &ships[3]}, kPhestos);
	const auto radius = [&](entt::entity ship)
	{
		if (const auto *cruising = registry.try_get<const Manifest::Space::Cruising>(ship))
			return physics.ShapeRadius(cruising->body.shape);
		return physics.ShapeRadius(registry.get<const Jettison::Physics::Body>(ship).shape);
	};
	const auto where = [&](const Flown &flown)
	{ return registry.get<const Jettison::Sim::Transform>(flown.ship).position; };
	std::vector<glm::dvec3> was;
	was.reserve(ships.size());
	for (const Flown &flown : ships)
		was.push_back(where(flown));
	double nearest = std::numeric_limits<double>::max();
	std::string nearestPair;
	bool late = false;
	const auto all = [&]
	{ return std::ranges::all_of(ships, [&](const Flown &flown) { return Arrived(hosted, flown); }); };
	for (std::uint64_t step = 0; step < kBound && !all(); ++step)
	{
		hosted.world.Step();
		(void)hosted.world.Events().Take();
		const std::uint64_t now = hosted.world.Clock().Step();
		for (Flown &flown : ships)
		{
			const bool cruising = registry.all_of<Manifest::Space::Cruising>(flown.ship);
			if (cruising && flown.cruised == 0 && flown.sent != 0)
				flown.cruised = now;
			if (!cruising && flown.cruised != 0 && flown.came == 0)
				flown.came = now;
			if (Arrived(hosted, flown) && flown.came != 0 && flown.docked == 0)
				flown.docked = now;
		}

		// Each pair's nearest between the step's ends, as their relative motion is straight over a
		// step, neither clamped to a pad.
		std::vector<glm::dvec3> is;
		is.reserve(ships.size());
		for (const Flown &flown : ships)
			is.push_back(where(flown));
		for (std::size_t a = 0; a < ships.size(); ++a)
			for (std::size_t b = a + 1; b < ships.size(); ++b)
			{
				if (registry.all_of<Jettison::Physics::OnRails>(ships[a].ship) ||
				    registry.all_of<Jettison::Physics::OnRails>(ships[b].ship))
					continue;
				const glm::dvec3 from = was[a] - was[b];
				const glm::dvec3 along = (is[a] - is[b]) - from;
				const double length = glm::dot(along, along);
				const double share =
				    length > 0.0 ? std::clamp(-glm::dot(from, along) / length, 0.0, 1.0) : 0.0;
				const double gap =
				    glm::length(from + (along * share)) - radius(ships[a].ship) - radius(ships[b].ship);
				if (gap < nearest)
				{
					nearest = gap;
					nearestPair = ships[a].actor.id + " and " + ships[b].actor.id;
				}
			}
		was = std::move(is);
		if (!late && ships[1].came != 0)
		{
			late = true;
			send({&ships[4], &ships[5]}, kVale);
			was[4] = where(ships[4]);
			was[5] = where(ships[5]);
		}
	}
	REQUIRE(all());
	const double second = hosted.world.FixedStep();
	for (const Flown &flown : ships)
		MESSAGE(
		    flown.actor.id << ": out " << static_cast<double>(flown.cruised - flown.sent) * second
		                   << " s, cruise " << static_cast<double>(flown.came - flown.cruised) * second
		                   << " s, in " << static_cast<double>(flown.docked - flown.came) * second
		                   << " s");
	MESSAGE("nearest hulls " << nearest << " m, " << nearestPair);
	CHECK(nearest >= registry.get<const Jettison::Ai::Steered>(ships[0].ship).clearance);
}


namespace
{
constexpr std::string_view kGlaukos = "VenueJorvik";
constexpr std::string_view kCassiopea = "VenueDyflinn";
constexpr std::string_view kTin = "ItemTin";
constexpr std::string_view kAlloy = "ItemBronze";
constexpr std::string_view kBronze = "ProjectBronzeMetallurgy";
const std::string kProject = World::ProjectId("RegionGlaukosEast", kBronze);

// Beyond a starter's credits: the project's ten totes bought, and the two bonds held as they are.
constexpr std::int64_t kFunds = 300'000;

// A cruise across the Cales system on the power law is minutes; this bounds one at a day.
constexpr std::uint64_t kCrossing = std::uint64_t{60} * 60 * 60 * 24;


// The governance scenario as the host starts it, with no overlay: Ada provisioned at Jorvik,
// her cruise the drive's power law, as the trading fixture's bootstrap, and her company funded for the
// project's goods and bonds, beyond a starter's credits. The ledger of credits starts after it.
void Governing(Hosted &hosted)
{
	REQUIRE(
	    hosted.Run(
	        kHost, Company::kProvision, Company::kVersion,
	        Company::Provision{"Ada", "Ada", "Ada Co", "Kestrel"}) == Result::Succeeded);
	entt::registry &registry = hosted.world.Registry();
	registry.get<Manifest::Space::CruiseDrive>(hosted.Ship()).profile.reset();
	registry
	    .get<World::Account>(hosted.services.identities.Find(
	        Kind::CompanyAccount, registry.get<const World::Ship>(hosted.Ship()).companyId))
	    .balance = kFunds;
	hosted.credits = Credits(registry);
	hosted.creditBreach.reset();
}


// The project's tender of the item, as Ada's snapshot posts it, watching Glaukos.
Manifest::Query::TenderView Tendered(const Hosted &hosted, std::string_view itemId)
{
	for (const Manifest::Query::TenderView &view :
	     Manifest::Query::Observe(hosted.world, hosted.services.identities, kAda, kGlaukos).tenders)
		if (view.tender.projectId == kBronze && view.tender.itemId == itemId)
			return view;
	FAIL("no tender of " << itemId);
	return {};
}


// The limit of a buy that reaches the totes down the asks of Ada's report.
std::int64_t Reach(
    const Hosted &hosted, std::string_view venueId, std::string_view itemId, std::uint64_t totes)
{
	std::uint64_t reach = 0;
	std::int64_t limit = 0;
	for (const World::Level &level : hosted.Quote(venueId, itemId).asks)
		if (reach < totes)
		{
			reach += level.totes;
			limit = level.price;
		}
	REQUIRE(reach >= totes);
	return limit;
}


Result Send(Hosted &hosted, std::string_view venueId)
{
	return hosted.Run(
	    kAda, Travel::kTravel, Travel::kVersion, Travel::Travel{"Ship1", std::string{venueId}});
}


// Fast-forwarded until the ship's journey has ended, docked at the venue.
void Fly(Hosted &hosted, std::string_view venueId)
{
	const std::uint64_t end = hosted.world.Clock().Step() + kCrossing;
	while (!hosted.Ship1().journey->Ended() && hosted.world.Clock().Step() < end)
	{
		hosted.world.FastForward(end);
		(void)hosted.world.Events().Take();
	}
	REQUIRE(hosted.Ship1().journey->leg == Leg::Arrived);
	REQUIRE(hosted.Ship1().dockedAt == venueId);
}


// At Glaukos: the AI's two tenders for the project's inputs bid at their budgets, the copper bought and
// loaded, and the ship sent to Cassiopea, run until its cruise begins.
void ToCassiopea(Hosted &hosted)
{
	// As the world started, Glaukos East's AI tendered what its project needs, at Glaukos.
	for (const std::string_view item : {kGood, kTin})
	{
		const World::Tender tender = Tendered(hosted, item).tender;
		CHECK(tender.state == World::TenderState::Open);
		CHECK(tender.regionId == "RegionGlaukosEast");
		CHECK(tender.venueId == kGlaukos);
		CHECK(tender.totes == (item == kGood ? 9 : 1));
		CHECK(tender.budget > 0);
		REQUIRE(
		    hosted.Run(
		        kAda, Manifest::Procurement::kBid, Manifest::Procurement::kVersion,
		        Manifest::Procurement::Bid{
		            Tendered(hosted, item).tenderId, hosted.Seen().companyId, tender.budget, 0}) ==
		    Result::Succeeded);
	}

	REQUIRE(
	    hosted.Place(kGlaukos, kGood, Side::Buy, 9, Reach(hosted, kGlaukos, kGood, 9)) ==
	    Result::Succeeded);
	CHECK(HoldingOf(hosted.Seen(), kGlaukos, kGood).available == 9);
	REQUIRE(hosted.Move(Company::kLoad, kGlaukos, kGood, 9) == Result::Succeeded);
	CHECK(Aboard(hosted.Ship1(), kGood) == 9);

	REQUIRE(Send(hosted, kCassiopea) == Result::Succeeded);
	for (std::uint64_t step = 0; step < kJourneySteps && hosted.Ship1().journey->leg != Leg::Cruising;
	     ++step)
		hosted.Step();
	REQUIRE(hosted.Ship1().journey->leg == Leg::Cruising);
}


// The recipe just unlocked in Glaukos East and worked (L50): nothing made of the copper and tin at its
// station until then, nor till they have come down; then one batch, ten totes of nine of copper and one
// of tin; and no other, for want of tin. The steps it starts and ends in are the ledger's to check.
void Bronze(Hosted &hosted)
{
	const entt::registry &registry = hosted.world.Registry();
	const auto minute = static_cast<std::uint64_t>(std::llround(60.0 / hosted.world.FixedStep()));
	const std::uint64_t hour = 60 * minute;
	const std::pair<std::string, std::string> row{kGlaukos, kAlloy};
	const auto worked = [&] { return Underway(registry).contains(row); };
	const auto bronze = [&] { return Totes(registry)[std::string{kAlloy}]; };
	const std::int64_t seeded = bronze();
	CHECK(seeded == 30);
	CHECK_FALSE(worked());

	// What a round brings down lands on an hour's last step, and the next step starts the batch.
	std::uint64_t rounds = 0;
	for (; !worked() && rounds < 4; ++rounds)
	{
		ForwardTo(hosted, (hosted.world.Clock().Step() / hour + 1) * hour);
		CHECK_FALSE(worked());
		hosted.Step();
	}
	CHECK(rounds >= 2);
	REQUIRE(worked());
	const World::Batch batch = Underway(registry).at(row);
	CHECK(batch.totes == 10);
	CHECK(batch.wages > 0);

	// Within twice its time at the full rate, an hour at a time, then a minute, then a step.
	const auto left = [&]
	{
		const World::Batch held = Underway(registry).at(row);
		return held.duration - held.progress;
	};
	const std::uint64_t end =
	    hosted.world.Clock().Step() +
	    static_cast<std::uint64_t>(std::ceil(2.0 * batch.duration / hosted.world.FixedStep()));
	while (worked() && hosted.world.Clock().Step() < end)
		if (const double seconds = left(); seconds > 2.0 * 3'600.0)
			ForwardTo(hosted, hosted.world.Clock().Step() + hour);
		else if (seconds > 2.0 * 60.0)
			ForwardTo(hosted, hosted.world.Clock().Step() + minute);
		else
			hosted.Step();
	CHECK_FALSE(worked());
	CHECK(bronze() == seeded + 10);
	ForwardTo(hosted, hosted.world.Clock().Step() + 24 * hour);
	CHECK_FALSE(worked());
	CHECK(bronze() == seeded + 10);
	CHECK(Credits(registry) + hosted.sunk == hosted.credits);
}


// Docked at Cassiopea, the tin bought and loaded and flown to Glaukos; the two awards Ada's at the bid
// close, the copper and the tin delivered, the project worked and the recipe unlocked.
void FromCassiopea(Hosted &hosted)
{
	Fly(hosted, kCassiopea);
	REQUIRE(
	    hosted.Place(kCassiopea, kTin, Side::Buy, 2, Reach(hosted, kCassiopea, kTin, 2)) ==
	    Result::Succeeded);
	REQUIRE(hosted.Move(Company::kLoad, kCassiopea, kTin, 2) == Result::Succeeded);

	// Delivered before the bid close, refused: the tender is not yet a contract.
	CHECK(
	    hosted.Run(
	        kAda, Manifest::Procurement::kDeliver, Manifest::Procurement::kVersion,
	        Manifest::Procurement::Deliver{Tendered(hosted, kTin).tenderId, "Ship1"}) ==
	    Result::Closed);
	REQUIRE(Send(hosted, kGlaukos) == Result::Succeeded);
	Fly(hosted, kGlaukos);

	ForwardTo(hosted, Tendered(hosted, kGood).tender.bidClose + 1);
	const std::int64_t before = hosted.Seen().credits;
	std::int64_t paid = 0;
	std::int64_t handled = 0;
	for (const std::string_view item : {kGood, kTin})
	{
		const Manifest::Query::TenderView awarded = Tendered(hosted, item);
		REQUIRE(awarded.tender.state == World::TenderState::Awarded);
		CHECK(awarded.tender.companyId == hosted.Seen().companyId);
		CHECK(awarded.tender.price == awarded.tender.budget);
		REQUIRE(
		    hosted.Run(
		        kAda, Manifest::Procurement::kDeliver, Manifest::Procurement::kVersion,
		        Manifest::Procurement::Deliver{awarded.tenderId, "Ship1"}) == Result::Succeeded);
		const World::Tender fulfilled = Tendered(hosted, item).tender;
		CHECK(fulfilled.state == World::TenderState::Fulfilled);
		CHECK(fulfilled.delivered == fulfilled.totes);
		paid += fulfilled.price;
		const Manifest::Content::ContentSet &content = hosted.services.fleet.Content();
		handled += World::ChargeOf(
		    World::BaseWorth(content, item, fulfilled.totes), content.tuning.haulage.handlingBps);
	}

	// Paid each total less the warehouse's handling of it (L49), the bonds returned, and the hold
	// empty but for a tote of tin of her own.
	CHECK(
	    hosted.Seen().credits == before + paid - handled + Tendered(hosted, kGood).tender.bond +
	                                 Tendered(hosted, kTin).tender.bond);
	CHECK(hosted.Ship1().cargo == std::vector<World::Lot>{{std::string{kTin}, 1}});

	// That tote she sells to the broker, for the bronze to come of (L50).
	REQUIRE(hosted.Move(Company::kUnload, kGlaukos, kTin, 1) == Result::Succeeded);
	REQUIRE(
	    hosted.Place(kGlaukos, kTin, Side::Sell, 1, hosted.Quote(kGlaukos, kTin).Bid()) ==
	    Result::Succeeded);
	CHECK(HoldingOf(hosted.Seen(), kGlaukos, kTin).available == 0);

	// Within two of the shuttles' rounds the inputs are down, consumed and the work begun (L128); its
	// last step unlocks the recipe in Glaukos East.
	ForwardTo(
	    hosted, hosted.world.Clock().Step() +
	                Manifest::Procurement::Steps(1, hosted.world.FixedStep()) / 12 + 1);
	const entt::registry &registry = hosted.world.Registry();
	const entt::entity project = hosted.services.identities.Find(Kind::Project, kProject);
	const entt::entity region = hosted.services.identities.Find(Kind::Region, "RegionGlaukosEast");
	CHECK(registry.get<const World::Project>(project).phase == World::ProjectPhase::Working);
	CHECK(registry.get<const World::Stock>(project).holdings.empty());
	CHECK(registry.get<const World::Project>(project).store.empty());
	CHECK(registry.get<const World::Knowledge>(region).recipes.empty());
	const std::uint64_t worked = registry.get<const World::Project>(project).worked;
	ForwardTo(
	    hosted, hosted.world.Clock().Step() +
	                Manifest::Procurement::Steps(7, hosted.world.FixedStep()) - worked);
	CHECK(registry.get<const World::Project>(project).phase == World::ProjectPhase::Done);
	CHECK(
	    registry.get<const World::Knowledge>(region).recipes ==
	    std::vector<std::string>{"RecipeBronze"});
	CHECK(Credits(registry) + hosted.sunk == hosted.credits);
	Bronze(hosted);
	CHECK_FALSE(hosted.creditBreach);
	CHECK_FALSE(hosted.activityBreach);
	CHECK_FALSE(hosted.goodsBreach);
}
} // namespace


// The governance fixture's procurement (W12, D-101): Glaukos East's AI tenders its Bronze project's
// copper and tin, Ada bids for both, buys the copper at Glaukos and the tin at Cassiopea, flies them to
// Glaukos and delivers them, and the project, its inputs held, is worked and its recipe unlocked.
TEST_CASE("The governance fixture's project, tendered, supplied, worked and unlocked, replays alike")
{
	Hosted hosted{MANIFEST_MOD_DIRECTORY, {}, "governance"};
	Governing(hosted);
	const std::vector<std::byte> start = hosted.world.Save();
	const std::uint64_t first = hosted.world.Clock().Step();
	hosted.world.SetRecording(true);
	ToCassiopea(hosted);
	const std::vector<std::byte> inFlight = hosted.world.Save();
	const std::size_t traced = hosted.trace.size();
	FromCassiopea(hosted);

	// Loaded on its way to Cassiopea, it goes on to the same outcomes and world.
	Hosted loaded{MANIFEST_MOD_DIRECTORY, {}, "governance"};
	loaded.Load(inFlight);
	FromCassiopea(loaded);
	CHECK(
	    loaded.trace ==
	    std::vector<Outcome>(
	        hosted.trace.begin() + static_cast<std::ptrdiff_t>(traced), hosted.trace.end()));
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());

	// Replayed from the bootstrap, the recorded commands each in its step and what is between them
	// passed over, it reaches the same world.
	Hosted replayed{MANIFEST_MOD_DIRECTORY, {}, "governance"};
	replayed.Load(start);
	REQUIRE(replayed.world.Clock().Step() == first);
	const std::vector<Jettison::Sim::AppliedCommand> &recorded = hosted.world.Recorded();
	for (std::size_t next = 0; next < recorded.size();)
	{
		const std::uint64_t step = recorded[next].step;
		ForwardTo(replayed, step);
		REQUIRE(replayed.world.Clock().Step() == step);
		for (; next < recorded.size() && recorded[next].step == step; ++next)
			replayed.world.Commands().Push(recorded[next].command);
		replayed.Step();
	}
	ForwardTo(replayed, hosted.world.Clock().Step());
	CHECK(replayed.world.StateHash() == hosted.world.StateHash());
	CHECK_FALSE(replayed.creditBreach);
	CHECK_FALSE(replayed.activityBreach);
	CHECK_FALSE(replayed.goodsBreach);

	CHECK(Credits(replayed.world.Registry()) + replayed.sunk == replayed.credits);

	// The same in every build the gate runs; it moves with what a save holds, the governance
	// scenario's content or the stream.
	CHECK(hosted.world.StateHash() == 0x653a263d8eafd5aaULL);
}


namespace
{
constexpr std::string_view kNorth = "RegionGlaukosNorth";
constexpr std::string_view kGuild = "ProjectSmeltersGuild";

// Bea's good: salt, which Glaukos still offers by then.
constexpr std::string_view kSalt = "ItemSalt";
const Actor kBea{ActorKind::Principal, "Bea"};
const Actor kCara{ActorKind::Principal, "Cara"};


// The phase of the region's project.
World::ProjectPhase PhaseOf(const Hosted &hosted, std::string_view regionId, std::string_view projectId)
{
	const entt::entity project =
	    hosted.services.identities.Find(Kind::Project, World::ProjectId(regionId, projectId));
	REQUIRE(project != entt::null);
	return hosted.world.Registry().get<const World::Project>(project).phase;
}


// Fast-forwarded an hour at a time until the project is done, within the days.
void Until(Hosted &hosted, std::string_view regionId, std::string_view projectId, std::uint32_t days)
{
	const double fixedStep = hosted.world.FixedStep();
	const std::uint64_t end =
	    hosted.world.Clock().Step() + Manifest::Procurement::Steps(days, fixedStep);
	const auto hour = static_cast<std::uint64_t>(std::llround(3'600.0 / fixedStep));
	while (PhaseOf(hosted, regionId, projectId) != World::ProjectPhase::Done &&
	       hosted.world.Clock().Step() < end)
		ForwardTo(hosted, hosted.world.Clock().Step() + hour);
	REQUIRE(PhaseOf(hosted, regionId, projectId) == World::ProjectPhase::Done);
}


// Fixture bootstrap: the principal's company's credits, the ledger moved with them.
void Fund(Hosted &hosted, const std::string &principal, std::int64_t credits)
{
	entt::registry &registry = hosted.world.Registry();
	for (const auto [entity, identity, company] :
	     registry.view<const World::Identity, const World::Company>().each())
		if (company.principalId == principal)
		{
			std::int64_t &balance = registry
			                            .get<World::Account>(hosted.services.identities.Find(
			                                Kind::CompanyAccount, identity.id))
			                            .balance;
			hosted.credits += credits - balance;
			balance = credits;
		}
}


// Ada founds Glaukos North, queues the guild and Bronze behind it, and leaves her region's policy and
// her ship's job to develop it with no client: the guild's copper tendered, won and delivered, and
// smelting taught.
void Found(Hosted &hosted)
{
	const std::string companyId = hosted.Seen().companyId;
	REQUIRE(
	    hosted.Run(
	        kAda, Company::kFound, Company::kVersion,
	        Company::Found{std::string{kNorth}, companyId, "Northern Republic"}) == Result::Succeeded);
	namespace Procurement = Manifest::Procurement;
	for (const std::string_view project : {kGuild, kBronze})
		REQUIRE(
		    hosted.Run(
		        kAda, Procurement::kQueue, Procurement::kVersion,
		        Procurement::Queue{std::string{kNorth}, std::string{project}}) == Result::Succeeded);
	REQUIRE(
	    hosted.Run(
	        kAda, Procurement::kSetDevelopment, Procurement::kVersion,
	        Procurement::SetDevelopment{std::string{kNorth}, true, 150'000}) == Result::Succeeded);
	REQUIRE(
	    hosted.Run(
	        kAda, Manifest::Policy::kSet, Manifest::Policy::kVersion,
	        Manifest::Policy::Set{"Ship1", true, 0, 0, 0, true}) == Result::Succeeded);
	Until(hosted, kNorth, kGuild, 30);
	CHECK(
	    hosted.world.Registry()
	        .get<const World::Knowledge>(
	            hosted.services.identities.Find(Kind::Region, std::string{kNorth}))
	        .skills == std::vector<World::SkillRank>{{"SkillSmelting", 1}});
	CHECK(PhaseOf(hosted, kNorth, kBronze) == World::ProjectPhase::Tendering);
}


// Bea's buy of a tote of salt at the highport, at the limit.
Result BuySalt(Hosted &hosted, std::int64_t limit)
{
	return hosted.Run(
	    kBea, Trade::kPlace, Trade::kVersion,
	    Trade::Place{std::string{kGlaukos}, std::string{kSalt}, Side::Buy, 1, limit});
}


// Bea joins late and founds Glaukos South; Cara finds none open.
void Join(Hosted &hosted)
{
	// Their starting credits are made by provisioning, so the ledger takes them in.
	REQUIRE_FALSE(hosted.creditBreach);
	const std::int64_t before = Credits(hosted.world.Registry());
	for (const char *principal : {"Bea", "Cara"})
		REQUIRE(
		    hosted.Run(
		        kHost, Company::kProvision, Company::kVersion,
		        Company::Provision{principal, principal, principal, "Kestrel"}) == Result::Succeeded);
	hosted.credits += Credits(hosted.world.Registry()) - before;
	hosted.creditBreach.reset();
	Fund(hosted, "Bea", 250'000);
	const auto found = [&](const Actor &actor, std::string_view regionId)
	{
		const std::string companyId =
		    Manifest::Query::Observe(hosted.world, hosted.services.identities, actor)
		        .companies.at(0)
		        .companyId;
		return hosted.Run(
		    actor, Company::kFound, Company::kVersion,
		    Company::Found{std::string{regionId}, companyId, actor.id});
	};
	CHECK(found(kBea, kNorth) == Result::Governed);
	CHECK(found(kBea, "RegionGlaukosSouth") == Result::Succeeded);
	for (const std::string_view region :
	     {kNorth, std::string_view{"RegionGlaukosSouth"}, std::string_view{"RegionGlaukosEast"},
	      std::string_view{"RegionGlaukosWest"}, std::string_view{"RegionCassiopeaLowlands"}})
		CHECK(found(kCara, region) == Result::Governed);
	const Manifest::Query::Snapshot caras =
	    Manifest::Query::Observe(hosted.world, hosted.services.identities, kCara);
	CHECK(
	    std::ranges::none_of(
	        caras.regions,
	        [](const Manifest::Query::RegionView &region) { return region.governorId.empty(); }));

	// Bea trades by hand beside the policies (W14): the highport, where her ship is docked, live in her
	// view and Cassiopea her starting report; her own region's treasury hers to see and Ada's not.
	const auto beas = [&]
	{ return Manifest::Query::Observe(hosted.world, hosted.services.identities, kBea); };
	const auto market = [&](std::string_view venueId)
	{
		const Manifest::Query::Snapshot snapshot = beas();
		const auto found = std::ranges::find(
		    snapshot.markets, venueId,
		    [](const MarketView &view) -> const auto & { return view.report.venueId; });
		REQUIRE(found != snapshot.markets.end());
		return *found;
	};
	CHECK(market(kGlaukos).live);
	CHECK(market(kCassiopea).report.source == World::Source::Published);
	CHECK_FALSE(market(kCassiopea).live);
	const Manifest::Query::Snapshot joined = beas();
	REQUIRE(joined.companies.size() == 1);
	const auto treasury = [&](std::string_view regionId)
	{
		const auto region =
		    std::ranges::find(joined.regions, regionId, &Manifest::Query::RegionView::regionId);
		REQUIRE(region != joined.regions.end());
		return region->treasury;
	};
	CHECK(treasury("RegionGlaukosSouth").has_value());
	CHECK_FALSE(treasury(kNorth).has_value());

	// A tote of salt bought at the ask of her live report, hers at the highport.
	std::int64_t ask = 0;
	for (const World::Line &line : market(kGlaukos).report.lines)
		if (line.itemId == kSalt)
			ask = line.Ask();
	REQUIRE(ask > 0);
	REQUIRE(BuySalt(hosted, ask) == Result::Succeeded);
	const CompanyView bea = beas().companies.at(0);
	CHECK(HoldingOf(bea, kGlaukos, kSalt).available == 1);
	CHECK(bea.ships.at(0).cargo.empty());
	CHECK(bea.orders.empty());
	CHECK_FALSE(hosted.creditBreach);
	CHECK_FALSE(hosted.activityBreach);
}


// Passed over a minute at a time until Ada's ship is out on a journey of her job's, then a bid of Bea's
// under the market left resting, so the save is taken with both open.
void Away(Hosted &hosted)
{
	const auto out = [&]
	{
		const std::optional<World::Journey> journey = hosted.Ship1().journey;
		return journey && !journey->Ended();
	};
	const double fixedStep = hosted.world.FixedStep();
	const std::uint64_t end = hosted.world.Clock().Step() + Manifest::Procurement::Steps(10, fixedStep);
	const auto minute = static_cast<std::uint64_t>(std::llround(60.0 / fixedStep));
	while (!out() && hosted.world.Clock().Step() < end)
		ForwardTo(hosted, hosted.world.Clock().Step() + minute);
	REQUIRE(BuySalt(hosted, 1) == Result::Succeeded);
	REQUIRE(out());
	const CompanyView bea =
	    Manifest::Query::Observe(hosted.world, hosted.services.identities, kBea).companies.at(0);
	REQUIRE(bea.orders.size() == 1);
	CHECK(bea.orders[0].order.escrow > 0);
}


// Bronze, tendered, supplied and worked with no client; Glaukos East's own Bronze its AI's.
void Develop(Hosted &hosted)
{
	Until(hosted, kNorth, kBronze, 60);
	const entt::registry &registry = hosted.world.Registry();
	CHECK(
	    registry
	        .get<const World::Knowledge>(
	            hosted.services.identities.Find(Kind::Region, std::string{kNorth}))
	        .recipes == std::vector<std::string>{"RecipeBronze"});

	// Glaukos East's AI works its own Bronze, and Glaukos West, which queued nothing, knows nothing
	// more.
	Until(hosted, "RegionGlaukosEast", kBronze, 60);
	CHECK(
	    registry.get<const World::Knowledge>(
	        hosted.services.identities.Find(Kind::Region, "RegionGlaukosWest")) == World::Knowledge{});

	// Ada's view of her region: its treasury, both projects done in their order, and her policy.
	const Manifest::Query::Snapshot adas =
	    Manifest::Query::Observe(hosted.world, hosted.services.identities, kAda);
	const auto north = std::ranges::find(adas.regions, kNorth, &Manifest::Query::RegionView::regionId);
	REQUIRE(north != adas.regions.end());
	CHECK(north->governorName == "Northern Republic");
	CHECK(north->treasury.has_value());
	REQUIRE(north->queue.size() == 2);
	CHECK(north->queue[0].project.projectId == kGuild);
	CHECK(north->queue[1].project.projectId == kBronze);
	CHECK(north->development == World::Development{true, 150'000, World::DevelopmentWait::None});
	const auto south =
	    std::ranges::find(adas.regions, "RegionGlaukosSouth", &Manifest::Query::RegionView::regionId);
	REQUIRE(south != adas.regions.end());
	CHECK(south->playerGoverned);
	CHECK_FALSE(south->treasury.has_value());
	CHECK(Credits(registry) + hosted.sunk == hosted.credits);
	CHECK_FALSE(hosted.creditBreach);
	CHECK_FALSE(hosted.activityBreach);
	CHECK_FALSE(hosted.goodsBreach);

	// Bea's resting bid expired within its day, its escrow back, and her salt is where she bought it.
	const CompanyView bea =
	    Manifest::Query::Observe(hosted.world, hosted.services.identities, kBea).companies.at(0);
	CHECK(bea.orders.empty());
	CHECK(HoldingOf(bea, kGlaukos, kSalt).available == 1);
}
} // namespace


// The development fixture (W13, D-110): Ada founds a homeworld in the governance scenario and her
// standing policies develop it with no client, a late joiner founds the last free region and a third
// finds none, while the AI neighbours run their own. Closing Stage 4 (W14), the joiner trades by hand
// in her own view of the markets beside them. Served through its journal (R08), it is stopped once all
// have joined, started again on a world hosted from the pack, and crashes part-way through
// development; recovered, it goes on to the world that ran uninterrupted.
TEST_CASE(
    "The development fixture's homeworld, developed with no client through a stop and a crash, "
    "replays alike")
{
	namespace Host = Manifest::Host;
	const Jettison::Test::Scratch scratch{"fixture-development"};
	Hosted hosted{MANIFEST_MOD_DIRECTORY, {}, "governance"};
	const double fixedStep = hosted.world.FixedStep();
	const auto hour = static_cast<std::uint64_t>(std::llround(3'600.0 / fixedStep));

	// A flush an hour and a snapshot every twelve, so a crash days in falls after a few of each.
	const Host::Cadence cadence{hour, 12 * hour};
	const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Directory() / "world");
	auto pJournal =
	    std::make_unique<Host::Journal>(directory, Host::RunningIdentity(*hosted.session), cadence);
	hosted.pJournal = pJournal.get();
	Governing(hosted);
	const std::vector<std::byte> start = hosted.world.Save();
	const std::uint64_t first = hosted.world.Clock().Step();
	hosted.world.SetRecording(true);
	Found(hosted);
	const std::uint64_t joined = hosted.world.Clock().Step();
	Join(hosted);
	Away(hosted);

	// The funds the fixture gives outside any request are in the snapshot the stop writes.
	pJournal->Stop(hosted.world);
	const std::uint64_t stopped = hosted.world.Clock().Step();
	const std::uint64_t stoppedHash = hosted.world.StateHash();
	const std::uint64_t stoppedBatch = pJournal->Head();
	hosted.pJournal = nullptr;
	pJournal.reset();
	Develop(hosted);
	const auto observed = [](const Hosted &of, const Actor &actor)
	{ return Manifest::Query::Observe(of.world, of.services.identities, actor); };

	// Started again on a world hosted from the pack, whose content is the directory's, it takes up
	// where it stopped, Bea's bid resting, then crashes half an hour after a flush, about half-way
	// through development.
	const auto identity = [](const std::string &content)
	{ return Manifest::Host::Validate({content, {}, "governance"}).identity.manifest; };
	CHECK(identity(MANIFEST_MOD_PACK) == identity(MANIFEST_MOD_DIRECTORY));
	const std::uint64_t crash =
	    stopped + (hosted.world.Clock().Step() - stopped) / 2 / hour * hour + hour / 2;
	{
		Hosted served{MANIFEST_MOD_PACK, {}, "governance"};
		Host::Journal journal{directory, Host::RunningIdentity(*served.session), cadence};
		journal.Recover(served.world);
		REQUIRE(served.world.Clock().Step() == stopped);
		CHECK(served.world.StateHash() == stoppedHash);
		served.pJournal = &journal;
		while (served.world.Clock().Step() < crash)
			ForwardTo(served, std::min(served.world.Clock().Step() + hour / 4, crash));
	}

	// The two snapshots it keeps are its own, the stop's pruned.
	std::size_t snapshots = 0;
	for (const std::filesystem::directory_entry &entry :
	     std::filesystem::directory_iterator{scratch.Directory() / "world" / "snapshots"})
	{
		CHECK(std::stoull(entry.path().filename().string()) > stoppedBatch);
		++snapshots;
	}
	CHECK(snapshots == 2);

	// Recovered, it has lost the half hour since its last flush and nothing before, and goes on, with
	// no client, to the same world and views.
	Hosted recovered{MANIFEST_MOD_PACK, {}, "governance"};
	Host::Journal journal{directory, Host::RunningIdentity(*recovered.session), cadence};
	journal.Recover(recovered.world);
	CHECK(recovered.world.Clock().Step() == crash - hour / 2);
	recovered.pJournal = &journal;
	ForwardTo(recovered, hosted.world.Clock().Step());
	CHECK(recovered.world.StateHash() == hosted.world.StateHash());
	for (const Actor &actor : {kAda, kBea, kHost})
		CHECK(observed(recovered, actor) == observed(hosted, actor));

	// Replayed from the bootstrap, Bea funded as she was, it reaches the same world.
	Hosted replayed{MANIFEST_MOD_DIRECTORY, {}, "governance"};
	replayed.Load(start);
	REQUIRE(replayed.world.Clock().Step() == first);
	const std::vector<Jettison::Sim::AppliedCommand> &recorded = hosted.world.Recorded();
	bool funded = false;
	for (std::size_t next = 0; next < recorded.size();)
	{
		const std::uint64_t step = recorded[next].step;
		ForwardTo(replayed, step);
		if (!funded && step > joined + 2)
		{
			Fund(replayed, "Bea", 250'000);
			funded = true;
		}
		for (; next < recorded.size() && recorded[next].step == step; ++next)
			replayed.world.Commands().Push(recorded[next].command);
		replayed.Step();
	}
	ForwardTo(replayed, hosted.world.Clock().Step());
	CHECK(replayed.world.StateHash() == hosted.world.StateHash());

	// The same in every build the gate runs; it moves with what a save holds, the governance
	// scenario's content or the stream.
	CHECK(hosted.world.StateHash() == 0x4c9111192af06735ULL);
}


// L79's climb (docs/economy.md#ranks): Glaukos East, at the first rank of each of its six developments,
// served by two of the world's own traders and no player, climbs to the last. The climb scenario makes
// the ranks' goods at Jorvik, where the region buys its upkeep, so the traders buy what each tender
// calls for there and deliver it; in the stargates world they haul them from the stations that make
// them.
TEST_CASE(
    "A region the world's own traders serve climbs from its first rank to its last with no player")
{
	constexpr std::string_view kEast = "RegionGlaukosEast";
	constexpr int kLastRank = 5;
	constexpr std::uint64_t kMostDays = 120;
	constexpr std::uint64_t kLongDays = 150;
	constexpr double kKeptShare = 0.9;
	constexpr int kQuarterBps = 2'500;
	Hosted hosted{MANIFEST_MOD_DIRECTORY, {MANIFEST_CLIMB_OVERLAY}, "climb"};

	// Fixture bootstrap: the traders' capital in a world under way, enough for a rank's largest lot and
	// under the three times a region's price at which one buys it.
	for (const char *principal : {"Nia", "Ola"})
		Fund(hosted, principal, 150'000);
	const entt::registry &registry = hosted.world.Registry();
	const auto &knowledge = registry.get<const World::Knowledge>(
	    hosted.services.identities.Find(Kind::Region, std::string{kEast}));
	REQUIRE(knowledge.skills.size() == 6);
	const auto climbed = [&]
	{
		return std::ranges::all_of(
		    knowledge.skills, [](const World::SkillRank &skill) { return skill.rank == kLastRank; });
	};
	const std::uint64_t day = Manifest::Procurement::Steps(1, hosted.world.FixedStep());
	const std::uint64_t first = hosted.world.Clock().Step();
	const auto &region = registry.get<const World::Region>(
	    hosted.services.identities.Find(Kind::Region, std::string{kEast}));
	std::set<std::string> suppliers;
	std::uint64_t days = 0;
	int mostTaxBps = 0;
	while (!climbed() && days < kMostDays)
	{
		ForwardTo(hosted, first + ++days * day);
		mostTaxBps = std::max(mostTaxBps, region.wageTaxBps);
		for (const auto [entity, tender] : registry.view<const World::Tender>().each())
			if (tender.regionId == kEast && !tender.projectId.empty() &&
			    tender.state == World::TenderState::Fulfilled)
				suppliers.insert(tender.companyId);
	}
	CHECK(climbed());

	// Paid for from its treasury, its governor never raising the wage tax to a quarter of the wages
	// (L89).
	CHECK(mostTaxBps < kQuarterBps);

	// Its treasury kept at its governor's reserve after the climb, to day 150: the basic income paid
	// only from what it holds over that (L91), where once it ran the treasury down to a seventh of it.
	const auto &treasury = registry.get<const World::Account>(
	    hosted.services.identities.Find(Kind::PublicAccount, std::string{kEast}));
	const double reserve =
	    region.population * hosted.services.fleet.Content().tuning.economy.wageTax.reservePerPerson;
	auto leastTreasury = static_cast<double>(treasury.balance);
	while (days < kLongDays)
	{
		ForwardTo(hosted, first + ++days * day);
		leastTreasury = std::min(leastTreasury, static_cast<double>(treasury.balance));
	}
	CHECK(leastTreasury > kKeptShare * reserve);

	// One rank at a time, each worked its two days after its goods are in: 24 ranks, more than 48 days.
	CHECK(days > 48);

	// Kept up all the way, its upkeep bought at Jorvik.
	for (const World::SkillRank &skill : knowledge.skills)
		CHECK(skill.kept >= hosted.services.fleet.Content().tuning.ranks.climbKept);

	// Still the AI's: no trader bought it.
	CHECK(
	    registry
	        .get<const World::Region>(hosted.services.identities.Find(Kind::Region, std::string{kEast}))
	        .governorId == "OrganisationGlaukosEastCouncil");

	// Every contract went to the world's own traders.
	REQUIRE_FALSE(suppliers.empty());
	const auto npc = [&](const std::string &companyId)
	{
		const World::Identities &identities = hosted.services.identities;
		const auto &company =
		    registry.get<const World::Company>(identities.Find(Kind::Company, companyId));
		return registry
		    .get<const World::Principal>(identities.Find(Kind::Principal, company.principalId))
		    .npc;
	};
	CHECK(std::ranges::all_of(suppliers, npc));
}


// L31a's shortfall (docs/economy.md#power): Glaukos East, with one coal plant, takes in more people
// than it can serve. They are served first and its industry slows; its governor tenders another plant,
// which the world's own traders supply, and once that is built every one has power again.
TEST_CASE("A region that outgrows its power tenders a plant and recovers with no player")
{
	constexpr std::string_view kEast = "RegionGlaukosEast";
	constexpr double kGrowth = 2.0;
	constexpr std::uint64_t kMostDays = 40;
	Hosted hosted{MANIFEST_MOD_DIRECTORY, {MANIFEST_POWER_OVERLAY}, "power"};
	for (const char *principal : {"Nia", "Ola"})
		Fund(hosted, principal, 150'000);
	entt::registry &registry = hosted.world.Registry();
	const entt::entity east = hosted.services.identities.Find(Kind::Region, std::string{kEast});
	const std::uint64_t day = Manifest::Procurement::Steps(1, hosted.world.FixedStep());
	const std::uint64_t first = hosted.world.Clock().Step();
	const auto plants = [&]
	{
		return std::ranges::count(
		    registry.get<const World::Facilities>(east).facilities,
		    Manifest::Content::FacilityKind::CoalPlant, &World::Facility::kind);
	};

	// Its plant meets all it draws, and its governor builds none.
	ForwardTo(hosted, first + day);
	REQUIRE(registry.all_of<World::Grid>(east));
	const World::Grid before = registry.get<const World::Grid>(east);
	CHECK(before.made == doctest::Approx(before.drawn));
	CHECK(before.households == 1.0);
	CHECK(before.industry == doctest::Approx(1.0));
	CHECK(
	    hosted.services.identities.Find(Kind::Project, World::ProjectId(kEast, "ProjectCoalPlant")) ==
	    entt::null);
	REQUIRE(plants() == 1);

	// Fixture bootstrap: its people grown by hand, which nothing in the game does at once.
	registry.get<World::Region>(east).population *= kGrowth;
	ForwardTo(hosted, first + 2 * day);
	const World::Grid shortfall = registry.get<const World::Grid>(east);
	CHECK(shortfall.made == doctest::Approx(shortfall.capacity));
	CHECK(shortfall.drawn > shortfall.capacity);
	CHECK(shortfall.households == 1.0);
	CHECK(shortfall.industry < 1.0);

	std::uint64_t days = 2;
	while (plants() == 1 && days < kMostDays)
		ForwardTo(hosted, first + ++days * day);
	REQUIRE(plants() == 2);
	ForwardTo(hosted, first + ++days * day);
	const World::Grid after = registry.get<const World::Grid>(east);
	CHECK(after.capacity == doctest::Approx(2.0 * before.capacity));
	CHECK(after.made == doctest::Approx(after.drawn));
	CHECK(after.households == 1.0);
	CHECK(after.industry == doctest::Approx(1.0));
}


// L31b's first plant (docs/economy.md#power): Glaukos East with no power, its smelting and construction
// at the rank electrification needs, learns it, tenders its first plant and runs it, served by the
// world's own traders.
TEST_CASE("A region with no power electrifies, builds its first plant and runs it with no player")
{
	constexpr std::string_view kEast = "RegionGlaukosEast";
	constexpr std::uint64_t kMostDays = 90;
	Hosted hosted{MANIFEST_MOD_DIRECTORY, {MANIFEST_POWER_OVERLAY}, "power"};
	for (const char *principal : {"Nia", "Ola"})
		Fund(hosted, principal, 150'000);
	entt::registry &registry = hosted.world.Registry();
	const entt::entity east = hosted.services.identities.Find(Kind::Region, std::string{kEast});

	// Fixture bootstrap: what the scenario starts it with taken away by hand.
	registry.get<World::Knowledge>(east).skills = {{"SkillConstruction", 4}, {"SkillSmelting", 4}};
	registry.get<World::Facilities>(east).facilities.clear();
	const std::uint64_t day = Manifest::Procurement::Steps(1, hosted.world.FixedStep());
	const std::uint64_t first = hosted.world.Clock().Step();
	std::uint64_t days = 0;
	while (!registry.all_of<World::Grid>(east) && days < kMostDays)
		ForwardTo(hosted, first + ++days * day);
	REQUIRE(registry.all_of<World::Grid>(east));
	CHECK(World::RankOf(registry.get<const World::Knowledge>(east), "SkillElectrification") == 1);
	ForwardTo(hosted, first + ++days * day);
	const World::Grid grid = registry.get<const World::Grid>(east);
	CHECK(grid.made > 0.0);
	CHECK(grid.made == doctest::Approx(std::min(grid.drawn, grid.capacity)));
	CHECK(grid.households == 1.0);
}


// L31c's chip fab (docs/economy.md#industry): Glaukos East, whose market has it make logic chips,
// learns integrated circuits, tenders the fab it needs and makes them there of wafers and photoresist
// it buys, with no player.
TEST_CASE("A region builds a chip fab and makes logic chips in it with no player")
{
	constexpr std::string_view kEast = "RegionGlaukosEast";
	constexpr std::string_view kChips = "ItemLogicChips";
	constexpr std::uint64_t kMostDays = 40;
	Hosted hosted{MANIFEST_MOD_DIRECTORY, {MANIFEST_POWER_OVERLAY}, "power"};
	for (const char *principal : {"Nia", "Ola"})
		Fund(hosted, principal, 150'000);
	entt::registry &registry = hosted.world.Registry();
	const entt::entity east = hosted.services.identities.Find(Kind::Region, std::string{kEast});
	const entt::entity employer = hosted.services.identities.Find(Kind::Employer, std::string{kEast});
	const auto fab = [&]
	{
		return World::Operational(
		    registry.get<const World::Facilities>(east), Manifest::Content::FacilityKind::ChipFab);
	};
	const auto making = [&]
	{
		return std::ranges::find(
		           registry.get<const World::Production>(employer).batches, kChips,
		           &World::Batch::itemId) !=
		       registry.get<const World::Production>(employer).batches.end();
	};
	const std::uint64_t day = Manifest::Procurement::Steps(1, hosted.world.FixedStep());
	const std::uint64_t first = hosted.world.Clock().Step();
	std::uint64_t days = 0;
	while (!fab() && days < kMostDays)
	{
		CHECK_FALSE(making());
		ForwardTo(hosted, first + ++days * day);
	}
	REQUIRE(fab());
	CHECK(World::RankOf(registry.get<const World::Knowledge>(east), "SkillIntegratedCircuits") == 1);

	// Its first batch, whose inputs are used as it starts, finished: gone, or the next one under way
	// less far on, as what it made may sell within the day.
	const auto progress = [&]
	{
		const auto &batches = registry.get<const World::Production>(employer).batches;
		const auto batch = std::ranges::find(batches, kChips, &World::Batch::itemId);
		return batch == batches.end() ? 0.0 : batch->progress;
	};
	double reached = 0.0;
	bool made = false;
	while (!made && days < kMostDays)
	{
		ForwardTo(hosted, first + ++days * day);
		made = progress() < reached;
		reached = progress();
	}
	CHECK(made);
}


// L31f's industrial skills (docs/economy.md#industry): Glaukos East learns no chip fabrication until it
// has a chip fab, then ranks it with no player, and its power generation at its coal plant, which
// then makes more.
TEST_CASE("A region ranks the skills of the industry it has with no player")
{
	constexpr std::string_view kEast = "RegionGlaukosEast";
	constexpr std::string_view kFabrication = "SkillChipFabrication";
	constexpr std::string_view kGeneration = "SkillPowerGeneration";
	constexpr std::uint64_t kMostDays = 60;
	Hosted hosted{MANIFEST_MOD_DIRECTORY, {MANIFEST_POWER_OVERLAY}, "power"};
	for (const char *principal : {"Nia", "Ola"})
		Fund(hosted, principal, 150'000);
	entt::registry &registry = hosted.world.Registry();
	const entt::entity east = hosted.services.identities.Find(Kind::Region, std::string{kEast});

	// Fixture bootstrap: the first ranks and the circuits it would learn before, given by hand.
	registry.get<World::Knowledge>(east).skills = {
	    {"SkillAgriculture", 1},        {"SkillConstruction", 1},  {"SkillElectrification", 1},
	    {"SkillIntegratedCircuits", 1}, {"SkillIrrigation", 1},    {"SkillMining", 1},
	    {"SkillSmelting", 1},           {"SkillWaterTreatment", 1}};
	const auto &knowledge = registry.get<const World::Knowledge>(east);
	const auto fab = [&]
	{
		return World::Operational(
		    registry.get<const World::Facilities>(east), Manifest::Content::FacilityKind::ChipFab);
	};
	const std::uint64_t day = Manifest::Procurement::Steps(1, hosted.world.FixedStep());
	const std::uint64_t first = hosted.world.Clock().Step();
	std::uint64_t days = 1;
	ForwardTo(hosted, first + day);
	const double capacity = registry.get<const World::Grid>(east).capacity;
	while (World::RankOf(knowledge, kFabrication) == 0 && days < kMostDays)
	{
		const bool stood = fab();
		ForwardTo(hosted, first + ++days * day);
		CHECK((stood || World::RankOf(knowledge, kFabrication) == 0));
	}
	REQUIRE(World::RankOf(knowledge, kFabrication) == 1);
	while (World::RankOf(knowledge, kGeneration) == 0 && days < kMostDays)
		ForwardTo(hosted, first + ++days * day);
	REQUIRE(World::RankOf(knowledge, kGeneration) >= 1);
	ForwardTo(hosted, first + ++days * day);
	const auto plants = std::ranges::count(
	    registry.get<const World::Facilities>(east).facilities,
	    Manifest::Content::FacilityKind::CoalPlant, &World::Facility::kind);
	CHECK(registry.get<const World::Grid>(east).capacity > capacity * static_cast<double>(plants));
}


// The same in the stargates world: Straumfjordr, with its chip fab built, ranks chip fabrication and
// makes chips faster for it, against its media, which no skill raises.
TEST_CASE("Straumfjordr ranks the skills of the industry it has, and makes more chips for it")
{
	constexpr std::string_view kStraumfjordr = "RegionNereidaStraumfjordr";
	constexpr std::string_view kHighport = "VenueStraumfjordr";
	constexpr std::string_view kFabrication = "ProjectChipFabrication1";
	Hosted hosted{MANIFEST_MOD_DIRECTORY, {}, "stargates"};
	entt::registry &registry = hosted.world.Registry();
	const World::Identities &identities = hosted.services.identities;
	const entt::entity region = identities.Find(Kind::Region, std::string{kStraumfjordr});
	const entt::entity employer = identities.Find(Kind::Employer, std::string{kStraumfjordr});

	// Fixture bootstrap: the fab, the remediation its governor would order first, what a batch is made
	// of and then the project's goods, by hand, for the ships that would bring them.
	const auto give = [&](entt::entity owner, const std::string &itemId, std::uint64_t totes)
	{
		auto &holdings = registry.get<World::Stock>(owner).holdings;
		const auto key = [](const World::Holding &each) { return std::tie(each.venueId, each.itemId); };
		const std::string venueId{kHighport};
		const auto at = std::ranges::lower_bound(holdings, std::tie(venueId, itemId), {}, key);
		if (at != holdings.end() && key(*at) == std::tie(venueId, itemId))
			at->available += totes;
		else
			holdings.insert(at, {venueId, itemId, totes, 0});
	};
	auto &facilities = registry.get<World::Facilities>(region).facilities;
	facilities.push_back(
	    {"FacilityStraumfjordrChipFab", Manifest::Content::FacilityKind::ChipFab, true});
	facilities.push_back(
	    {"FacilityStraumfjordrRemediation", Manifest::Content::FacilityKind::Remediation, true});
	std::ranges::sort(facilities, {}, &World::Facility::facilityId);
	const auto supply = [&]
	{
		for (const char *pItem : {"ItemSiliconWafers", "ItemPhotoresist"})
			++World::HauledAt(registry.get<World::Production>(employer).store, kHighport, pItem).ground;
	};
	supply();

	// How much faster than media its chips are worked in the next step.
	const auto rate = [&]
	{
		const auto progress = [&](std::string_view itemId)
		{
			const auto &batches = registry.get<const World::Production>(employer).batches;
			const auto batch = std::ranges::find(batches, itemId, &World::Batch::itemId);
			REQUIRE(batch != batches.end());
			return batch->progress;
		};
		const double chips = progress("ItemLogicChips");
		const double media = progress("ItemMedia");
		hosted.world.Step();
		return (progress("ItemLogicChips") - chips) / (progress("ItemMedia") - media);
	};
	hosted.world.Step();
	hosted.world.Step();
	CHECK(rate() == doctest::Approx(1.0));

	// Its governor plans nothing until its first turn has shown what its power is.
	const std::uint64_t day = Manifest::Procurement::Steps(1, hosted.world.FixedStep());
	ForwardTo(hosted, hosted.world.Clock().Step() + day);

	const entt::entity project =
	    identities.Find(Kind::Project, World::ProjectId(kStraumfjordr, kFabrication));
	REQUIRE(project != entt::null);
	const Manifest::Content::ProjectDefinition &definition = *std::ranges::find(
	    hosted.services.fleet.Content().tuning.projects, kFabrication,
	    &Manifest::Content::ProjectDefinition::projectId);
	for (const Manifest::Content::ItemTotes &input : definition.inputs)
		give(project, input.itemId, input.totes);

	// Two of the shuttles' rounds bring them down (L128), and its days of work follow.
	ForwardTo(
	    hosted, hosted.world.Clock().Step() + day / 12 +
	                Manifest::Procurement::Steps(definition.workDays, hosted.world.FixedStep()) + 1);
	REQUIRE(World::RankOf(registry.get<const World::Knowledge>(region), "SkillChipFabrication") == 1);

	// Media no ship has taken stops its making (D-144): its shelf cleared by hand, it starts again.
	std::erase_if(
	    registry.get<World::Stock>(employer).holdings,
	    [](const World::Holding &holding) { return holding.itemId == "ItemMedia"; });
	supply();
	hosted.world.Step();
	hosted.world.Step();
	CHECK(rate() == doctest::Approx(1.1));
}


// L31e's later plants (docs/economy.md#power) in the stargates world: Straumfjordr, knowing nuclear
// fission and left one gas plant of its three, builds a nuclear plant, the cheapest a megawatt, and
// burns reactor fuel in it before any gas.
TEST_CASE("Straumfjordr, short of power, builds a nuclear plant and burns reactor fuel in it")
{
	using Manifest::Content::FacilityKind;
	constexpr std::string_view kStraumfjordr = "RegionNereidaStraumfjordr";
	constexpr std::string_view kHighport = "VenueStraumfjordr";
	constexpr std::string_view kPlant = "ProjectNuclearPlant";
	constexpr std::string_view kFuel = "ItemReactorFuel";
	Hosted hosted{MANIFEST_MOD_DIRECTORY, {}, "stargates"};
	entt::registry &registry = hosted.world.Registry();
	const World::Identities &identities = hosted.services.identities;
	const entt::entity region = identities.Find(Kind::Region, std::string{kStraumfjordr});

	// Fixture bootstrap: the technology, and the plants it has left, by hand.
	auto &skills = registry.get<World::Knowledge>(region).skills;
	skills.push_back({"SkillNuclearFission", 1});
	std::ranges::sort(skills, {}, &World::SkillRank::skillId);
	auto &facilities = registry.get<World::Facilities>(region).facilities;
	const auto gas = std::ranges::find(facilities, FacilityKind::GasPlant, &World::Facility::kind);
	REQUIRE(gas != facilities.end());
	facilities.erase(gas, gas + 2);

	const std::uint64_t day = Manifest::Procurement::Steps(1, hosted.world.FixedStep());
	ForwardTo(hosted, hosted.world.Clock().Step() + day);
	const entt::entity project =
	    identities.Find(Kind::Project, World::ProjectId(kStraumfjordr, kPlant));
	REQUIRE(project != entt::null);

	// Its goods by hand, for the ships that would bring them.
	const Manifest::Content::ProjectDefinition &definition = *std::ranges::find(
	    hosted.services.fleet.Content().tuning.projects, kPlant,
	    &Manifest::Content::ProjectDefinition::projectId);
	auto &holdings = registry.get<World::Stock>(project).holdings;
	holdings.clear();
	for (const Manifest::Content::ItemTotes &input : definition.inputs)
		holdings.push_back({std::string{kHighport}, input.itemId, input.totes, 0});
	std::ranges::sort(holdings, {}, &World::Holding::itemId);
	ForwardTo(hosted, hosted.world.Clock().Step() + (definition.workDays + 1) * day + 1);
	REQUIRE(
	    World::Operational(registry.get<const World::Facilities>(region), FacilityKind::NuclearPlant));

	const auto &grid = registry.get<const World::Grid>(region);
	CHECK(grid.capacity >= 40.0 + 15.0);
	CHECK(grid.made == doctest::Approx(grid.drawn));
	const auto fuel = [&]
	{
		std::uint64_t totes = 0;
		for (const auto &[entity, stock] : registry.view<const World::Stock>().each())
			for (const World::Holding &holding : stock.holdings)
				if (holding.venueId == kHighport && holding.itemId == kFuel)
					totes += holding.available + holding.reserved;
		return totes;
	};
	const std::uint64_t held = fuel();
	ForwardTo(hosted, hosted.world.Clock().Step() + 8 * day);
	CHECK(fuel() < held);
}


// Storage keeps what the wind makes, up to as much again (L31e).
TEST_CASE("A grid battery makes no more than the wind and sun it keeps")
{
	using Manifest::Content::FacilityKind;
	Hosted hosted{MANIFEST_MOD_DIRECTORY, {}, "stargates"};
	entt::registry &registry = hosted.world.Registry();
	const entt::entity region =
	    hosted.services.identities.Find(Kind::Region, std::string{"RegionNereidaStraumfjordr"});
	const std::uint64_t day = Manifest::Procurement::Steps(1, hosted.world.FixedStep());
	const auto capacity = [&](std::vector<FacilityKind> kinds)
	{
		// Fixture bootstrap: the region's plants, by hand.
		auto &facilities = registry.get<World::Facilities>(region).facilities;
		facilities.clear();
		for (const FacilityKind kind : kinds)
			facilities.push_back({std::format("Facility{}", facilities.size()), kind, true});
		ForwardTo(hosted, hosted.world.Clock().Step() + day);
		return registry.get<const World::Grid>(region).capacity;
	};
	using enum FacilityKind;
	CHECK(capacity({WindFarm, GridBattery}) == doctest::Approx(8.0));
	CHECK(capacity({SolarFarm, GridBattery}) == doctest::Approx(4.0));
	CHECK(capacity({GasPlant, GridBattery}) == doctest::Approx(15.0));
}


// L31d's compute (docs/economy.md#compute): Glaukos East knows machine learning and has a chip fab, and
// goes no further into the AI Age, advanced lithography, until it has the compute. Its governor builds
// the lab and the server farm that takes, with no player; its AI capability climbs, and it learns it.
// With its farm gone it loses the capability again.
TEST_CASE("A region's growth into the AI Age is held by its compute with no player")
{
	constexpr std::string_view kEast = "RegionGlaukosEast";
	constexpr std::string_view kLithography = "SkillAdvancedLithography";
	constexpr std::uint64_t kMostDays = 90;
	constexpr std::uint64_t kLossDays = 30;
	using enum Manifest::Content::FacilityKind;
	Hosted hosted{MANIFEST_MOD_DIRECTORY, {MANIFEST_POWER_OVERLAY}, "power"};
	for (const char *principal : {"Nia", "Ola"})
		Fund(hosted, principal, 150'000);
	entt::registry &registry = hosted.world.Registry();
	const entt::entity east = hosted.services.identities.Find(Kind::Region, std::string{kEast});

	// Fixture bootstrap: what L31a to L31c's cases have it learn and build, given by hand.
	registry.get<World::Knowledge>(east).skills = {
	    {"SkillElectrification", 1}, {"SkillIntegratedCircuits", 1}, {"SkillMachineLearning", 1}};
	registry.get<World::Facilities>(east).facilities = {
	    {"FacilityEastChipFab", ChipFab, true},
	    {"FacilityEastCoalPlant1", CoalPlant, true},
	    {"FacilityEastCoalPlant2", CoalPlant, true}};
	const auto &knowledge = registry.get<const World::Knowledge>(east);
	const auto &facilities = registry.get<const World::Facilities>(east);
	const double needed =
	    std::ranges::find(
	        hosted.services.fleet.Content().tuning.projects, "ProjectAdvancedLithography",
	        &Manifest::Content::ProjectDefinition::projectId)
	        ->capability;
	const auto capability = [&]
	{
		const auto *pCompute = registry.try_get<const World::Compute>(east);
		return pCompute == nullptr ? 0.0 : pCompute->capability;
	};
	const auto started = [&]
	{
		return hosted.services.identities.Find(
		           Kind::Project, World::ProjectId(kEast, "ProjectAdvancedLithography")) != entt::null;
	};
	const std::uint64_t day = Manifest::Procurement::Steps(1, hosted.world.FixedStep());
	const std::uint64_t first = hosted.world.Clock().Step();
	std::uint64_t days = 0;
	while (capability() < needed && days < kMostDays)
	{
		CHECK_FALSE(started());
		ForwardTo(hosted, first + ++days * day);
	}
	REQUIRE(capability() >= needed);
	CHECK(World::Operational(facilities, AiLab));
	CHECK(World::Operational(facilities, ServerFarm));
	const World::Compute compute = registry.get<const World::Compute>(east);
	CHECK(compute.made > 0.0);
	CHECK(compute.made <= compute.capacity);

	while (World::RankOf(knowledge, kLithography) == 0 && days < kMostDays)
		ForwardTo(hosted, first + ++days * day);
	REQUIRE(World::RankOf(knowledge, kLithography) == 1);

	// Saved and loaded with its compute.
	const std::vector<std::byte> saved = hosted.world.Save();
	Hosted loaded{MANIFEST_MOD_DIRECTORY, {MANIFEST_POWER_OVERLAY}, "power"};
	loaded.world.Load(saved);
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());

	// Fixture bootstrap: its farms stopped by hand, which nothing in the game does.
	for (World::Facility &facility : registry.get<World::Facilities>(east).facilities)
		facility.operational = facility.operational && facility.kind != ServerFarm;
	ForwardTo(hosted, first + (days + kLossDays) * day);
	CHECK(capability() < needed);
}


// L89: a region one of the world's own traders buys keeps the AI's development policy (D-172), so it
// goes on climbing. Its traders hold more than three times its price, so one buys it as the first day
// ends.
TEST_CASE("A region the world's own trader buys still climbs from its first rank to its last")
{
	constexpr std::string_view kEast = "RegionGlaukosEast";
	constexpr int kLastRank = 5;
	constexpr std::uint64_t kMostDays = 120;
	Hosted hosted{MANIFEST_MOD_DIRECTORY, {MANIFEST_CLIMB_OVERLAY}, "climb"};

	// Fixture bootstrap: the traders' capital, past what buying the region takes.
	for (const char *principal : {"Nia", "Ola"})
		Fund(hosted, principal, 1'000'000);
	const entt::registry &registry = hosted.world.Registry();
	const entt::entity east = hosted.services.identities.Find(Kind::Region, std::string{kEast});
	const auto &knowledge = registry.get<const World::Knowledge>(east);
	const auto climbed = [&]
	{
		return std::ranges::all_of(
		    knowledge.skills, [](const World::SkillRank &skill) { return skill.rank == kLastRank; });
	};
	const std::uint64_t day = Manifest::Procurement::Steps(1, hosted.world.FixedStep());
	const std::uint64_t first = hosted.world.Clock().Step();
	ForwardTo(hosted, first + day);
	REQUIRE(registry.get<const World::Region>(east).governorId != "OrganisationGlaukosEastCouncil");
	std::uint64_t days = 1;
	while (!climbed() && days < kMostDays)
		ForwardTo(hosted, first + ++days * day);
	CHECK(climbed());
}
