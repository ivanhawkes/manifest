#include "RemoteFixture.h"
#include "TestHelpers.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <numeric>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>

#include <jettison/dock/Docks.h>
#include <jettison/host/Session.h>
#include <jettison/host/WorldContent.h>
#include <jettison/net/Key.h>
#include <jettison/net/Token.h>
#include <jettison/physics/Components.h>
#include <jettison/physics/Flight.h>
#include <jettison/physics/Parts.h>
#include <jettison/serialise/Archive.h>
#include <jettison/sim/SimWorld.h>
#include <jettison/sim/Snapshot.h>
#include <jettison/sim/Stepper.h>
#include <jettison/time/FixedStep.h>
#include <manifest/content/PadPoles.h>
#include <manifest/space/Cruise.h>
#include <manifest/space/StarSystem.h>
#include <manifest/world/Periods.h>
#include <manifest/world/State.h>

#include <manifest/client/ClientModel.h>
#include <manifest/client/GalaxyMap.h>
#include <manifest/host/Start.h>
#include <manifest/remote/Keys.h>
#include <manifest/remote/Server.h>
#include <manifest/remote/Tokens.h>
#include <manifest/trade/Trade.h>

using Manifest::Client::ClientModel;
using Manifest::Command::Receipt;
using Manifest::Command::Result;
using Manifest::Test::CompressedContent;
using Manifest::Test::Served;

namespace
{
// The model's predicted world stepped as the shell steps a world it shows (Jettison::Sim::Stepper), at
// the prediction's pace and through it alone, a frame at a time: made again for each prediction.
class ShownPrediction
{
  public:
	void Frame(const ClientModel &model)
	{
		if (model.Predicting() != m_pShown)
		{
			m_stepper.reset();
			m_pShown = model.Predicting();
			if (m_pShown)
				m_stepper.emplace(m_pShown->World(), [pShown = m_pShown.get()] { pShown->Step(); });
		}
		if (m_stepper)
			(void)m_stepper->Advance(m_pShown->Seconds(m_stepper->Alpha()));
	}

  private:
	std::shared_ptr<Manifest::Client::Prediction> m_pShown;
	std::optional<Jettison::Sim::Stepper> m_stepper;
};


// The request just sent run by the next step, and its answer.
Result Answer(ClientModel &model, Jettison::Sim::SimWorld &world, const Receipt &receipt)
{
	REQUIRE(receipt.status == Receipt::Status::Queued);
	CHECK(model.Waiting());
	world.Step();
	model.Refresh();
	REQUIRE_FALSE(model.Waiting());
	REQUIRE(model.LastResult());
	return *model.LastResult();
}
} // namespace


TEST_CASE(
    "The client's model plays the first loop: furs bought at Phestos, flown to Briseis and sold there")
{
	const CompressedContent content;
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({content.Path(), {}, "trading"});
	Jettison::Sim::SimWorld &world = session->World();
	ClientModel model{world, Manifest::Host::HostedServices(*session)};
	CHECK_FALSE(model.View().provisioned);
	CHECK(model.View().day == 1);
	CHECK(model.View().minutes == 0);

	// The start screen's provisioning names the player and the ship, a nameless ship refused as it
	// runs, and a second is refused before it is sent.
	CHECK(Answer(model, world, model.Provision("Ada", "Ada Co", " ")) == Result::NameEmpty);
	CHECK_FALSE(model.View().provisioned);
	CHECK(Answer(model, world, model.Provision("Ada", "Ada Co", "Kestrel")) == Result::Succeeded);
	CHECK(model.Principal() == "Ada");
	CHECK(model.Provision("Ada", "Ada Co", "Kestrel").status == Receipt::Status::Refused);
	CHECK(model.LastResult() == Result::AlreadyProvisioned);
	const Manifest::Client::Screen &view = model.View();
	REQUIRE(view.provisioned);
	CHECK(view.companyName == "Ada Co");
	REQUIRE(view.ships.size() == 1);
	CHECK(view.ships.front().displayName == "Kestrel");
	CHECK(view.ships.front().dockedAt == "VenueKaupangr");
	CHECK(view.venueId == "VenueKaupangr");
	const auto knows = [&view](std::string_view venue)
	{
		return std::ranges::find(view.reports, venue, &Manifest::Client::ReportRow::venueId) !=
		       view.reports.end();
	};
	CHECK(knows("VenueBreidablik"));
	CHECK_FALSE(knows("VenueKaupangr"));
	const std::int64_t starting = view.credits;

	// Two totes bought at the asks the market screen shows, then loaded.
	const auto furs = [&model]
	{
		const auto &goods = model.View().goods;
		const auto good = std::ranges::find(goods, "ItemFurs", &Manifest::Client::GoodRow::itemId);
		REQUIRE(good != goods.end());
		return *good;
	};
	CHECK(furs().ask > 0.0);

	// Each good's averages are over every market reported to her, and its prices so far above them.
	const auto averaged = [&model](const std::string &itemId, auto side)
	{
		double sum = 0.0;
		int count = 0;
		for (const Manifest::Query::MarketView &market : model.Snapshot().markets)
			for (const Manifest::World::Line &line : market.report.lines)
				if (line.itemId == itemId && side(line) != 0)
				{
					sum += static_cast<double>(side(line)) / 1'000'000;
					++count;
				}
		return count == 0 ? 0.0 : sum / count;
	};
	const auto over = [](double price, double average)
	{ return price == 0.0 ? 0 : static_cast<int>(std::llround((price / average - 1.0) * 100.0)); };
	int dearer = 0;
	int cheaper = 0;
	for (const Manifest::Client::GoodRow &good : view.goods)
	{
		CAPTURE(good.itemId);
		const double bid =
		    averaged(good.itemId, [](const Manifest::World::Line &line) { return line.Bid(); });
		const double ask =
		    averaged(good.itemId, [](const Manifest::World::Line &line) { return line.Ask(); });
		CHECK(good.averageBid == doctest::Approx(bid));
		CHECK(good.averageAsk == doctest::Approx(ask));
		CHECK(good.bidOver == over(good.bid, bid));
		CHECK(good.askOver == over(good.ask, ask));
		dearer += good.askOver > 0 ? 1 : 0;
		cheaper += good.askOver < 0 ? 1 : 0;
	}
	CHECK(dearer > 0);
	CHECK(cheaper > 0);
	const std::int64_t ask = furs().askRaw;
	CHECK(Answer(model, world, model.Buy("ItemFurs")) == Result::Succeeded);
	CHECK(Answer(model, world, model.Buy("ItemFurs")) == Result::Succeeded);
	CHECK(furs().held == 2);
	CHECK(view.credits < starting - 2 * (ask / 1'000'000));
	CHECK(Answer(model, world, model.Load("ItemFurs")) == Result::Succeeded);
	CHECK(furs().held == 0);
	CHECK(furs().aboard == 2);
	CHECK(view.ships.front().aboard == 2);
	const std::int64_t bought = view.credits;

	// The journey's settings are kept within their bounds; with fast-forward off nothing is passed.
	model.SetThrust(0);
	CHECK(view.thrustPercent == 1);
	model.SetThrust(100);
	model.SetAcceleration(0);
	CHECK(view.accelerationTenths == 1);
	model.SetAcceleration(10);
	CHECK(Answer(model, world, model.Travel("VenueBreidablik")) == Result::Succeeded);
	CHECK(model.UnderWay());
	CHECK(view.ships.front().underWay);
	CHECK(view.ships.front().destination == "VenueBreidablik");
	model.SetFastForward(false);
	CHECK(model.FastForward(std::chrono::seconds{1}) == 0);

	// Fast-forward passes the journey's steps a budget at a time, to its end.
	model.SetFastForward(true);
	std::uint64_t passed = 0;
	for (int frame = 0; frame < 10'000 && model.UnderWay(); ++frame)
		passed += model.FastForward(std::chrono::milliseconds{50});
	CHECK_FALSE(model.UnderWay());
	CHECK(passed > 0);
	model.Refresh();
	CHECK(view.ships.front().dockedAt == "VenueBreidablik");
	CHECK(view.ships.front().leg == "Arrived");
	CHECK(view.venueId == "VenueBreidablik");
	CHECK(knows("VenueKaupangr"));
	CHECK_FALSE(knows("VenueBreidablik"));
	CHECK(model.FastForward(std::chrono::seconds{1}) == 0);

	// Unloaded and sold a tote at a time at the bid, for more than they cost.
	CHECK(Answer(model, world, model.Unload("ItemFurs")) == Result::Succeeded);
	CHECK(furs().held == 2);

	// First consigned, both totes at the ask, and withdrawn again.
	const double listed = furs().ask;
	CHECK(Answer(model, world, model.Consign("ItemFurs")) == Result::Succeeded);
	CHECK(furs().held == 0);
	REQUIRE(view.orders.size() == 1);
	CHECK(view.orders.front().consigned);
	CHECK(view.orders.front().remaining == 2);
	CHECK(view.orders.front().price == listed);
	CHECK(Answer(model, world, model.Cancel(view.orders.front().orderId)) == Result::Succeeded);
	CHECK(furs().held == 2);

	// Then given a warehouse receipt, offered at the goods' value at the ask, withdrawn and collected.
	CHECK(Answer(model, world, model.IssueReceipt("ItemFurs")) == Result::Succeeded);
	CHECK(furs().held == 0);
	REQUIRE(view.receipts.size() == 1);
	const Manifest::Client::ReceiptRow receipt = view.receipts.front();
	CHECK(receipt.own);
	CHECK(receipt.totes == 2);
	CHECK(receipt.price == 0);
	CHECK(receipt.value > 0);
	CHECK(Answer(model, world, model.OfferReceipt(receipt.receiptId)) == Result::Succeeded);
	CHECK(view.receipts.front().price == receipt.value);
	CHECK(Answer(model, world, model.BuyReceipt(receipt.receiptId)) == Result::NotAuthorised);
	CHECK(Answer(model, world, model.WithdrawReceipt(receipt.receiptId)) == Result::Succeeded);
	CHECK(view.receipts.front().price == 0);
	CHECK(Answer(model, world, model.CollectReceipt(receipt.receiptId)) == Result::Succeeded);
	CHECK(view.receipts.empty());
	CHECK(furs().held == 2);
	CHECK(Answer(model, world, model.Sell("ItemFurs")) == Result::Succeeded);
	CHECK(Answer(model, world, model.Sell("ItemFurs")) == Result::Succeeded);
	CHECK(furs().held == 0);
	CHECK(view.credits > bought);

	// An order that is not there is answered as the world answers it; the service is answered too.
	CHECK(Answer(model, world, model.Cancel("Order999999")) == Result::UnknownTarget);
	CHECK(view.orders.empty());
	CHECK(Answer(model, world, model.SetRefuel(true)) == Result::Succeeded);
	CHECK(Answer(model, world, model.SetAutopilot(true)) == Result::Succeeded);
	CHECK(model.Snapshot().companies.at(0).ships.at(0).policy.value().enabled);
	CHECK(Answer(model, world, model.SetAutopilot(false)) == Result::Succeeded);
	(void)Answer(model, world, model.Refill());
	(void)Answer(model, world, model.Replace());
	CHECK(view.ships.front().oxygen > 0);
	CHECK(view.ships.front().reactionMassMost >= view.ships.front().reactionMass);

	// A save's section restores the player and the journey's settings into a model of the same world.
	model.SetThrust(40);
	model.SetAcceleration(5);
	model.SetFastForward(false);
	const Manifest::Client::ClientState state = model.State();
	CHECK(Manifest::Client::ReadState(Manifest::Client::WriteState(state)) == state);
	ClientModel restored{world, Manifest::Host::HostedServices(*session)};
	restored.Restore(state);
	CHECK(restored.View() == model.View());
	CHECK_THROWS_AS(
	    (void)Manifest::Client::ReadState(std::vector<std::byte>{std::byte{1}}),
	    Jettison::Serialise::FormatError);
}


TEST_CASE("The client's model shows a market's open tenders while its screen is shown")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "governance"});
	Jettison::Sim::SimWorld &world = session->World();
	ClientModel model{world, Manifest::Host::HostedServices(*session)};
	CHECK(Answer(model, world, model.Provision("Ada", "Ada Co", "Kestrel")) == Result::Succeeded);
	const Manifest::Client::Screen &view = model.View();
	CHECK(view.venueId == "VenueJorvik");
	CHECK_FALSE(view.tendersKnown);
	CHECK(view.tenders.empty());

	// Glaukos East's AI tendered its project's copper and tin as the world started, a day to bid.
	model.WatchMarket(true);
	model.Refresh();
	CHECK(view.tendersKnown);
	REQUIRE(view.tenders.size() == 2);
	CHECK(view.tenders[0].itemId == "ItemCopper");
	CHECK(view.tenders[0].totes == 9);
	CHECK(view.tenders[0].budget > 0);
	CHECK(view.tenders[0].hoursLeft == 24);
	CHECK(view.tenders[0].deliveryDays == 14);
	model.WatchMarket(false);
	model.Refresh();
	CHECK(view.tenders.empty());
}


TEST_CASE(
    "The client's model runs a company's port and its owner's charges as the console's commands do")
{
	constexpr std::string_view kNorth = "VenueGlaukosNorthPort";
	constexpr std::string_view kSouth = "VenueGlaukosSouthPort";
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "governance"});
	Jettison::Sim::SimWorld &world = session->World();
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*session);
	entt::registry &registry = world.Registry();
	ClientModel ada{world, services};
	ClientModel bea{world, services};
	REQUIRE(Answer(ada, world, ada.Provision("Ada", "Ada Co", "Kestrel")) == Result::Succeeded);
	REQUIRE(Answer(bea, world, bea.Provision("Bea", "Bea Co", "Wren")) == Result::Succeeded);
	const auto entity = [&](Manifest::World::Kind kind, std::string_view id)
	{
		const entt::entity found = services.identities.Find(kind, std::string{id});
		REQUIRE(found != entt::null);
		return found;
	};
	// Fixture bootstrap: both companies as rich as a port and more.
	for (const char *pCompany : {"Company1", "Company2"})
		registry.get<Manifest::World::Account>(entity(Manifest::World::Kind::CompanyAccount, pCompany))
		    .balance = 10'000'000;
	const Manifest::Content::PortTuning &tuning = services.fleet.Content().tuning.ports;
	const auto site = [](const ClientModel &model, std::string_view venueId)
	{
		const auto &sites = model.View().sites;
		const auto found = std::ranges::find(sites, venueId, &Manifest::Client::SiteRow::venueId);
		REQUIRE(found != sites.end());
		return *found;
	};
	ada.Refresh();
	CHECK(ada.View().portCost == tuning.cost);
	CHECK(site(ada, kNorth).companyId.empty());
	CHECK(site(ada, kNorth).regionId == "RegionGlaukosNorth");
	CHECK(ada.View().venues.empty());

	// A site started, taken for a second company, and another started and abandoned.
	CHECK(Answer(ada, world, ada.StartPort(std::string{kNorth})) == Result::Succeeded);
	CHECK(site(ada, kNorth).own);
	CHECK(site(ada, kNorth).phase == "Gathering");
	CHECK(site(ada, kNorth).deadlineDay == 1 + tuning.deadlineDays);
	CHECK(Answer(bea, world, bea.StartPort(std::string{kNorth})) == Result::SiteTaken);
	CHECK_FALSE(site(bea, kNorth).own);
	CHECK(Answer(bea, world, bea.StartPort(std::string{kSouth})) == Result::Succeeded);
	CHECK(Answer(bea, world, bea.AbandonPort(std::string{kSouth})) == Result::Succeeded);
	CHECK(site(bea, kSouth).companyId.empty());

	// Its goods delivered from the ship docked at Jorvik (fixture bootstrap: aboard), then worked.
	Manifest::World::Cargo &cargo =
	    registry.get<Manifest::World::Cargo>(entity(Manifest::World::Kind::Ship, "Ship1"));
	cargo.lots.clear();
	for (const Manifest::Content::ItemTotes &input : tuning.inputs)
		cargo.lots.push_back({input.itemId, input.totes});
	std::ranges::sort(cargo.lots, {}, &Manifest::World::Lot::itemId);
	CHECK(Answer(ada, world, ada.DeliverPort(std::string{kNorth})) == Result::Succeeded);
	CHECK(site(ada, kNorth).phase == "Working");
	const auto &construction =
	    registry.get<Manifest::World::Construction>(entity(Manifest::World::Kind::Market, kNorth));
	while (construction.phase != Manifest::World::PortPhase::Built)
		if (world.FastForward(construction.deadline) == 0)
			world.Step();
	ada.Refresh();
	CHECK(site(ada, kNorth).phase == "Built");

	// Its owner's fees and terms, changed on the screen and applied together, are the world's.
	REQUIRE(ada.View().venues.size() == 1);
	const Manifest::Client::VenueRow venue = ada.View().venues.front();
	CHECK(venue.venueId == kNorth);
	CHECK(venue.bookable);
	CHECK(venue.priorityPercent == 0);
	CHECK(
	    venue.share ==
	    Manifest::Client::ShareRow{2'000, 150, 300, "SkillShipCargoHolds", 27'000, 5'400});
	REQUIRE_FALSE(venue.fees.empty());
	const std::string padClass = venue.fees.front().padClass;
	const std::int64_t docking = venue.fees.front().docking;
	ada.AdjustVenue(std::string{kNorth}, "docking-" + padClass, 1);
	ada.AdjustVenue(std::string{kNorth}, "priority", 3);
	CHECK(venue.shipShare.exampleId.empty());
	ada.SetShare(std::string{kNorth}, "share", 0);
	ada.Refresh();
	ada.AdjustVenue(std::string{kNorth}, "share", -1);
	ada.Refresh();
	CHECK(ada.View().venues.front().share.bps == 500);
	ada.AdjustVenue(std::string{kNorth}, "share", 1);
	ada.Deny(std::string{kNorth}, "Company2", true);
	ada.Refresh();
	CHECK(ada.View().venues.front().edited);
	CHECK(ada.View().venues.front().share.price == 22'977);
	CHECK(ada.View().venues.front().share.share == 1'377);
	CHECK(
	    ada.View().venues.front().fees.front().docking ==
	    docking + std::max<std::int64_t>(1, docking / 10));
	CHECK(Answer(ada, world, ada.ApplyVenue(std::string{kNorth})) == Result::Succeeded);
	const entt::entity market = entity(Manifest::World::Kind::Market, kNorth);
	CHECK(
	    Manifest::World::Find(registry.get<Manifest::World::Fees>(market), padClass)->docking ==
	    docking + std::max<std::int64_t>(1, docking / 10));
	CHECK(registry.get<Manifest::World::Fees>(market).upgradeShareBps == 510);
	CHECK(registry.get<Manifest::World::Terms>(market).priorityBps == 3'000);
	CHECK(registry.get<Manifest::World::Terms>(market).denied == std::vector<std::string>{"Company2"});
	CHECK_FALSE(ada.View().venues.front().edited);
	CHECK(ada.View().venues.front().denied == std::vector<std::string>{"Company2"});
	CHECK(ada.ApplyVenue(std::string{kNorth}).status == Receipt::Status::Refused);

	// Bea's ship quoted there, denied, then booked once Ada allows her, and the booking cancelled.
	bea.Refresh();
	const auto quote = [&bea]
	{
		const auto &quotes = bea.View().quotes;
		const auto found =
		    std::ranges::find(quotes, "VenueGlaukosNorthPort", &Manifest::Client::QuoteRow::venueId);
		REQUIRE(found != quotes.end());
		return *found;
	};
	CHECK(quote().denied);
	CHECK(quote().priority > quote().standard);
	CHECK(Answer(bea, world, bea.Book(std::string{kNorth}, true)) == Result::NotAuthorised);
	ada.Deny(std::string{kNorth}, "Company2", false);
	CHECK(Answer(ada, world, ada.ApplyVenue(std::string{kNorth})) == Result::Succeeded);
	bea.Refresh();
	CHECK_FALSE(quote().denied);
	const std::int64_t cap = quote().priority;
	CHECK(Answer(bea, world, bea.Book(std::string{kNorth}, true)) == Result::Succeeded);
	CHECK(bea.View().ships.front().bookedAt == kNorth);
	CHECK(bea.View().ships.front().bookedPriority);
	CHECK(bea.View().ships.front().bookingCap == cap);

	// The venue's owner sees the booking, another company's, among its own; Bea runs no venue.
	ada.Refresh();
	REQUIRE(ada.View().venues.front().bookings.size() == 1);
	const Manifest::Client::BookingRow &booking = ada.View().venues.front().bookings.front();
	CHECK(booking.shipId == "Ship2");
	CHECK(booking.companyId == "Company2");
	CHECK(booking.priority);
	CHECK(booking.cap == cap);
	CHECK(booking.state == "Accepted");
	CHECK(bea.View().venues.empty());
	CHECK(bea.Snapshot().bookings.empty());
	CHECK(Answer(bea, world, bea.CancelBooking()) == Result::Succeeded);
	CHECK(bea.View().ships.front().bookedAt.empty());
	ada.Refresh();
	CHECK(ada.View().venues.front().bookings.empty());

	// A region's wage tax, once Ada governs it (fixture bootstrap: its government hers), by a percent.
	const auto west = std::ranges::find(
	    ada.Snapshot().regions, "RegionGlaukosWest", &Manifest::Query::RegionView::regionId);
	REQUIRE(west != ada.Snapshot().regions.end());
	registry
	    .get<Manifest::World::Organisation>(
	        entity(Manifest::World::Kind::Organisation, west->governorId))
	    .principalId = "Ada";
	ada.Refresh();
	const int rate =
	    registry
	        .get<Manifest::World::Region>(entity(Manifest::World::Kind::Region, "RegionGlaukosWest"))
	        .wageTaxBps;
	ada.AdjustTax("RegionGlaukosWest", 5);
	CHECK(Answer(ada, world, ada.ApplyRegion("RegionGlaukosWest")) == Result::Succeeded);
	CHECK(
	    registry
	        .get<Manifest::World::Region>(entity(Manifest::World::Kind::Region, "RegionGlaukosWest"))
	        .wageTaxBps == rate + 500);

	// One change of a press refused and the next made: the refusal is shown, and its edit kept. The
	// minimum wage is past the tuning's most.
	ada.AdjustWage("RegionGlaukosWest", 1'000);
	ada.AdjustTax("RegionGlaukosWest", 1);
	CHECK(Answer(ada, world, ada.ApplyRegion("RegionGlaukosWest")) == Result::RateTooHigh);
	CHECK(
	    registry
	        .get<Manifest::World::Region>(entity(Manifest::World::Kind::Region, "RegionGlaukosWest"))
	        .wageTaxBps == rate + 600);
	const auto edited = [&ada]
	{
		const auto &regions = ada.View().regions;
		const auto row =
		    std::ranges::find(regions, "RegionGlaukosWest", &Manifest::Client::RegionRow::regionId);
		REQUIRE(row != regions.end());
		return row->edited;
	};
	CHECK(edited());

	// Alone, the edit kept is refused again.
	CHECK(Answer(ada, world, ada.ApplyRegion("RegionGlaukosWest")) == Result::RateTooHigh);

	// A region with a plant shows its power (L31b), and one without none.
	const auto powerOf = [&ada]
	{
		const auto &regions = ada.View().regions;
		return *std::ranges::find(regions, "RegionGlaukosWest", &Manifest::Client::RegionRow::regionId);
	};
	CHECK_FALSE(powerOf().powered);
	CHECK_FALSE(powerOf().computing);
	registry.emplace<Manifest::World::Grid>(
	    entity(Manifest::World::Kind::Region, "RegionGlaukosWest"),
	    Manifest::World::Grid{10.0, 10.0, 15.0, 1.0, 0.444, 0.25});
	registry.emplace<Manifest::World::Compute>(
	    entity(Manifest::World::Kind::Region, "RegionGlaukosWest"),
	    Manifest::World::Compute{1.0, 0.5, 2.0, 0.371});
	ada.Refresh();
	CHECK(powerOf().powered);
	CHECK(powerOf().powerMade == 10);
	CHECK(powerOf().powerDrawn == 15);
	CHECK(powerOf().powerMost == 10);
	CHECK(powerOf().peoplePowerPercent == 100);
	CHECK(powerOf().industryPowerPercent == 44);

	// And its AI capability with a data centre (L31d).
	CHECK(powerOf().computing);
	CHECK(powerOf().capabilityPercent == 37);
	CHECK(powerOf().computePercent == 25);
	CHECK(powerOf().computePowerPercent == 25);
}


TEST_CASE("Over a server, an apply with one change refused and the next made shows the refusal")
{
	Served served{"governance"};
	served.ProvisionPlayers();
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*served.pSession);
	const std::unique_ptr<Manifest::Remote::Client> pRemote = served.Dial(served.ada);
	ClientModel model{
	    *pRemote,
	    {},
	    [](std::string_view scenario)
	    { return Manifest::Host::Validate({MANIFEST_MOD_DIRECTORY, {}, std::string{scenario}}); }};
	const auto until = [&](const std::function<bool()> &done)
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

	// Fixture bootstrap: Glaukos West's government directed by Ada.
	entt::registry &registry = served.pSession->World().Registry();
	const Manifest::World::Region &region = registry.get<Manifest::World::Region>(
	    services.identities.Require(Manifest::World::Kind::Region, "RegionGlaukosWest"));
	registry
	    .get<Manifest::World::Organisation>(
	        services.identities.Require(Manifest::World::Kind::Organisation, region.governorId))
	    .principalId = "Ada";
	const int rate = region.wageTaxBps;
	const auto west = [&]
	{
		const auto &regions = model.Snapshot().regions;
		return std::ranges::find(regions, "RegionGlaukosWest", &Manifest::Query::RegionView::regionId);
	};
	REQUIRE(until([&] { return west() != model.Snapshot().regions.end() && west()->treasury; }));
	model.AdjustWage("RegionGlaukosWest", 1'000);
	model.AdjustTax("RegionGlaukosWest", 1);
	REQUIRE(model.ApplyRegion("RegionGlaukosWest").status == Receipt::Status::Queued);
	REQUIRE(until([&] { return !model.Waiting(); }));
	CHECK(model.LastResult() == Result::RateTooHigh);
	CHECK(region.wageTaxBps == rate + 100);
}


TEST_CASE(
    "The client's model sets a gate's fare and a public venue's fees, and shows a refusal's reason")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "stargates"});
	Jettison::Sim::SimWorld &world = session->World();
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*session);
	ClientModel model{world, services};
	REQUIRE(Answer(model, world, model.Provision("Ada", "Ada Co", "Kestrel")) == Result::Succeeded);
	CHECK(model.View().gates.empty());

	// Fixture bootstrap: the port authority, which runs Alba's gates and highports, directed by Ada.
	entt::registry &registry = world.Registry();
	registry
	    .get<Manifest::World::Organisation>(services.identities.Find(
	        Manifest::World::Kind::Organisation, "OrganisationAlbaPortAuthority"))
	    .principalId = "Ada";
	model.Refresh();
	const auto gate =
	    std::ranges::find(model.View().gates, "GatePhestosKeleos", &Manifest::Client::GateRow::gateId);
	REQUIRE(gate != model.View().gates.end());
	CHECK(gate->farePercent == 100);
	model.AdjustFare("GatePhestosKeleos", 2);
	model.Refresh();
	CHECK(
	    std::ranges::find(model.View().gates, "GatePhestosKeleos", &Manifest::Client::GateRow::gateId)
	        ->edited);
	CHECK(Answer(model, world, model.ApplyFare("GatePhestosKeleos")) == Result::Succeeded);
	CHECK(
	    std::ranges::find(
	        model.Snapshot().gates, "GatePhestosKeleos", &Manifest::World::GateFare::gateId)
	        ->scaleBps == 12'000);

	// Kaupangr is public: its fees are its owner's, its terms not.
	const auto kaupangr =
	    std::ranges::find(model.View().venues, "VenueKaupangr", &Manifest::Client::VenueRow::venueId);
	REQUIRE(kaupangr != model.View().venues.end());
	CHECK_FALSE(kaupangr->bookable);
	const std::int64_t arrears = kaupangr->arrearsPercent;
	CHECK(kaupangr->handlingBps == 50);
	CHECK(kaupangr->haulBps == 100);
	model.AdjustVenue("VenueKaupangr", "arrears", 1);

	// What it takes of goods' worth goes by half a percent, within the tuning's bounds (L49).
	model.AdjustVenue("VenueKaupangr", "handling", 100);
	model.AdjustVenue("VenueKaupangr", "haul", -100);
	CHECK(Answer(model, world, model.ApplyVenue("VenueKaupangr")) == Result::Succeeded);
	const auto posted =
	    std::ranges::find(model.View().venues, "VenueKaupangr", &Manifest::Client::VenueRow::venueId);
	CHECK(posted->arrearsPercent == arrears + 1);
	CHECK(posted->handlingBps == 500);
	CHECK(posted->haulBps == 50);
	model.Deny("VenueKaupangr", "Company1", true);
	CHECK(Answer(model, world, model.ApplyVenue("VenueKaupangr")) == Result::NotBookable);
}


TEST_CASE("The client's model buys another market's report at the price its screen shows")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Jettison::Sim::SimWorld &world = session->World();
	ClientModel model{world, Manifest::Host::HostedServices(*session)};
	CHECK(Answer(model, world, model.Provision("Ada", "Ada Co", "Kestrel")) == Result::Succeeded);
	const Manifest::Client::Screen &view = model.View();
	const auto report = [&](std::string_view venue)
	{
		const auto found =
		    std::ranges::find(view.reports, venue, &Manifest::Client::ReportRow::venueId);
		REQUIRE(found != view.reports.end());
		return *found;
	};

	// Every venue but the one the ship is docked at, which it reads live.
	CHECK_FALSE(
	    std::ranges::any_of(
	        view.reports,
	        [&](const Manifest::Client::ReportRow &row) { return row.venueId == view.venueId; }));
	CHECK_FALSE(report("VenueBreidablik").bought);
	CHECK(view.reportPrice == 500);

	// Bought, it is the player's report, as fresh as the step it was bought in, for the price.
	const std::int64_t credits = view.credits;
	CHECK(Answer(model, world, model.BuyReport("VenueBreidablik")) == Result::Succeeded);
	CHECK(view.credits == credits - view.reportPrice);
	CHECK(report("VenueBreidablik").bought);
	CHECK(report("VenueBreidablik").ageMinutes == 0);

	// Its goods are listed with the purchase, and any other venue's when asked for.
	CHECK(view.readId == "VenueBreidablik");
	CHECK_FALSE(view.readGoods.empty());
	model.ReadReport("VenueAndvari");
	model.Refresh();
	CHECK(view.readId == "VenueAndvari");
	CHECK_FALSE(view.readGoods.empty());

	// Not where the ship is docked.
	CHECK(Answer(model, world, model.BuyReport(view.venueId)) == Result::AlreadyThere);
	CHECK(view.credits == credits - view.reportPrice);
}


TEST_CASE("The client's model refuses an action with nothing to act on before it is sent")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	ClientModel model{session->World(), Manifest::Host::HostedServices(*session)};
	CHECK(model.Buy("ItemFurs").status == Receipt::Status::Refused);
	CHECK(model.LastResult() == Result::NotDocked);
	CHECK(model.Travel("VenueBreidablik").status == Receipt::Status::Refused);
	CHECK(model.LastResult() == Result::UnknownTarget);
	CHECK_FALSE(model.UnderWay());
	CHECK(model.BuyReport("VenueBreidablik").status == Receipt::Status::Refused);
	CHECK(model.LastResult() == Result::UnknownTarget);

	// A name the world does not have sends nothing it admits.
	model.SetPrincipal("Nobody");
	CHECK_FALSE(model.View().provisioned);
	CHECK(model.Cancel("Order1").status == Receipt::Status::Refused);
	CHECK(model.LastResult() == Result::NotAuthorised);
}


TEST_CASE("The client's model plays on a server: the player founds their company and buys a tote")
{
	Served served{"trading"};
	const std::unique_ptr<Manifest::Remote::Client> pRemote = served.Dial(served.ada);
	ClientModel model{*pRemote};
	CHECK(model.View().connected);

	// Before the welcome nothing is sent.
	CHECK(model.Provision("Ada", "Ada Freight", "Kestrel").status == Receipt::Status::Refused);
	CHECK(model.LastResult() == Result::NotAuthorised);

	// Both ends polled and the server's world stepped, as its loop does, until it holds.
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
	REQUIRE(until([&] { return model.Principal() == "Ada"; }));

	// The principal is the token's, whatever the start screen names; the ship's name crosses the
	// network as it was typed, a Japanese one included.
	CHECK(model.Provision("Someone", "Ada Freight", "暁丸").status == Receipt::Status::Queued);
	REQUIRE(until([&] { return !model.Waiting(); }));
	CHECK(model.LastResult() == Result::Succeeded);
	REQUIRE(until([&] { return model.View().provisioned; }));
	CHECK(model.View().companyName == "Ada Freight");
	REQUIRE(model.View().ships.size() == 1);
	CHECK(model.View().ships.front().displayName == "暁丸");
	CHECK(model.View().venueId == "VenueKaupangr");
	CHECK(model.Provision("Ada", "Again", "Kestrel").status == Receipt::Status::Refused);
	CHECK(model.LastResult() == Result::AlreadyProvisioned);

	// A tote bought at the ask is held once a snapshot holds it; the server steps its own world.
	const auto furs = [&model]
	{
		const auto &goods = model.View().goods;
		const auto good = std::ranges::find(goods, "ItemFurs", &Manifest::Client::GoodRow::itemId);
		return good == goods.end() ? Manifest::Client::GoodRow{} : *good;
	};
	CHECK(furs().askRaw > 0);
	CHECK(model.Buy("ItemFurs").status == Receipt::Status::Queued);
	REQUIRE(until([&] { return !model.Waiting(); }));
	CHECK(model.LastResult() == Result::Succeeded);
	CHECK(until([&] { return furs().held == 1; }));
	CHECK(model.FastForward(std::chrono::seconds{1}) == 0);
	CHECK_FALSE(model.Closed());

	// The server gone, the closing says why and nothing more is sent.
	served.pServer.reset();
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{5};
	while (!model.Closed() && std::chrono::steady_clock::now() < deadline)
		model.Refresh();
	CHECK(model.Closed() == Jettison::Net::Reason::Shutdown);
	CHECK(model.Buy("ItemFurs").status == Receipt::Status::Refused);
	CHECK(model.LastResult() == Result::NotAuthorised);
}


TEST_CASE("An admin's client model runs the account commands; a player's has no admin panel")
{
	Served served{"trading"};
	using Manifest::Command::ActorKind;
	Manifest::Remote::WriteTokens(
	    served.tokens.Path(),
	    {{{Jettison::Net::DigestToken(served.ada), ActorKind::Principal, "Ada", "ada@example.org",
	       Manifest::Remote::Role::Admin},
	      {Jettison::Net::DigestToken(served.bea), ActorKind::Principal, "Bea", "bea@example.org"}}});
	served.pServer = std::make_unique<Manifest::Remote::Server>(
	    *served.pSession, served.tokens.Path(), served.keyFile.Path());
	const auto pAdmin = served.Dial(served.ada);
	const auto pPlayer = served.Dial(served.bea);
	ClientModel admin{*pAdmin};
	ClientModel player{*pPlayer};
	const auto until = [&](auto done)
	{
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
		while (!done() && std::chrono::steady_clock::now() < deadline)
		{
			served.pServer->Poll(std::chrono::milliseconds{1});
			admin.Refresh();
			player.Refresh();
		}
		return done();
	};
	REQUIRE(until([&] { return admin.Principal() == "Ada" && player.Principal() == "Bea"; }));
	CHECK(admin.View().admin);
	CHECK_FALSE(player.View().admin);

	// The accounts listed; one made, its token shown once; a player locked out.
	admin.Accounts("list");
	REQUIRE(until([&] { return admin.View().accounts.size() == 2; }));
	CHECK(
	    admin.View().accounts.at(1) ==
	    Manifest::Client::AccountRow{"Bea", "bea@example.org", "player", false, true});
	admin.Accounts("issue", "Cyd", "cyd@example.org");

	// One at a time: a refresh pressed before the answer is not sent, and so never replaces it.
	CHECK(admin.View().accountBusy);
	admin.Accounts("list");
	for (int poll = 0; poll < 5; ++poll)
		served.pServer->Poll(std::chrono::milliseconds{5});
	REQUIRE(until([&] { return admin.View().accounts.size() == 3; }));
	CHECK_FALSE(admin.View().accountBusy);
	const std::string token = admin.View().issuedToken;
	CHECK(token.size() == 64);
	admin.Accounts("lock", "Bea");
	REQUIRE(until([&] { return admin.View().accounts.at(1).locked; }));

	// The token stays through other commands' answers until it is dismissed.
	CHECK(admin.View().issuedToken == token);
	admin.DismissToken();

	// Never an admin's own account.
	admin.Accounts("lock", "Ada");
	CHECK(until([&] { return !admin.View().accountStatus.empty(); }));
	CHECK(admin.View().issuedToken.empty());

	// One whose connection closes before its answer is said to be unanswered.
	admin.Accounts("lock", "Cyd");
	CHECK(admin.View().accountBusy);
	served.pServer.reset();
	served.pServer = std::make_unique<Manifest::Remote::Server>(
	    *served.pSession, served.tokens.Path(), served.keyFile.Path());
	CHECK(until([&] { return admin.View().accountUnanswered; }));
	CHECK_FALSE(admin.View().accountBusy);
	CHECK(admin.View().accountStatus.empty());

	// A player's commands are not sent.
	player.Accounts("list");
	CHECK(player.View().accounts.empty());
}


TEST_CASE("The client's model is refused a server whose world content is not the client's")
{
	Served served{"trading"};

	// The client's content is the compressed copy, its game mode's cruise taken out.
	const CompressedContent content;
	Manifest::Remote::Client remote = served.Connect(served.ada);
	remote.Hold(Manifest::Host::DescribeContent({content.Path(), {}, "trading"}));
	ClientModel model{remote};
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{5};
	while (!model.Closed() && std::chrono::steady_clock::now() < deadline)
	{
		served.pServer->Poll(std::chrono::milliseconds{1});
		model.Refresh();
	}
	CHECK(
	    model.Refused() ==
	    "This client's 'manifest' 0.0.1 is not the server's: its world content differs");
	CHECK(model.Closed() == Jettison::Net::Reason::Closed);
	CHECK(model.Principal().empty());
	CHECK(model.Provision("Ada", "Ada Freight", "Kestrel").status == Receipt::Status::Refused);
	CHECK(model.LastResult() == Result::NotAuthorised);
}

TEST_CASE("The client's model reconnects to a server restarted on its port and resends what it kept")
{
	using Manifest::Command::ActorKind;
	Served served{"trading"};
	const std::uint16_t port = served.pServer->Port();

	// On the port it had, which a restarted server takes again.
	const auto dial = [&]
	{
		auto pRemote = std::make_unique<Manifest::Remote::Client>(
		    "127.0.0.1", port, served.key.publicKey, served.ada);
		pRemote->Hold(served.content);
		return pRemote;
	};
	const std::unique_ptr<Manifest::Remote::Client> pFirst = dial();
	ClientModel model{*pFirst, dial};

	// Both ends polled, and the server's world stepped as its loop does unless the step is held back,
	// until it holds.
	const auto until = [&](auto done, bool step = true)
	{
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{15};
		while (!done() && std::chrono::steady_clock::now() < deadline)
		{
			if (served.pServer)
			{
				served.pServer->Poll(std::chrono::milliseconds{1});
				if (step)
					served.Step();
			}
			model.Refresh();
		}
		return done();
	};
	REQUIRE(until([&] { return model.Principal() == "Ada"; }));

	// A request the server refuses is dropped, not kept: Ada has no company yet. Its sequence is the
	// founding's.
	CHECK(model.Cancel("Order1").status == Receipt::Status::Queued);
	CHECK(model.Kept() == std::vector<std::uint64_t>{1});
	REQUIRE(until([&] { return !model.Waiting(); }));
	CHECK(model.LastResult() == Result::NotAuthorised);
	CHECK(model.Kept().empty());
	CHECK(model.Provision("Ada", "Ada Freight", "Kestrel").status == Receipt::Status::Queued);
	REQUIRE(until([&] { return model.View().provisioned && !model.Waiting(); }));
	CHECK(model.LastResult() == Result::Succeeded);

	// A tote bought at the ask, admitted and run by a step whose completion the client never hears.
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*served.pSession);
	const Manifest::Command::Actor ada{ActorKind::Principal, "Ada"};
	REQUIRE(services.requests.NextSequence(ada) == 2);
	CHECK(model.Buy("ItemFurs").status == Receipt::Status::Queued);
	CHECK(model.Kept() == std::vector<std::uint64_t>{2});
	REQUIRE(until([&] { return services.requests.NextSequence(ada) == 3; }, false));
	served.pSession->World().Step();
	const auto company = [&]
	{
		return Manifest::Query::Observe(served.pSession->World(), services.identities, ada)
		    .companies.at(0);
	};
	const auto held = [](const Manifest::Query::CompanyView &view)
	{
		std::uint64_t totes = 0;
		for (const Manifest::World::Holding &holding : view.holdings)
			if (holding.itemId == "ItemFurs")
				totes += holding.available + holding.reserved;
		return totes;
	};
	const Manifest::Query::CompanyView bought = company();
	const std::uint64_t heldThen = held(bought);
	CHECK(heldThen + bought.orders.size() == 1);
	served.pServer.reset();
	REQUIRE(until([&] { return model.Reconnecting(); }));
	CHECK(model.Waiting());
	CHECK_FALSE(model.LastResult());

	// One made while the connection is lost is kept, and sent once it is back.
	CHECK(model.SetRefuel(true).status == Receipt::Status::Queued);
	CHECK(model.Kept() == std::vector<std::uint64_t>{2, 3});
	served.pServer = std::make_unique<Manifest::Remote::Server>(
	    *served.pSession, served.tokens.Path(), served.keyFile.Path(),
	    Manifest::Remote::ServerSettings{.port = port});
	REQUIRE(until([&] { return !model.Reconnecting() && model.Kept().empty(); }));
	CHECK(model.Connection() != pFirst.get());
	CHECK(model.LastResult() == Result::Succeeded);
	CHECK_FALSE(model.Closed());

	// The buy ran once: what it bought held once, its credits paid once, and the ledger at the request
	// after the refuelling, the refused one never sent again.
	CHECK(held(company()) == heldThen);
	CHECK(company().orders.size() == bought.orders.size());
	CHECK(company().credits == bought.credits);
	CHECK(services.requests.NextSequence(ada) == 4);

	// A server that no longer takes the token is not dialled again: the closing says why, and nothing
	// more is sent.
	served.pServer.reset();
	const Manifest::Test::TempFile others{"", ".tokens.yaml"};
	Manifest::Remote::WriteTokens(
	    others.Path(),
	    {{{Jettison::Net::DigestToken(Jettison::Net::GenerateToken()), ActorKind::Principal, "Bo"}}});
	served.pServer = std::make_unique<Manifest::Remote::Server>(
	    *served.pSession, others.Path(), served.keyFile.Path(),
	    Manifest::Remote::ServerSettings{.port = port});
	REQUIRE(until([&] { return model.Closed() == Jettison::Net::Reason::BadCredential; }));
	CHECK_FALSE(model.Reconnecting());
	CHECK(model.Buy("ItemFurs").status == Receipt::Status::Refused);
	CHECK(model.LastResult() == Result::NotAuthorised);
}


namespace
{
// What the readout checks: the distance to a berth within the tolerance of the pilot's holding the ship
// over it, an elevation steeper than this many degrees down, a speed under a quarter of a metre a
// second, and a ship on its pad within a metre of where it rests.
constexpr double kReadoutTolerance = 0.05;
constexpr std::int64_t kLookingDown = 80;
constexpr double kStillSpeed = 0.25;
constexpr double kRestingDistance = 1.0;

// A test pilot: flight-assist demands in the ship's axes that bring it to a point in its frame and
// hold it there, each axis no faster than the ship can stop in the way left, in the 127ths the
// client sends. Sent when they change and at least once a second, which keeps the helm's lease.
class Pilot
{
  public:
	Pilot(ClientModel &model, Jettison::Sim::SimWorld &world, entt::entity ship)
	    : m_model{model}, m_world{world}, m_ship{ship}
	{
	}

	// Where the pilot makes for, each step: a point in a station's axes moves with it round its planet.
	using Point = std::function<glm::dvec3()>;

	// The demands towards the point for the ship in the world, and how far off it the ship is.
	static std::pair<std::array<std::int8_t, 3>, double> Demand(
	    const entt::registry &registry, entt::entity ship, const glm::dvec3 &point)
	{
		const Jettison::Sim::Transform &at = registry.get<Jettison::Sim::Transform>(ship);
		const double most = registry.get<Jettison::Physics::Handling>(ship).maxSpeed;
		const glm::dvec3 off = glm::conjugate(at.orientation) * (point - at.position);
		std::array<std::int8_t, 3> linear{};
		for (glm::length_t axis = 0; axis < off.length(); ++axis)
		{
			const double away = std::abs(off[axis]);
			const double speed = std::min({most, std::sqrt(2.0 * kBraking * away), kGain * away});
			linear[static_cast<std::size_t>(axis)] =
			    static_cast<std::int8_t>(std::copysign(std::round(speed / most * kFull), off[axis]));
		}
		return {linear, glm::length(off)};
	}

	// One step flown towards the point: how far off it the ship was.
	double Toward(const Point &point)
	{
		const auto [linear, off] = Demand(m_world.Registry(), m_ship, point());
		Send(linear);
		m_world.Step();
		m_model.Refresh();
		return off;
	}

	// One step flown straight down the ship's own axis at the speed, whatever lies below.
	void Dive(double metresPerSecond)
	{
		const double most = m_world.Registry().get<Jettison::Physics::Handling>(m_ship).maxSpeed;
		Send({0, static_cast<std::int8_t>(-std::round(metresPerSecond / most * kFull)), 0});
		m_world.Step();
		m_model.Refresh();
	}

	// Flown to the point and stopped there, within the steps: whether it got there.
	bool To(const Point &point, std::uint64_t steps = kMostSteps)
	{
		for (std::uint64_t step = 0; step < steps; ++step)
			if (Toward(point) < kThere && Speed() < kStill)
				return true;
		return false;
	}

	double Speed() const
	{
		return glm::length(m_world.Registry().get<Jettison::Physics::Velocity>(m_ship).linear);
	}

	// The demands sent when they change and at least once a second, which keeps the helm's lease.
	void Send(const std::array<std::int8_t, 3> &linear)
	{
		const std::uint64_t now = m_world.Clock().Step();
		if (linear != m_sent || now >= m_sentAt + kKeepAliveSteps)
		{
			(void)m_model.Fly({{}, linear, {}, true, "VenueKaupangr"});
			m_sent = linear;
			m_sentAt = now;
		}
	}

  private:
	// Two thirds of the least of the starter's thrusters' accelerations, in m/s², and how fast it is
	// let close on a point a metre off.
	static constexpr double kBraking = 10.0;
	static constexpr double kGain = 1.0;
	static constexpr double kFull = 127.0;
	static constexpr std::uint64_t kKeepAliveSteps = 60;
	static constexpr std::uint64_t kMostSteps = std::uint64_t{60} * 120;
	static constexpr double kThere = 1.0;
	static constexpr double kStill = 0.25;

	ClientModel &m_model;
	Jettison::Sim::SimWorld &m_world;
	entt::entity m_ship;
	std::array<std::int8_t, 3> m_sent{};
	std::uint64_t m_sentAt{0};
};


// The ship as a server streams it to its pilot at the world's step: its motion and its berth.
Manifest::Remote::Flight FlightOf(const Jettison::Sim::SimWorld &world, entt::entity ship)
{
	const entt::registry &registry = world.Registry();
	Manifest::Remote::Flight flight;
	flight.step = world.Clock().Step();
	flight.ship.transform = registry.get<Jettison::Sim::Transform>(ship);
	flight.ship.velocity = registry.get<Jettison::Physics::Velocity>(ship);
	flight.frame = registry.get<Jettison::Physics::LocalFrame>(ship).body;
	const auto &controls = registry.get<Jettison::Physics::FlightControls>(ship);
	flight.linear = controls.linear;
	flight.referenceVenueId = "VenueKaupangr";
	const auto &docking = registry.get<Jettison::Dock::Docking>(ship);
	const auto &berth = registry.get<Jettison::Dock::Berth>(docking.berth);
	flight.docking = {docking.stage, berth.number, docking.fly,  docking.feature,
	                  berth.state,   berth.lapses, berth.nearest};
	return flight;
}
} // namespace


TEST_CASE(
    "A test pilot takes the helm at Phestos, flies out past its reach and back, lands by hand, and "
    "pays for a hot-dog landing")
{
	const CompressedContent content;
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({content.Path(), {}, "trading"});
	Jettison::Sim::SimWorld &world = session->World();
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*session);
	ClientModel model{world, services};
	REQUIRE(Answer(model, world, model.Provision("Ada", "Ada Co", "Kestrel")) == Result::Succeeded);
	const entt::registry &registry = world.Registry();
	const entt::entity ship =
	    services.identities.Find(Manifest::World::Kind::Ship, model.View().ships.front().shipId);
	const entt::entity station = services.fleet.StationOf(registry, "VenueKaupangr");
	namespace Dock = Jettison::Dock;
	namespace Sim = Jettison::Sim;

	// Where the ship rests on its pad and which way is up from it, in the station's axes, which turn
	// with it as it goes round its planet; and the point over the pad a pilot comes down from.
	const auto stationAt = [&] { return registry.get<Sim::Transform>(station); };
	const Sim::Transform resting = registry.get<Sim::Transform>(ship);
	const glm::dquat toStation = glm::conjugate(stationAt().orientation);
	const glm::dvec3 rest = toStation * (resting.position - stationAt().position);
	const glm::dvec3 up = toStation * (resting.orientation * glm::dvec3{0.0, 1.0, 0.0});
	const auto over = [&](double metres) -> Pilot::Point
	{ return [&, metres] { return Sim::ToWorld(stationAt(), rest + up * metres); }; };
	const entt::entity left = registry.get<Dock::Docking>(ship).berth;

	// The helm taken on the pad, and the ship lifted off it.
	REQUIRE(Answer(model, world, model.Helm(true)) == Result::Succeeded);
	REQUIRE(Answer(model, world, model.Undock()) == Result::Succeeded);
	Pilot pilot{model, world, ship};
	const Pilot::Point lifted = over(Dock::kLiftHeight);
	for (int step = 0; step < 60 * 10 && registry.all_of<Dock::Docking>(ship); ++step)
		(void)pilot.Toward(lifted);
	REQUIRE_FALSE(registry.all_of<Dock::Docking>(ship));
	CHECK(model.View().ships.front().dockedAt.empty());

	// Out past the station's reach, straight up from the pad, and back to a point over it.
	const Manifest::Space::StarSystem &system = services.fleet.Content().systems.front();
	const int body = system.Find("VenueKaupangr");
	REQUIRE(body >= 0);
	const double reach =
	    Manifest::Space::CruiseTravel::ArrivalDistance(system.bodies[static_cast<std::size_t>(body)]) +
	    Manifest::Space::CruiseTravel::kStationReach;
	const auto fromStation = [&]
	{
		return glm::distance(
		    registry.get<Sim::Transform>(ship).position,
		    registry.get<Sim::Transform>(station).position);
	};
	const Pilot::Point out = over(reach);
	CHECK(pilot.To(out));
	CHECK(fromStation() > reach);
	CHECK(model.FastForward(std::chrono::seconds{1}) == 0);
	constexpr double kOver = 200.0;
	CHECK(pilot.To(over(kOver)));
	CHECK(fromStation() < reach);

	// Asked for a pad by Travel, within reach: an approach by hand, the pad the pilot's to land on.
	REQUIRE(Answer(model, world, model.Travel("VenueKaupangr")) == Result::Succeeded);
	for (int step = 0; step < 60 && model.View().ships.front().leg != "Arriving"; ++step)
		(void)pilot.Toward(over(kOver));
	REQUIRE(model.View().ships.front().leg == "Arriving");
	CHECK(registry.get<Dock::Docking>(ship).berth == left);
	CHECK_FALSE(registry.get<Dock::Docking>(ship).fly);
	CHECK(pilot.To(over(kOver)));

	// The HUD's readout holds the berth it is to land on: kOver metres above it, so straight below the
	// ship, against the station it set out from, and none of the clamp's limits met but the angles.
	const Manifest::Client::HelmReadout &readout = model.Readout();
	CHECK_FALSE(readout.hard);
	CHECK(readout.held);
	CHECK(readout.reference == "VenueKaupangr");
	REQUIRE(readout.berth);
	CHECK(readout.distance == doctest::Approx(kOver).epsilon(kReadoutTolerance));
	CHECK(readout.elevation < -kLookingDown);
	CHECK(readout.speed < kStillSpeed);
	CHECK_FALSE(readout.height.met);
	CHECK(readout.top.met);

	// Over the deck it is to land on, the height its underside is above it, still; with nothing fired
	// at rest, so nothing felt.
	const double kHalfHeight =
	    double{
	        services.fleet.Docks().FindVehicle(registry.get<Dock::Vehicle>(ship).definition)->height} /
	    2.0;
	REQUIRE(readout.over);
	CHECK(readout.above == doctest::Approx(kOver).epsilon(kReadoutTolerance));
	CHECK(std::abs(readout.sinking) < kStillSpeed);
	CHECK_FALSE(readout.low);
	CHECK(readout.flown);

	// Down onto it, and clamped.
	const Pilot::Point onIt = over(0.0);
	double near = kOver;
	bool warnedNear = false;
	double lowest = kOver;
	for (int step = 0; step < 60 * 120 && registry.all_of<Dock::Docking>(ship) &&
	                   registry.get<Dock::Docking>(ship).stage != Dock::Stage::Docked;
	     ++step)
	{
		near = pilot.Toward(onIt);
		warnedNear = warnedNear || (near < 1.0 && readout.hard);
		if (readout.over && readout.low && readout.above > 1.0)
		{
			// The height agrees with the berth's, and both close on it at the rate the ship comes down.
			lowest = readout.above;
			CHECK(readout.above == doctest::Approx(readout.height.value).epsilon(0.05));
			CHECK(readout.sinking == doctest::Approx(readout.approach).epsilon(0.1));
		}
	}
	CHECK_FALSE(warnedNear);
	CHECK(lowest < 2.0);
	REQUIRE(registry.get<Dock::Docking>(ship).stage == Dock::Stage::Docked);
	world.Step();
	model.Refresh();
	CHECK(model.View().ships.front().leg == "Arrived");
	CHECK(model.View().ships.front().dockedAt == "VenueKaupangr");

	// Clamped, every limit is met.
	REQUIRE(readout.berth);
	CHECK(readout.across.met);
	CHECK(readout.height.met);
	CHECK(readout.top.met);
	CHECK(readout.nose.met);
	CHECK(readout.closing.met);

	// Clamped, it is over nothing, and flown by nothing to be felt, whatever its pilot asks.
	pilot.Dive(1.0);
	CHECK_FALSE(readout.over);
	CHECK_FALSE(readout.flown);
	CHECK_FALSE(readout.felt);

	// A gentle landing costs nothing.
	CHECK_FALSE(registry.all_of<Manifest::World::Damage>(ship));
	CHECK_FALSE(registry.all_of<Manifest::World::Arrears>(ship));
	CHECK_FALSE(readout.contact);
	CHECK(readout.owed == 0);

	// Lifted again and asked for the pad, the pilot dives at it at 6 m/s: the hull's bill, 16,000 at
	// the starter's 20 tonnes, is the ship's arrears at Phestos.
	REQUIRE(Answer(model, world, model.Undock()) == Result::Succeeded);
	for (int step = 0; step < 60 * 10 && registry.all_of<Dock::Docking>(ship); ++step)
		(void)pilot.Toward(lifted);
	REQUIRE_FALSE(registry.all_of<Dock::Docking>(ship));
	REQUIRE(Answer(model, world, model.Travel("VenueKaupangr")) == Result::Succeeded);
	for (int step = 0; step < 60 && model.View().ships.front().leg != "Arriving"; ++step)
		(void)pilot.Toward(lifted);
	REQUIRE(model.View().ships.front().leg == "Arriving");
	constexpr double kHotDogSpeed = 6.0;
	constexpr double kMidDive = 3.0;
	// The hull's contact at the pad, the one that clamps it, is the step the bill is made in, and a
	// ship docked has it as arrears at once.
	Manifest::Client::HelmReadout warned;
	std::optional<Manifest::Remote::Flight> flight;
	for (int step = 0; step < 60 * 30 && !registry.all_of<Manifest::World::Arrears>(ship); ++step)
	{
		pilot.Dive(kHotDogSpeed);
		// Until the contact, which slows the ship over a step or two before it is clamped.
		if (!readout.hard || readout.contact)
			continue;
		warned = readout;
		CHECK(readout.descent == readout.sinking);
		if (readout.descent > kHotDogSpeed - 0.5 && readout.distance > kMidDive)
			flight = FlightOf(world, ship);
	}
	REQUIRE(registry.all_of<Manifest::World::Arrears>(ship));
	REQUIRE(registry.get<Dock::Docking>(ship).stage == Dock::Stage::Docked);
	model.Refresh();
	CHECK(model.View().ships.front().dockedAt == "VenueKaupangr");
	CHECK_FALSE(registry.all_of<Manifest::World::Damage>(ship));
	const std::int64_t owed = registry.get<Manifest::World::Arrears>(ship).owed;
	CHECK(owed == doctest::Approx(16'000).epsilon(0.1));

	// It was warned of what the contact would cost on the way down, and is told what it did, and what
	// it owes before it leaves; the contact no longer, after a while.
	CHECK(warned.descent == doctest::Approx(kHotDogSpeed).epsilon(0.1));
	CHECK(warned.estimate == doctest::Approx(16'000).epsilon(0.1));
	CHECK_FALSE(readout.hard);
	REQUIRE(readout.contact);
	CHECK(readout.contactSpeed == doctest::Approx(kHotDogSpeed).epsilon(0.05));
	CHECK(readout.contactBill == owed);
	CHECK(readout.owed == owed);
	CHECK(readout.repairs == 0);

	// A server's client reads the same warning from the ship it predicts.
	REQUIRE(flight);
	Manifest::Client::Prediction predicted{
	    services.fleet.Content(), *flight, model.View().ships.front().hullId, model.View().companyId};
	predicted.Take(*flight);
	predicted.Step();
	const Manifest::Client::HelmReadout streamed = Manifest::Client::ReadHelm(
	    predicted.World(), predicted.Fleet(), predicted.Ship(), predicted.Station());
	CHECK(streamed.hard);
	CHECK(streamed.descent == doctest::Approx(warned.descent).epsilon(0.1));
	CHECK(streamed.estimate == doctest::Approx(16'000).epsilon(0.1));
	CHECK(streamed.over);
	CHECK(streamed.above == doctest::Approx(streamed.height.value).epsilon(0.05));

	// And is stopped by the pads' light poles there, as on the server: flown at one at 6 m/s from 8 m
	// off.
	const Dock::PlatformLayout &layout = *predicted.Fleet().Docks().FindLayout("highport");
	const Manifest::Content::PadPole pole =
	    Manifest::Content::PadPoles(layout, predicted.Fleet().Docks().DefinedBerthClasses()).front();
	Manifest::Client::Prediction struck{
	    services.fleet.Content(), *flight, model.View().ships.front().hullId, model.View().companyId};
	struck.Take(*flight);
	struck.Step();
	const entt::registry &after = struck.World().Registry();
	const Sim::Transform stood = after.get<Sim::Transform>(struck.Station());
	const glm::dvec3 back =
	    glm::normalize(layout.berths.at(pole.berth).position - pole.foot) * glm::dvec3{1.0, 0.0, 1.0};
	Manifest::Remote::Flight flown = *flight;
	flown.step = struck.World().Clock().Step();
	flown.docking.reset();
	flown.linear = {};
	flown.assist = false;
	flown.ship.transform = {Sim::ToWorld(stood, pole.box.centre + back * 8.0), stood.orientation};
	flown.ship.velocity = {glm::vec3{stood.orientation * back * -6.0}, {}};
	struck.Take(flown);
	for (int step = 0; step < 180; ++step)
		struck.Step();
	CHECK(
	    glm::dot(
	        Sim::ToLocal(
	            after.get<Sim::Transform>(struck.Station()),
	            after.get<Sim::Transform>(struck.Ship()).position) -
	            pole.box.centre,
	        back) > 0.0);

	// Over a ship the server streams, which is not in that world, it reads the height over that.
	const entt::registry &held = predicted.World().Registry();
	const auto &flownAt = held.get<Sim::Transform>(predicted.Ship());
	constexpr double kBetween = 2.5;
	Manifest::Remote::ShipMotion under;
	under.shipId = "Under";
	under.hull = registry.get<Dock::Vehicle>(ship).definition;
	const glm::dvec3 below =
	    flownAt.position - flownAt.orientation * glm::dvec3{0.0, 2.0 * kHalfHeight + kBetween, 0.0};
	const auto onStation = [&]
	{
		const auto &station = held.get<Sim::Transform>(predicted.Station());
		under.transform = {
		    Sim::ToLocal(station, below), glm::conjugate(station.orientation) * flownAt.orientation};
	};
	onStation();
	under.velocity.linear = held.get<Jettison::Physics::Velocity>(predicted.Ship()).linear;
	const Manifest::Client::HelmReadout above = Manifest::Client::ReadHelm(
	    predicted.World(), predicted.Fleet(), predicted.Ship(), predicted.Station(), {&under, 1});
	REQUIRE(above.over);
	CHECK(above.above == doctest::Approx(kBetween).epsilon(0.01));
	CHECK(above.above < streamed.above);
	CHECK(std::abs(above.sinking) < 0.01);
	CHECK_FALSE(above.hard);

	// The streamed ship is placed on the station wherever that is and however it is turned; with no
	// station it has no place.
	auto &moved = predicted.World().Registry().get<Sim::Transform>(predicted.Station());
	moved.position += glm::dvec3{4.0e7, -3.0e6, 2.0e7};
	moved.orientation = glm::angleAxis(2.0, glm::normalize(glm::dvec3{1.0, 2.0, -3.0}));
	onStation();
	const Manifest::Client::HelmReadout turned = Manifest::Client::ReadHelm(
	    predicted.World(), predicted.Fleet(), predicted.Ship(), predicted.Station(), {&under, 1});
	CHECK(turned.above == doctest::Approx(kBetween).epsilon(0.01));
	CHECK(std::abs(turned.sinking) < 0.01);
	under.transform = {below, flownAt.orientation};
	const Manifest::Client::HelmReadout adrift = Manifest::Client::ReadHelm(
	    predicted.World(), predicted.Fleet(), predicted.Ship(), entt::null, {&under, 1});
	CHECK(adrift.above == streamed.above);
	for (int step = 0; step < 60 * (Manifest::Client::kContactShownSeconds + 1.0); ++step)
		pilot.Dive(0.0);
	CHECK_FALSE(readout.contact);
	CHECK(readout.owed >= owed);
	CHECK(Answer(model, world, model.Helm(false)) == Result::Succeeded);
	CHECK_FALSE(model.AtHelm());
	CHECK_FALSE(model.Readout().held);
}


TEST_CASE(
    "The helm reads its thrust as the pilot feels it, and the height over a deck, a ship and nothing")
{
	const CompressedContent content;
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({content.Path(), {}, "trading"});
	Jettison::Sim::SimWorld &world = session->World();
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*session);
	ClientModel other{world, services};
	REQUIRE(Answer(other, world, other.Provision("Bea", "Bea Co", "Merlin")) == Result::Succeeded);
	ClientModel model{world, services};
	REQUIRE(Answer(model, world, model.Provision("Ada", "Ada Co", "Kestrel")) == Result::Succeeded);
	namespace Dock = Jettison::Dock;
	namespace Sim = Jettison::Sim;
	const entt::registry &registry = world.Registry();
	const auto shipOf = [&](const ClientModel &from)
	{ return services.identities.Find(Manifest::World::Kind::Ship, from.View().ships.front().shipId); };
	const entt::entity ship = shipOf(model);
	const entt::entity parked = shipOf(other);
	REQUIRE(ship != parked);
	const entt::entity station = services.fleet.StationOf(registry, "VenueKaupangr");
	const double height =
	    services.fleet.Docks().FindVehicle(registry.get<Dock::Vehicle>(ship).definition)->height;

	// A point that many metres over where a ship rests now, kept in the station's axes.
	const auto overShip = [&](entt::entity below, double metres, double aside = 0.0) -> Pilot::Point
	{
		const auto &stationAt = registry.get<Sim::Transform>(station);
		const auto &at = registry.get<Sim::Transform>(below);
		const glm::dvec3 place =
		    glm::conjugate(stationAt.orientation) *
		    (at.position + at.orientation * glm::dvec3{aside, metres, 0.0} - stationAt.position);
		return [&registry, station, place]
		{ return Sim::ToWorld(registry.get<Sim::Transform>(station), place); };
	};
	constexpr double kHigh = 40.0;
	constexpr double kAside = 2000.0;
	const Pilot::Point overPad = overShip(ship, kHigh);
	const Pilot::Point overParked = overShip(parked, kHigh);
	const Pilot::Point overNothing = overShip(ship, kHigh, kAside);
	REQUIRE(Answer(model, world, model.Helm(true)) == Result::Succeeded);
	REQUIRE(Answer(model, world, model.Undock()) == Result::Succeeded);
	const Manifest::Client::HelmReadout &readout = model.Readout();
	Pilot pilot{model, world, ship};
	for (int step = 0; step < 60 * 10 && registry.all_of<Dock::Docking>(ship); ++step)
		(void)pilot.Toward(overPad);
	REQUIRE(pilot.To(overPad));
	REQUIRE(readout.over);
	CHECK(readout.above == doctest::Approx(kHigh).epsilon(0.05));

	// Over the other's hull, it is that much nearer; off the deck's edge there is nothing to read.
	REQUIRE(pilot.To(overParked));
	REQUIRE(readout.over);
	CHECK(readout.above == doctest::Approx(kHigh - height).epsilon(0.05));
	REQUIRE(pilot.To(overNothing));
	CHECK_FALSE(readout.over);
	CHECK_FALSE(readout.hard);

	// Full ahead from still: all of that way's thrust, felt as a little over 3 g to the back; then up,
	// half as much, pressing down; then astern against its way, pressing forward.
	const auto burn = [&](const std::array<std::int8_t, 3> &linear)
	{
		for (int step = 0; step < 5; ++step)
		{
			pilot.Send(linear);
			world.Step();
			model.Refresh();
		}
	};
	burn({0, 0, -127});
	CHECK(readout.thrustAhead == 100);
	CHECK(readout.thrustUp == 0);
	CHECK(readout.felt);
	CHECK(readout.gravity == doctest::Approx(30.0 / 9.80665).epsilon(0.01));
	CHECK(readout.pressed == "back");
	burn({0, 0, 127});
	CHECK(readout.thrustAhead == -100);
	CHECK(readout.gravity == doctest::Approx(15.0 / 9.80665).epsilon(0.01));
	CHECK(readout.pressed == "forward");
	REQUIRE(pilot.To(overNothing));
	burn({0, 127, 0});
	CHECK(readout.thrustUp == 100);
	CHECK(readout.pressed == "down");
	REQUIRE(pilot.To(overNothing));
	burn({127, 0, 0});
	CHECK(readout.thrustRight == 100);
	CHECK(readout.pressed == "left");

	// Held still by its assist it fires nothing, whatever it did before.
	REQUIRE(pilot.To(overNothing));
	for (int step = 0; step < 60; ++step)
		burn({0, 0, 0});
	CHECK(readout.gravity == doctest::Approx(0.0));
	CHECK(readout.pressed.empty());
	CHECK(readout.thrustAhead == 0);

	// Its way and how fast it nears the station, by the world's axes and by where the station is.
	burn({0, 0, -127});
	const glm::dvec3 off =
	    registry.get<Sim::Transform>(station).position - registry.get<Sim::Transform>(ship).position;
	CHECK(glm::length(readout.drift) == doctest::Approx(readout.speed));
	CHECK(readout.approach == doctest::Approx(glm::dot(readout.drift, glm::normalize(off))));
}


TEST_CASE("An auto-dock leaves the helm to the docks, which fly the ship in, and a pilot takes it back")
{
	const CompressedContent content;
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({content.Path(), {}, "trading"});
	Jettison::Sim::SimWorld &world = session->World();
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*session);
	ClientModel model{world, services};
	REQUIRE(Answer(model, world, model.Provision("Ada", "Ada Co", "Kestrel")) == Result::Succeeded);
	const entt::registry &registry = world.Registry();
	const entt::entity ship =
	    services.identities.Find(Manifest::World::Kind::Ship, model.View().ships.front().shipId);
	namespace Dock = Jettison::Dock;

	// Away from the helm, and docked, there is nothing to auto-dock; with none under way, nothing to
	// take back.
	CHECK(model.AutoDock().status == Receipt::Status::Refused);
	CHECK(model.LastResult() == Result::NotAuthorised);
	REQUIRE(Answer(model, world, model.Helm(true)) == Result::Succeeded);
	CHECK(model.AutoDock().status == Receipt::Status::Refused);
	CHECK(model.LastResult() == Result::AlreadyThere);
	CHECK(model.TakeBack().status == Receipt::Status::Refused);
	CHECK(model.LastResult() == Result::NotAuthorised);

	// Lifted off the pad and held there, then handed to the docks: the helm left, the HUD kept.
	const auto lift = [&]
	{
		REQUIRE(Answer(model, world, model.Undock()) == Result::Succeeded);
		Pilot pilot{model, world, ship};
		const glm::dvec3 hold = registry.get<Jettison::Sim::Transform>(ship).position;
		for (int step = 0; step < 60 * 10 && registry.all_of<Dock::Docking>(ship); ++step)
			(void)pilot.Toward([&] { return hold; });
		REQUIRE_FALSE(registry.all_of<Dock::Docking>(ship));
	};
	lift();

	// A return the company cannot pay for leaves the pilot flying, the refusal shown.
	std::int64_t &balance = world.Registry()
	                            .get<Manifest::World::Account>(services.identities.Require(
	                                Manifest::World::Kind::CompanyAccount, model.View().companyId))
	                            .balance;
	const std::int64_t credits = std::exchange(balance, 0);
	REQUIRE(Answer(model, world, model.AutoDock()) == Result::InsufficientFunds);
	world.Step();
	model.Refresh();
	CHECK_FALSE(model.AutoDocking());
	CHECK(model.AtHelm());
	CHECK(model.LastResult() == Result::InsufficientFunds);
	balance = credits;

	// Paid for, the helm is left once the journey has started; asked again meanwhile, nothing is sent.
	REQUIRE(model.AutoDock().status == Receipt::Status::Queued);
	CHECK(model.AutoDock().status == Receipt::Status::Queued);
	CHECK_FALSE(model.AutoDocking());
	world.Step();
	model.Refresh();
	CHECK(model.LastResult() == Result::Succeeded);
	CHECK(model.AutoDocking());
	world.Step();
	model.Refresh();
	CHECK_FALSE(model.AtHelm());
	CHECK(model.Readout().held);
	CHECK(model.Readout().autoDocking);
	for (int step = 0; step < 60 && model.View().ships.front().leg != "Arriving"; ++step)
	{
		world.Step();
		model.Refresh();
	}
	REQUIRE(model.View().ships.front().leg == "Arriving");
	REQUIRE(registry.all_of<Dock::Docking>(ship));
	CHECK(registry.get<Dock::Docking>(ship).fly);

	// Taken back on the way in, the berth kept and the landing the pilot's again.
	// The way to take it stays until it is.
	const Receipt taken = model.TakeBack();
	CHECK(model.AutoDocking());
	REQUIRE(Answer(model, world, taken) == Result::Succeeded);
	CHECK_FALSE(model.AutoDocking());
	CHECK(model.AtHelm());
	CHECK_FALSE(model.Readout().autoDocking);
	REQUIRE(registry.all_of<Dock::Docking>(ship));
	CHECK_FALSE(registry.get<Dock::Docking>(ship).fly);

	// A model made over a world loaded with the ship in flight flies by the same station.
	ClientModel loaded{world, services};
	loaded.Restore(model.State());
	CHECK(loaded.Readout().reference == "VenueKaupangr");

	// Coming in already, an auto-dock needs only the helm, and the docks bring the ship to its pad.
	REQUIRE(Answer(model, world, model.AutoDock()) == Result::Succeeded);
	for (int step = 0; step < 60 * 300 && model.View().ships.front().dockedAt.empty(); ++step)
	{
		world.Step();
		model.Refresh();
	}
	CHECK(model.View().ships.front().dockedAt == "VenueKaupangr");
	CHECK_FALSE(model.AutoDocking());
	CHECK_FALSE(model.Readout().held);
}


TEST_CASE("A ship's hard contact and debt are read from a server's snapshot within what they can be")
{
	using Manifest::Client::HelmReadout;
	constexpr std::uint64_t kNow = 6'000;
	constexpr double kStep = 1.0 / 60.0;
	const auto read = [&](const Manifest::World::HardContact &contact)
	{
		Manifest::Query::ShipView ship;
		ship.contact = contact;
		HelmReadout readout;
		Manifest::Client::ReadHull(ship, kNow, kStep, readout);
		return readout;
	};
	CHECK(read({kNow - 60, 6.0, 16'000}).contact);
	CHECK(read({kNow - 60, 6.0, 16'000}).contactBill == 16'000);
	const double infinite = std::numeric_limits<double>::infinity();
	for (const Manifest::World::HardContact &none : std::vector<Manifest::World::HardContact>{
	         {kNow - 660, 6.0, 16'000},
	         {kNow + 1, 6.0, 16'000},
	         {kNow, std::numeric_limits<double>::quiet_NaN(), 16'000},
	         {kNow, infinite, 16'000},
	         {kNow, -1.0, 16'000},
	         {kNow, 6.0, -1}})
	{
		CAPTURE(none.step);
		CAPTURE(none.speed);
		CHECK(read(none) == HelmReadout{});
	}

	Manifest::Query::ShipView ship;
	ship.repairs = std::numeric_limits<std::int64_t>::min();
	ship.owed = -5;
	HelmReadout readout;
	Manifest::Client::ReadHull(ship, kNow, kStep, readout);
	CHECK(readout == HelmReadout{});
}


TEST_CASE("What a ship owes and its hard contact reach its own player over a connection, and no other")
{
	Served served{"trading"};
	served.ProvisionPlayers();
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*served.pSession);
	const std::unique_ptr<Manifest::Remote::Client> pAda = served.Dial(served.ada);
	const std::unique_ptr<Manifest::Remote::Client> pBea = served.Dial(served.bea);
	ClientModel ada{*pAda};
	ClientModel bea{*pBea};
	const auto until = [&](auto done)
	{
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
		while (!done() && std::chrono::steady_clock::now() < deadline)
		{
			// The world held at its step, which a fast loop would run past the contact's telling.
			served.pServer->Poll(std::chrono::milliseconds{1});
			served.pServer->Publish();
			ada.Refresh();
			bea.Refresh();
		}
		return done();
	};
	REQUIRE(until([&] { return !ada.View().ships.empty() && !bea.View().ships.empty(); }));
	entt::registry &registry = served.pSession->World().Registry();
	const entt::entity ship =
	    services.identities.Find(Manifest::World::Kind::Ship, ada.View().ships.front().shipId);
	registry.emplace<Manifest::World::Damage>(ship, 900);
	registry.emplace<Manifest::World::Arrears>(ship, 16'000);
	const std::uint64_t now = served.pSession->World().Clock().Step();
	registry.emplace<Manifest::World::HardContact>(ship, now, 6.0, 16'000);
	REQUIRE(until([&] { return ada.Readout().contact; }));
	const std::uint64_t told = ada.Snapshot().step;
	CHECK(ada.Readout().contactSpeed == 6.0);
	CHECK(ada.Readout().contactBill == 16'000);
	CHECK(ada.Readout().repairs == 900);
	CHECK(ada.Readout().owed >= 16'000);
	REQUIRE(until([&] { return bea.Snapshot().step >= told; }));
	CHECK(bea.Readout() == Manifest::Client::HelmReadout{});
	CHECK(bea.Snapshot().companies.size() == 1);
}


TEST_CASE("The helm sends the pilot's controls when they change and once a second, and no oftener")
{
	const CompressedContent content;
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({content.Path(), {}, "trading"});
	Jettison::Sim::SimWorld &world = session->World();
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*session);
	ClientModel model{world, services};
	REQUIRE(Answer(model, world, model.Provision("Ada", "Ada Co", "Kestrel")) == Result::Succeeded);
	CHECK_FALSE(model.AtHelm());
	CHECK_FALSE(model.Readout().held);
	REQUIRE(Answer(model, world, model.Helm(true)) == Result::Succeeded);
	CHECK(model.AtHelm());
	CHECK(model.Readout().held);
	CHECK(model.Readout().assist);

	// Docked, the ship holds its berth: it rests on it, every limit met.
	const Manifest::Client::HelmReadout &docked = model.Readout();
	CHECK(docked.reference == "VenueKaupangr");
	REQUIRE(docked.berth);
	CHECK(docked.distance < kRestingDistance);
	CHECK(docked.closing.met);

	// The first controls go at once, a Fly the screens do not wait on: the Helm's answer is still the
	// last, and the world has them from the next step.
	namespace Flight = Jettison::Physics;
	Flight::FlightControls ahead;
	ahead.linear.z = -1.0f;
	REQUIRE(model.Pilot(ahead));
	CHECK_FALSE(model.Waiting());
	CHECK(model.LastResult() == Result::Succeeded);
	CHECK_FALSE(model.Pilot(ahead));
	const entt::entity ship =
	    services.identities.Find(Manifest::World::Kind::Ship, model.View().ships.front().shipId);
	world.Step();
	model.Refresh();
	REQUIRE(world.Registry().try_get<Flight::FlightControls>(ship) != nullptr);
	CHECK(world.Registry().get<Flight::FlightControls>(ship).linear.z == doctest::Approx(-1.0));

	// The same controls are sent again once a second, which keeps the lease, and not between.
	const auto stepsFor = [&](double seconds)
	{
		return Jettison::Time::StepsFor(seconds, world.FixedStep(), Jettison::Time::StepRounding::Up)
		    .value();
	};
	const std::uint64_t keepAlive = stepsFor(Manifest::Client::kFlyKeepAliveSeconds);
	int sent = 0;
	// A step has passed since the first were sent.
	for (std::uint64_t step = 2; step <= 2 * keepAlive; ++step)
	{
		world.Step();
		model.Refresh();
		if (model.Pilot(ahead))
		{
			++sent;
			CHECK(step % keepAlive == 0);
		}
	}
	CHECK(sent == 2);
	CHECK(model.AtHelm());

	// A change goes at once if the last was long enough ago, and waits for the twentieth of a second
	// after one otherwise.
	Flight::FlightControls turn = ahead;
	turn.angular.y = 1.0f;
	turn.assist = false;
	CHECK_FALSE(model.Pilot(turn));
	const std::uint64_t least = stepsFor(Manifest::Client::kFlyLeastSeconds);
	for (std::uint64_t step = 1; step < least; ++step)
	{
		world.Step();
		model.Refresh();
		CHECK_FALSE(model.Pilot(turn));
	}
	world.Step();
	model.Refresh();
	CHECK(model.Pilot(turn));
	world.Step();
	model.Refresh();
	CHECK_FALSE(model.Readout().assist);
	CHECK(world.Registry().get<Flight::FlightControls>(ship).angular.y == doctest::Approx(1.0));
}


TEST_CASE(
    "A test pilot on a server 320 ms away, losing one Flight in twenty, flies off a berth, out and "
    "back and onto a berth, predicted and pulled back to the server's ship")
{
	using namespace std::chrono_literals;
	namespace Dock = Jettison::Dock;
	namespace Sim = Jettison::Sim;
	Served served{"trading"};

	// Bea's ship beside Ada's at Phestos, which Ada's Flights hold.
	served.ProvisionPlayers();

	// 150 ms each way, give or take 10: a round trip of up to 320 ms, one Flight in twenty lost.
	const auto dial = [&]
	{
		auto pClient = std::make_unique<Manifest::Remote::Client>(
		    "127.0.0.1", served.pServer->Port(), served.key.publicKey, served.ada,
		    Jettison::Net::SimulatedConditions{150ms, 10ms, 0.05, 7});
		pClient->Hold(served.content);
		return pClient;
	};
	const std::unique_ptr<Manifest::Remote::Client> pRemote = dial();
	ClientModel model{
	    *pRemote,
	    {},
	    [](std::string_view scenario)
	    { return Manifest::Host::Validate({MANIFEST_MOD_DIRECTORY, {}, std::string{scenario}}); }};

	// The server steps at its fixed step against the wall clock, as its loop does, waiting for no one;
	// the client refreshes and its pilot asks for the demands towards the point, each frame.
	Jettison::Sim::SimWorld &world = served.pSession->World();
	const entt::registry &registry = world.Registry();
	auto due = std::chrono::steady_clock::now();
	const auto stepDuration = std::chrono::duration_cast<std::chrono::steady_clock::duration>(
	    std::chrono::duration<double>{world.FixedStep()});
	ShownPrediction shown;
	const auto frame = [&]
	{
		served.pServer->Poll(0ms);
		for (; std::chrono::steady_clock::now() >= due; due += stepDuration)
			served.Step();
		model.Refresh();
		shown.Frame(model);
		std::this_thread::sleep_until(due);
	};
	const auto until = [&](const std::function<bool()> &done, std::chrono::seconds most)
	{
		const auto deadline = std::chrono::steady_clock::now() + most;
		while (!done() && std::chrono::steady_clock::now() < deadline)
			frame();
		return done();
	};
	const auto answered = [&]
	{
		REQUIRE(until([&] { return !model.Waiting(); }, 10s));
		return model.LastResult().value();
	};
	REQUIRE(until(
	    [&] { return !model.View().ships.empty() && !model.View().ships.front().dockedAt.empty(); },
	    10s));
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*served.pSession);
	const entt::entity ship =
	    services.identities.Find(Manifest::World::Kind::Ship, model.View().ships.front().shipId);
	const entt::entity station = services.fleet.StationOf(registry, "VenueKaupangr");

	// Where the ship rests on its pad and which way is up from it, in the station's axes, from the
	// server's world.
	const auto inStation = [](const Sim::Transform &frameOf, const glm::dvec3 &position)
	{ return glm::conjugate(frameOf.orientation) * (position - frameOf.position); };
	const Sim::Transform resting = registry.get<Sim::Transform>(ship);
	const glm::dvec3 rest = inStation(registry.get<Sim::Transform>(station), resting.position);
	const glm::dvec3 up = glm::conjugate(registry.get<Sim::Transform>(station).orientation) *
	                      (resting.orientation * glm::dvec3{0.0, 1.0, 0.0});

	// The helm taken: the Flights come, and the ship is predicted in a world of the station alone.
	REQUIRE(model.Helm(true).status == Receipt::Status::Queued);
	REQUIRE(answered() == Result::Succeeded);
	REQUIRE(until([&] { return model.Predicted() != nullptr; }, 5s));
	CHECK(model.AtHelm());
	// Asked for at each use: the model drops it when no Flight has come for a while, as on a machine
	// that stalls, and makes another at the next.
	const auto predicted = [&]() -> const Manifest::Client::Prediction &
	{
		REQUIRE(until([&] { return model.Predicted() != nullptr; }, 10s));
		return *model.Predicted();
	};
	const auto heard = [&]() -> std::optional<Dock::Stage>
	{
		const auto &docking = predicted().Newest().docking;
		return docking ? std::optional{docking->stage} : std::nullopt;
	};
	CHECK(predicted().World().Registry().view<Dock::Platform>().size() == 1);
	CHECK(heard() == Dock::Stage::Docked);
	CHECK_FALSE(predicted().Near().empty());

	// Flown towards a point over the pad in the predicted world, the station's axes there, by the
	// client's own Pilot, which sends what changes no oftener than twenty a second.
	const auto toward = [&](double metres)
	{
		const entt::registry &own = predicted().World().Registry();
		const Sim::Transform &at = own.get<Sim::Transform>(predicted().Station());
		const auto [linear, off] =
		    Pilot::Demand(own, predicted().Ship(), Sim::ToWorld(at, rest + up * metres));
		Jettison::Physics::FlightControls controls;
		controls.linear = glm::vec3{linear[0], linear[1], linear[2]} / 127.0f;
		(void)model.Pilot(controls);
		frame();
		return off;
	};
	const auto to = [&](double metres)
	{
		const auto deadline = std::chrono::steady_clock::now() + 60s;
		while (std::chrono::steady_clock::now() < deadline)
			if (toward(metres) < 1.0 && glm::length(
			                                predicted()
			                                    .World()
			                                    .Registry()
			                                    .get<Jettison::Physics::Velocity>(predicted().Ship())
			                                    .linear) < 0.25f)
				return true;
		return false;
	};

	// Off the berth: let go of the pad and lifted clear by the docks, hands off, then flown up from it.
	// The docks' lift is predicted: once the Flights show it, nothing is corrected (L84). A pilot's
	// controls would act on the server's ship in the lift at the step they land, a step or two late.
	REQUIRE(model.Undock().status == Receipt::Status::Queued);
	REQUIRE(answered() == Result::Succeeded);
	const auto deadline = std::chrono::steady_clock::now() + 20s;
	std::optional<std::uint64_t> lifting;
	std::uint64_t lifted = 0;
	while ((registry.all_of<Dock::Docking>(ship) || heard()) &&
	       std::chrono::steady_clock::now() < deadline)
	{
		frame();
		if (!lifting && heard() == Dock::Stage::Leaving)
			lifting = predicted().Stats().corrections;
		if (lifting && heard() == Dock::Stage::Leaving)
			lifted = predicted().Stats().corrections - *lifting;
	}
	REQUIRE_FALSE(registry.all_of<Dock::Docking>(ship));
	REQUIRE(lifting);
	CHECK(lifted == 0);

	// Its landing gear drawn up and put out again, the prediction with it and nothing corrected; and
	// put where the server has it when that is not where it was predicted.
	const auto geared = [&](double position)
	{
		const auto at = [position](const entt::registry &world, entt::entity flown)
		{ return Manifest::Travel::GearOf(world, flown)->position == position; };
		return until(
		    [&]
		    {
			    (void)model.Pilot({});
			    return at(registry, ship) && at(predicted().World().Registry(), predicted().Ship()) &&
			           double{predicted().Newest().ship.gear} == position;
		    },
		    10s);
	};
	CHECK(geared(1.0));
	const std::uint64_t before = predicted().Stats().corrections;
	REQUIRE(model.Gear(false).status == Receipt::Status::Queued);
	CHECK(geared(0.0));
	CHECK(model.Readout().gear == "up");
	REQUIRE(model.Gear(true).status == Receipt::Status::Queued);
	CHECK(geared(1.0));
	CHECK(predicted().Stats().corrections == before);
	auto &parts = served.pSession->World().Registry().get<Jettison::Physics::Parts>(ship).parts;
	REQUIRE(parts.size() == 1);
	parts.front().position = parts.front().target = 0.0;
	CHECK(geared(0.0));
	CHECK(predicted().Stats().corrections > before);
	REQUIRE(model.Gear(true).status == Receipt::Status::Queued);
	CHECK(geared(1.0));

	// Out and back.
	constexpr double kOut = 100.0;
	constexpr double kOver = 30.0;
	CHECK(to(kOut));
	CHECK(
	    glm::distance(
	        inStation(
	            registry.get<Sim::Transform>(station), registry.get<Sim::Transform>(ship).position),
	        rest) > kOut - 2.0);
	CHECK(to(kOver));

	// Onto the berth: asked for by Travel, within reach, and landed on by hand.
	REQUIRE(model.Travel("VenueKaupangr").status == Receipt::Status::Queued);
	REQUIRE(answered() == Result::Succeeded);
	const auto landing = std::chrono::steady_clock::now() + 60s;
	while ((!registry.all_of<Dock::Docking>(ship) ||
	        registry.get<Dock::Docking>(ship).stage != Dock::Stage::Docked) &&
	       std::chrono::steady_clock::now() < landing)
		(void)toward(0.0);
	REQUIRE(registry.get<Dock::Docking>(ship).stage == Dock::Stage::Docked);

	// Settled: the client's ship is where the server's is, clamped on its pad, in the station's axes.
	// The docks' clamp is predicted: once both ships are clamped, nothing is corrected (L84). Before,
	// the two may clamp a few steps apart, the server's Flys having landed late, and the Flights of
	// the steps between are corrected to, as the predictor's window passes them.
	REQUIRE(until([&] { return heard() == Dock::Stage::Docked; }, 5s));
	for (int settling = 0; settling < 60; ++settling)
		(void)toward(0.0);
	const std::uint64_t clamped = predicted().Stats().corrections;
	for (int settling = 0; settling < 60; ++settling)
		(void)toward(0.0);
	CHECK(predicted().Stats().corrections == clamped);
	const auto *pClamped = predicted().World().Registry().try_get<Dock::Docking>(predicted().Ship());
	REQUIRE(pClamped != nullptr);
	CHECK(pClamped->stage == Dock::Stage::Docked);
	CHECK(
	    predicted().World().Registry().get<Dock::Berth>(pClamped->berth).number ==
	    registry.get<Dock::Berth>(registry.get<Dock::Docking>(ship).berth).number);
	const entt::registry &own = predicted().World().Registry();
	const glm::dvec3 client = inStation(
	    own.get<Sim::Transform>(predicted().Station()),
	    own.get<Sim::Transform>(predicted().Ship()).position);
	const glm::dvec3 server =
	    inStation(registry.get<Sim::Transform>(station), registry.get<Sim::Transform>(ship).position);
	const Manifest::Client::PredictionStats &stats = predicted().Stats();
	MESSAGE(
	    "corrections ", stats.corrections, ", joins ", stats.joins, ", lead ", stats.lead,
	    " steps, worst ", stats.worstMetres, " m, last ", stats.lastMetres, " m, settled ",
	    glm::distance(client, server), " m");
	CHECK(glm::distance(client, server) < Manifest::Client::kCorrectMetres);
	CHECK(stats.corrections > 0);

	// The lead the round trip needed: 150 ms each way, nine steps each, or near it.
	CHECK(stats.lead >= 15);
	CHECK(stats.lead <= 19);
}


TEST_CASE(
    "A ship flown on a server is predicted ahead of it only as its world is stepped through the "
    "prediction")
{
	using namespace std::chrono_literals;
	Served served{"trading"};
	served.ProvisionPlayers();
	const std::unique_ptr<Manifest::Remote::Client> pRemote = served.Dial(served.ada);
	ClientModel model{
	    *pRemote,
	    {},
	    [](std::string_view scenario)
	    { return Manifest::Host::Validate({MANIFEST_MOD_DIRECTORY, {}, std::string{scenario}}); }};

	// The server steps against the wall clock; the client refreshes each frame, and its predicted world
	// is stepped, as a shell showing it steps it, only once shown.
	Jettison::Sim::SimWorld &world = served.pSession->World();
	auto due = std::chrono::steady_clock::now();
	const auto stepDuration = std::chrono::duration_cast<std::chrono::steady_clock::duration>(
	    std::chrono::duration<double>{world.FixedStep()});
	ShownPrediction shown;
	bool showing = false;
	const auto frame = [&]
	{
		served.pServer->Poll(0ms);
		for (; std::chrono::steady_clock::now() >= due; due += stepDuration)
			served.Step();
		model.Refresh();
		if (showing)
			shown.Frame(model);
		std::this_thread::sleep_until(due);
	};
	const auto until = [&](const std::function<bool()> &done, std::chrono::seconds most)
	{
		const auto deadline = std::chrono::steady_clock::now() + most;
		while (!done() && std::chrono::steady_clock::now() < deadline)
			frame();
		return done();
	};
	REQUIRE(until([&] { return !model.View().ships.empty(); }, 10s));
	REQUIRE(model.Helm(true).status == Receipt::Status::Queued);
	REQUIRE(until([&] { return model.Predicted() != nullptr; }, 10s));
	// Asked for at each use: a stall drops it and another is made.
	const auto predicted = [&]() -> const Manifest::Client::Prediction &
	{
		REQUIRE(until([&] { return model.Predicted() != nullptr; }, 10s));
		return *model.Predicted();
	};
	const auto clock = [&] { return predicted().World().Clock().Step(); };

	// Refreshed alone, the world never runs ahead of the server: each Flight is joined at, its step
	// the newest.
	for (int frames = 0; frames < 30; ++frames)
	{
		frame();
		CHECK(clock() <= predicted().Newest().step);

		// Clamped on the server, it is at its berth at the step joined, before any is run.
		REQUIRE(model.Readout().berth);
		CHECK(model.Readout().distance < kRestingDistance);
	}
	CHECK(predicted().Stats().joins > 1);
	CHECK(predicted().Seconds(0.0) > 0.0);

	// Stepped through the prediction at its pace, it leads the server by the lead, the cap before a Fly
	// has measured one (a step or so less where a Flight has just come), and the Flights are compared
	// with it rather than joined at.
	showing = true;
	for (int frames = 0; frames < 60; ++frames)
		frame();
	const std::uint64_t joins = predicted().Stats().joins;
	for (int frames = 0; frames < 60; ++frames)
	{
		frame();
		CHECK(clock() + 2 >= predicted().Newest().step + predicted().Stats().lead);
	}
	CHECK(predicted().Stats().joins == joins);
	CHECK(predicted().Stats().lead == 19);
}


TEST_CASE(
    "Of two client models of one player, only the one that steers is at the helm, and it hands over")
{
	using namespace std::chrono_literals;
	Served served{"trading"};
	served.ProvisionPlayers();
	const auto contents = [](std::string_view scenario)
	{ return Manifest::Host::Validate({MANIFEST_MOD_DIRECTORY, {}, std::string{scenario}}); };
	const std::unique_ptr<Manifest::Remote::Client> pFirst = served.Dial(served.ada);
	const std::unique_ptr<Manifest::Remote::Client> pSecond = served.Dial(served.ada);
	ClientModel first{*pFirst, {}, contents};
	ClientModel second{*pSecond, {}, contents};

	// The server steps against the wall clock; each model refreshes, and keeps its helm while at it, as
	// the shell's input does.
	auto due = std::chrono::steady_clock::now();
	const auto stepDuration = std::chrono::duration_cast<std::chrono::steady_clock::duration>(
	    std::chrono::duration<double>{served.pSession->World().FixedStep()});
	const auto until = [&](const std::function<bool()> &done)
	{
		const auto deadline = std::chrono::steady_clock::now() + 10s;
		while (!done() && std::chrono::steady_clock::now() < deadline)
		{
			served.pServer->Poll(0ms);
			for (; std::chrono::steady_clock::now() >= due; due += stepDuration)
				served.Step();
			for (ClientModel *pModel : {&first, &second})
			{
				pModel->Refresh();
				if (pModel->AtHelm())
					(void)pModel->Pilot({});
			}
			std::this_thread::sleep_until(due);
		}
		return done();
	};
	REQUIRE(until([&] { return !first.View().ships.empty() && !second.View().ships.empty(); }));

	// The helm taken from the model given, sent again under the next sequence while the other model's
	// request has used it (RequestConflict), as the two share the player's sequences.
	const auto take = [&](ClientModel &model)
	{
		std::optional<Result> result;
		for (int tries = 0; tries < 10 && (!result || *result == Result::RequestConflict); ++tries)
		{
			REQUIRE(model.Helm(true).status == Receipt::Status::Queued);
			REQUIRE(until([&] { return !model.Waiting(); }));
			result = model.LastResult();
		}
		return result;
	};

	// The first takes the helm; the second, sent the same Flights for a second, watches.
	REQUIRE(take(first) == Result::Succeeded);
	REQUIRE(until([&] { return first.AtHelm(); }));
	const auto watched = std::chrono::steady_clock::now() + 1s;
	(void)until([&] { return second.AtHelm() || std::chrono::steady_clock::now() > watched; });
	CHECK_FALSE(second.AtHelm());
	CHECK(first.AtHelm());
	CHECK(second.Predicted() == nullptr);

	// Let go of its pad, so the second, with no prediction yet, has never read where it was docked.
	REQUIRE(first.Undock().status == Receipt::Status::Queued);
	REQUIRE(until([&] { return second.View().ships.front().dockedAt.empty(); }));

	// The second takes it: the first leaves the helm once the handoff reaches it.
	// Its next sequence is the one the first took the helm under, which the ledger would answer as
	// already run were it sent the same: leaving the helm under it is refused RequestConflict, which
	// gives it the player's next.
	REQUIRE(second.Helm(false).status == Receipt::Status::Queued);
	REQUIRE(until([&] { return !second.Waiting(); }));
	CHECK(second.LastResult() == Result::RequestConflict);
	REQUIRE(take(second) == Result::Succeeded);
	REQUIRE(until([&] { return second.AtHelm() && !first.AtHelm(); }));
	REQUIRE(until([&] { return second.Predicted() != nullptr; }));
	CHECK(second.Readout().reference == "VenueKaupangr");
	CHECK(second.StationEntity() != entt::null);
	CHECK(first.Predicted() == nullptr);
}


TEST_CASE("The ship sold from under its pilot leaves the client's helm, and the next is flown (L48)")
{
	using namespace std::chrono_literals;
	using Manifest::World::Kind;
	Served served{"trading"};
	served.ProvisionPlayers();
	const std::unique_ptr<Manifest::Remote::Client> pRemote = served.Dial(served.ada);
	ClientModel model{
	    *pRemote,
	    {},
	    [](std::string_view scenario)
	    { return Manifest::Host::Validate({MANIFEST_MOD_DIRECTORY, {}, std::string{scenario}}); }};
	auto due = std::chrono::steady_clock::now();
	const auto stepDuration = std::chrono::duration_cast<std::chrono::steady_clock::duration>(
	    std::chrono::duration<double>{served.pSession->World().FixedStep()});
	ShownPrediction shown;
	const auto until = [&](const std::function<bool()> &done)
	{
		const auto deadline = std::chrono::steady_clock::now() + 10s;
		while (!done() && std::chrono::steady_clock::now() < deadline)
		{
			served.pServer->Poll(0ms);
			for (; std::chrono::steady_clock::now() >= due; due += stepDuration)
				served.Step();
			model.Refresh();
			shown.Frame(model);
			if (model.AtHelm())
				(void)model.Pilot({});
			std::this_thread::sleep_until(due);
		}
		return done();
	};
	const auto answered = [&](const Receipt &receipt)
	{
		REQUIRE(receipt.status == Receipt::Status::Queued);
		REQUIRE(until([&] { return !model.Waiting(); }));
		return model.LastResult();
	};
	REQUIRE(until([&] { return !model.View().ships.empty(); }));

	// Fixture state: a dry dock where the ship is docked, and credits for another.
	entt::registry &registry = served.pSession->World().Registry();
	const auto entity = [&](Kind kind, const std::string &id)
	{ return Manifest::Host::HostedServices(*served.pSession).identities.Require(kind, id); };
	registry.get<Manifest::World::Systems>(entity(Kind::Market, "VenueKaupangr")).fitted = {
	    {"SkillYardDrydock", 1}, {"SkillYardOutfitting", 1}};
	registry.get<Manifest::World::Account>(entity(Kind::CompanyAccount, model.View().companyId))
	    .balance = 1'000'000;
	const std::string flown = model.View().ships.front().shipId;
	model.WatchTrees(true);
	model.ShowTreesOf(std::string{Manifest::Client::kStationTrees});
	model.ChooseNode("SkillYardDrydock");
	REQUIRE(until([&] { return model.Trees().detail.yard; }));
	REQUIRE(answered(model.BuyShip("HullLoneTraderStarter")) == Result::Succeeded);
	REQUIRE(until([&] { return model.View().ships.size() == 2; }));
	REQUIRE(answered(model.Helm(true)) == Result::Succeeded);
	REQUIRE(until([&] { return model.AtHelm() && model.Predicted() != nullptr; }));

	REQUIRE(answered(model.SellShip(flown)) == Result::Succeeded);
	REQUIRE(until([&] { return model.View().ships.size() == 1; }));
	REQUIRE(until([&] { return !model.AtHelm() && model.Predicted() == nullptr; }));
	const std::string next = model.View().ships.front().shipId;
	CHECK(next != flown);

	// The galaxy's map has the next ship where it is docked, and nothing of the one gone.
	CHECK(model.Map().ship);
	CHECK_FALSE(model.Map().voyage);
	REQUIRE(answered(model.Helm(true)) == Result::Succeeded);
	REQUIRE(until([&] { return model.AtHelm() && model.Predicted() != nullptr; }));
	CHECK(model.LastResult() == Result::Succeeded);
}


TEST_CASE("A ship flown on a server shows the ships streamed near it, and not one that leaves 10 km")
{
	using namespace std::chrono_literals;
	Served served{"trading"};

	// Bea's ship beside Ada's at Phestos, which Ada's Flights hold.
	served.ProvisionPlayers();
	const std::unique_ptr<Manifest::Remote::Client> pRemote = served.Dial(served.ada);
	ClientModel model{
	    *pRemote,
	    {},
	    [](std::string_view scenario)
	    { return Manifest::Host::Validate({MANIFEST_MOD_DIRECTORY, {}, std::string{scenario}}); }};
	// The server steps against the wall clock; the client refreshes, steps its prediction and keeps its
	// helm each frame.
	auto due = std::chrono::steady_clock::now();
	const auto stepDuration = std::chrono::duration_cast<std::chrono::steady_clock::duration>(
	    std::chrono::duration<double>{served.pSession->World().FixedStep()});
	ShownPrediction shown;
	const auto until = [&](const std::function<bool()> &done)
	{
		const auto deadline = std::chrono::steady_clock::now() + 10s;
		while (!done() && std::chrono::steady_clock::now() < deadline)
		{
			served.pServer->Poll(0ms);
			for (; std::chrono::steady_clock::now() >= due; due += stepDuration)
				served.Step();
			model.Refresh();
			shown.Frame(model);
			(void)model.Pilot({});
			std::this_thread::sleep_until(due);
		}
		return done();
	};
	REQUIRE(until([&] { return !model.View().ships.empty(); }));
	REQUIRE(model.Helm(true).status == Receipt::Status::Queued);
	REQUIRE(until([&] { return model.Predicted() != nullptr && !model.Predicted()->Near().empty(); }));
	// Asked for at each use: a stall drops it and another is made.
	const auto predicted = [&]() -> const Manifest::Client::Prediction &
	{
		REQUIRE(until([&] { return model.Predicted() != nullptr; }));
		return *model.Predicted();
	};

	// The other ship is in the Flights, by its ID and its dock hull, and not in the predicted world.
	const std::vector<Manifest::Remote::ShipMotion> near = predicted().Near();
	REQUIRE(near.size() == 1);
	CHECK_FALSE(near.front().hull.empty());
	CHECK(predicted().World().Registry().view<Jettison::Dock::Vehicle>().size() == 1);

	// Docked, it rests on its berth whenever it is asked for, though the station moves on with each
	// step.
	const entt::registry &world = served.pSession->World().Registry();
	const entt::entity other = Manifest::Host::HostedServices(*served.pSession)
	                               .identities.Find(Manifest::World::Kind::Ship, near.front().shipId);
	const glm::dvec3 rests = world.get<Jettison::Physics::OnRails>(other).offset;
	for (int flight = 0; flight < 5; ++flight)
	{
		const std::uint64_t heard = predicted().Newest().step;
		REQUIRE(until([&] { return predicted().Newest().step > heard; }));
		CHECK(glm::distance(predicted().Near().front().transform.position, rests) < 0.01);
	}

	// The server names only the ships within 10 km (Remote::kNearMetres): a Flight that leaves one out
	// drops it from the interpolated ships. Run in a prediction of the test's own, since a ship docked
	// in the server's world cannot be moved off from outside it.
	const Manifest::Content::ContentSet content =
	    Manifest::Host::Validate({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Manifest::Remote::Flight flight = predicted().Newest();
	Manifest::Client::Prediction streamed{
	    content, flight, model.View().ships.front().hullId, model.View().companyId};
	streamed.Take(flight);
	CHECK(streamed.Near().size() == 1);
	++flight.step;
	flight.near.clear();
	streamed.Take(flight);
	CHECK(streamed.Near().empty());
}


TEST_CASE("A server's ships show the client what they fired as the server's own world has it")
{
	using namespace std::chrono_literals;
	namespace Physics = Jettison::Physics;
	Served served{"trading"};
	served.ProvisionPlayers();
	const auto contents = [](std::string_view scenario)
	{ return Manifest::Host::Validate({MANIFEST_MOD_DIRECTORY, {}, std::string{scenario}}); };
	const std::unique_ptr<Manifest::Remote::Client> pAda = served.Dial(served.ada);
	const std::unique_ptr<Manifest::Remote::Client> pBea = served.Dial(served.bea);
	ClientModel ada{*pAda, {}, contents};
	ClientModel bea{*pBea, {}, contents};

	// Both at the helm, the server stepped against the wall clock, and what each asks of their ship.
	Physics::FlightControls adaAsks;
	Physics::FlightControls beaAsks;
	auto due = std::chrono::steady_clock::now();
	const auto stepDuration = std::chrono::duration_cast<std::chrono::steady_clock::duration>(
	    std::chrono::duration<double>{served.pSession->World().FixedStep()});
	ShownPrediction shown;
	const auto until = [&](const std::function<bool()> &done)
	{
		const auto deadline = std::chrono::steady_clock::now() + 15s;
		while (!done() && std::chrono::steady_clock::now() < deadline)
		{
			served.pServer->Poll(0ms);
			for (; std::chrono::steady_clock::now() >= due; due += stepDuration)
				served.Step();
			ada.Refresh();
			bea.Refresh();
			shown.Frame(ada);
			(void)ada.Pilot(adaAsks);
			(void)bea.Pilot(beaAsks);
			std::this_thread::sleep_until(due);
		}
		return done();
	};
	REQUIRE(until([&] { return !ada.View().ships.empty() && !bea.View().ships.empty(); }));
	REQUIRE(ada.Helm(true).status == Receipt::Status::Queued);
	REQUIRE(bea.Helm(true).status == Receipt::Status::Queued);
	REQUIRE(until([&] { return ada.AtHelm() && bea.AtHelm() && ada.Predicted() != nullptr; }));
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*served.pSession);
	const entt::registry &world = served.pSession->World().Registry();
	const entt::entity beasShip =
	    services.identities.Find(Manifest::World::Kind::Ship, bea.View().ships.front().shipId);

	// Asked for at each use: a stall drops it and another is made.
	const auto predicted = [&]() -> const Manifest::Client::Prediction &
	{
		REQUIRE(until([&] { return ada.Predicted() != nullptr; }));
		return *ada.Predicted();
	};
	// Whether one prediction has been held for a second of the server's steps: a new one has fired
	// nothing yet, whatever its pilot asks.
	std::shared_ptr<Manifest::Client::Prediction> pHeld;
	std::uint64_t since = 0;
	const auto held = [&]
	{
		if (ada.Predicting() != pHeld)
		{
			pHeld = ada.Predicting();
			since = pHeld ? pHeld->Newest().step : 0;
		}
		return pHeld && pHeld->Newest().step > since + 60;
	};

	// What Ada sees Bea's ship fire, and what her own predicted ship does.
	const auto seen = [&]
	{
		const auto near = predicted().Near();
		return near.empty() ? Physics::Thrust{}
		                    : Physics::Thrust{
		                          Manifest::Travel::OfSteps(near.front().thrust),
		                          Manifest::Travel::OfSteps(near.front().turn)};
	};
	const auto own = [&]
	{
		const Manifest::Client::Prediction &mine = predicted();
		return Manifest::Travel::Fired(mine.World().Registry(), mine.Ship());
	};
	const auto beas = [&] { return Manifest::Travel::Fired(world, beasShip); };

	// Docked, neither fires, whatever their pilots ask.
	adaAsks.linear.y = beaAsks.linear.y = 1.0f;
	REQUIRE(until(held));
	CHECK(world.get<Physics::FlightControls>(beasShip).linear.y == 1.0f);
	CHECK(beas() == Physics::Thrust{});
	CHECK(seen() == Physics::Thrust{});
	CHECK(own() == Physics::Thrust{});

	// Let go, each climbs: Bea's is seen to fire up as the server's world has it, and Ada's in her
	// predicted world. Held at a speed, they fire nothing.
	REQUIRE(ada.Undock().status == Receipt::Status::Queued);
	REQUIRE(bea.Undock().status == Receipt::Status::Queued);
	const auto climbing = [](const Physics::Thrust &thrust) { return thrust.linear.y > 0.9f; };
	bool ownClimbed = false;
	CHECK(until(
	    [&]
	    {
		    ownClimbed = ownClimbed || climbing(own());
		    return ownClimbed && climbing(seen()) && climbing(beas());
	    }));
	beaAsks.angular.y = 1.0f;
	CHECK(until([&] { return seen().angular.y > 0.1f; }));
	beaAsks.angular.y = 0.0f;
	const auto coasting = [](const Physics::Thrust &thrust)
	{ return glm::length(thrust.linear) < 0.02f; };
	adaAsks.linear.y = beaAsks.linear.y = 0.05f;
	CHECK(until([&] { return held() && coasting(seen()) && coasting(beas()) && coasting(own()); }));

	// Bea's landing gear is seen to draw up.
	REQUIRE(bea.Gear(false).status == Receipt::Status::Queued);
	CHECK(until(
	    [&]
	    {
		    const std::vector<Manifest::Remote::ShipMotion> near = predicted().Near();
		    return near.size() == 1 && near.front().gear > 0.1f && near.front().gear < 0.9f;
	    }));
	CHECK(until([&] { return predicted().Near().front().gear == 0.0f; }));
	CHECK(Manifest::Travel::GearOf(world, beasShip)->position == 0.0);
}


TEST_CASE("The client's model runs the frontier's extraction and colony as the console's commands do")
{
	constexpr std::string_view kSouth = "VenueGlaukosSouthPort";
	constexpr std::string_view kJorvik = "VenueJorvik";
	const std::string frontier = "RegionGlaukosSouth";
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "governance"});
	Jettison::Sim::SimWorld &world = session->World();
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*session);
	entt::registry &registry = world.Registry();
	ClientModel ada{world, services};
	ClientModel bea{world, services};
	REQUIRE(Answer(ada, world, ada.Provision("Ada", "Ada Co", "Kestrel")) == Result::Succeeded);
	REQUIRE(Answer(bea, world, bea.Provision("Bea", "Bea Co", "Wren")) == Result::Succeeded);
	const auto entity = [&](Manifest::World::Kind kind, std::string_view id)
	{
		const entt::entity found = services.identities.Find(kind, std::string{id});
		REQUIRE(found != entt::null);
		return found;
	};
	// Fixture bootstrap: both companies rich, and a ship's hold holding the goods given.
	for (const char *pCompany : {"Company1", "Company2"})
		registry.get<Manifest::World::Account>(entity(Manifest::World::Kind::CompanyAccount, pCompany))
		    .balance = 10'000'000;
	const auto load =
	    [&](std::string_view shipId, const std::vector<Manifest::Content::ItemTotes> &goods)
	{
		Manifest::World::Cargo &cargo =
		    registry.get<Manifest::World::Cargo>(entity(Manifest::World::Kind::Ship, shipId));
		cargo.lots.clear();
		for (const Manifest::Content::ItemTotes &good : goods)
			cargo.lots.push_back({good.itemId, good.totes});
		std::ranges::sort(cargo.lots, {}, &Manifest::World::Lot::itemId);
	};
	const Manifest::Content::ContentSet &content = services.fleet.Content();
	const auto deposit = [&](const ClientModel &model)
	{
		const auto &rows = model.View().deposits;
		const auto found = std::ranges::find(rows, frontier, &Manifest::Client::DepositRow::regionId);
		REQUIRE(found != rows.end());
		return *found;
	};
	const auto hauls = [&](const ClientModel &model)
	{
		std::vector<std::string> venues;
		for (const Manifest::Client::HaulRow &haul : model.View().hauls)
			if (haul.regionId == frontier)
				venues.push_back(haul.venueId);
		return venues;
	};

	// Before anyone builds there, the term is published, no concession is granted and a public venue is
	// the only haul; an extraction is Closed, a colony's blank name refused.
	ada.Refresh();
	CHECK(ada.View().deposits.size() == 2);
	CHECK(deposit(ada).frontier);
	CHECK(deposit(ada).kind == "Developed");
	CHECK(deposit(ada).reserves == 480);
	CHECK(deposit(ada).concessionCompanyId.empty());
	CHECK(deposit(ada).hoursLeft == 72);
	CHECK(deposit(ada).colonisable);
	CHECK(hauls(ada) == std::vector<std::string>{std::string{kJorvik}});
	CHECK(Answer(bea, world, bea.StartExtraction(frontier, std::string{kJorvik})) == Result::Closed);
	CHECK(Answer(bea, world, bea.StartColony(frontier, "")) == Result::MalformedPayload);

	// Ada builds her port there, which grants her the concession, and it joins her hauls, not Bea's.
	CHECK(Answer(ada, world, ada.StartPort(std::string{kSouth})) == Result::Succeeded);
	load("Ship1", content.tuning.ports.inputs);
	CHECK(Answer(ada, world, ada.DeliverPort(std::string{kSouth})) == Result::Succeeded);
	const auto &construction =
	    registry.get<Manifest::World::Construction>(entity(Manifest::World::Kind::Market, kSouth));
	while (construction.phase != Manifest::World::PortPhase::Built)
		if (world.FastForward(construction.deadline) == 0)
			world.Step();
	ada.Refresh();
	bea.Refresh();
	CHECK(deposit(ada).concessionCompanyId == "Company1");
	CHECK(deposit(ada).exclusive);
	CHECK(deposit(ada).hoursLeft == 72);
	CHECK(hauls(ada) == std::vector<std::string>{std::string{kJorvik}, std::string{kSouth}});
	CHECK(hauls(bea) == std::vector<std::string>{std::string{kJorvik}});

	// Exclusive: Bea may not extract, nor haul to Ada's port; Ada may not haul to another region's.
	CHECK(
	    Answer(bea, world, bea.StartExtraction(frontier, std::string{kJorvik})) ==
	    Result::NotAuthorised);
	CHECK(
	    Answer(ada, world, ada.StartExtraction(frontier, "VenueGlaukosNorthPort")) ==
	    Result::WrongVenue);

	// Ada's project started, refused its equipment she has not aboard, then equipped and working.
	REQUIRE(
	    Answer(ada, world, ada.StartExtraction(frontier, std::string{kSouth})) == Result::Succeeded);
	CHECK(
	    Answer(ada, world, ada.StartExtraction(frontier, std::string{kJorvik})) ==
	    Result::AlreadyQueued);
	REQUIRE(ada.View().extractions.size() == 1);
	const Manifest::Client::ExtractionRow project = ada.View().extractions.front();
	CHECK(project.regionId == frontier);
	CHECK(project.venueId == kSouth);
	CHECK(project.own);
	CHECK(project.phase == "Gathering");
	CHECK(
	    project.needed == std::accumulate(
	                          content.tuning.extraction.inputs.begin(),
	                          content.tuning.extraction.inputs.end(), std::uint64_t{0},
	                          [](std::uint64_t sum, const Manifest::Content::ItemTotes &input)
	                          { return sum + input.totes; }));
	CHECK(project.delivered == 0);
	bea.Refresh();
	REQUIRE(bea.View().extractions.size() == 1);
	CHECK_FALSE(bea.View().extractions.front().own);
	load("Ship1", {});
	CHECK(Answer(ada, world, ada.DeliverExtraction(project.extractionId)) == Result::InsufficientStock);
	CHECK(Answer(bea, world, bea.DeliverExtraction(project.extractionId)) == Result::Closed);
	load("Ship1", content.tuning.extraction.inputs);
	CHECK(Answer(ada, world, ada.DeliverExtraction(project.extractionId)) == Result::Succeeded);
	CHECK(ada.View().extractions.front().phase == "Working");

	// The colony: started by Ada's company once she names it, the goods supplied until it is founded.
	CHECK(Answer(ada, world, ada.StartColony("RegionGlaukosNorth", "North")) == Result::Closed);
	REQUIRE(Answer(ada, world, ada.StartColony(frontier, "South Colony")) == Result::Succeeded);
	CHECK(Answer(bea, world, bea.StartColony(frontier, "Rival")) == Result::AlreadyQueued);
	REQUIRE(ada.View().colonies.size() == 1);
	CHECK(ada.View().colonies.front().displayName == "South Colony");
	CHECK(ada.View().colonies.front().phase == "Gathering");
	CHECK(ada.View().colonies.front().own);
	CHECK(ada.View().colonies.front().takesGoods);
	CHECK(ada.View().colonies.front().deposit == content.tuning.colony.deposit);
	CHECK(ada.View().colonies.front().deadlineDay >= content.tuning.colony.deadlineDays);
	CHECK_FALSE(deposit(ada).colonisable);
	load("Ship1", {});
	CHECK(Answer(ada, world, ada.DeliverColony("Colony1")) == Result::InsufficientStock);
	load("Ship1", content.tuning.colony.inputs);
	CHECK(Answer(ada, world, ada.DeliverColony("Colony1")) == Result::Succeeded);
	CHECK(ada.View().colonies.front().phase == "Founded");
	CHECK(ada.View().colonies.front().deposit == 0);
	CHECK(ada.View().colonies.front().deadlineDay == 0);
	CHECK_FALSE(registry.get<Manifest::World::Region>(entity(Manifest::World::Kind::Region, frontier))
	                .governorId.empty());
	CHECK(Answer(ada, world, ada.DeliverColony("Colony1")) == Result::Closed);

	// Founded in an economy, it takes no more; its world's terraforming is shown as it goes.
	CHECK_FALSE(ada.View().colonies.front().takesGoods);
	CHECK(ada.View().colonies.front().terraformedPercent == 0);
	registry.get<Manifest::World::Colony>(entity(Manifest::World::Kind::Colony, "Colony1"))
	    .terraformedDays = content.tuning.colony.terraforming.front().days;
	world.Step();
	ada.Refresh();
	CHECK(ada.View().colonies.front().terraformedPercent == 50);
}


TEST_CASE("The client's model funds, equips and launches an expedition as the console's commands do")
{
	constexpr std::string_view kOrigin = "VenueBifrost";
	constexpr std::string_view kOriginGate = "GateAriadneFrontier";
	constexpr std::string_view kTarget = "SystemUndina";
	constexpr std::string_view kTargetGate = "GateZeliaFrontier";
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "stargates"});
	Jettison::Sim::SimWorld &world = session->World();
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*session);
	entt::registry &registry = world.Registry();
	ClientModel ada{world, services};
	REQUIRE(Answer(ada, world, ada.Provision("Ada", "Ada Co", "Kestrel")) == Result::Succeeded);
	const auto entity = [&](Manifest::World::Kind kind, std::string_view id)
	{
		const entt::entity found = services.identities.Find(kind, std::string{id});
		REQUIRE(found != entt::null);
		return found;
	};
	const Manifest::Content::ExpeditionTuning &tuning = services.fleet.Content().tuning.expeditions;
	registry.get<Manifest::World::Account>(entity(Manifest::World::Kind::CompanyAccount, "Company1"))
	    .balance = 10'000'000;

	// Fixture bootstrap: the ship docked at Bifrost, in the system of Ariadne's gate site.
	Manifest::World::Ship &ship =
	    registry.get<Manifest::World::Ship>(entity(Manifest::World::Kind::Ship, "Ship1"));
	ship.dockedAt = kOrigin;
	ada.Refresh();
	const Manifest::Client::Screen &view = ada.View();
	CHECK(view.expeditionServices == tuning.services);
	CHECK(view.expeditions.empty());
	CHECK(std::ranges::find(view.jumpPoints, kOriginGate) != view.jumpPoints.end());
	const auto far = std::ranges::find(view.systems, kTarget, &Manifest::Client::SystemRow::systemId);
	REQUIRE(far != view.systems.end());
	CHECK(far->lightYears == doctest::Approx(std::sqrt(116.0)));
	CHECK(view.systems.size() <= 12);
	CHECK(std::ranges::is_sorted(view.systems, {}, &Manifest::Client::SystemRow::lightYears));

	// Refused as the command is: an unknown jump point, a target too near, and the world's own.
	CHECK(
	    Answer(
	        ada, world,
	        ada.FundExpedition("GateNowhere", std::string{kTarget}, std::string{kTargetGate})) ==
	    Result::UnknownTarget);
	CHECK(
	    Answer(ada, world, ada.FundExpedition(std::string{kOriginGate}, "SystemTiryns", {})) ==
	    Result::InvalidQuantity);
	const std::int64_t before = view.credits;
	REQUIRE(
	    Answer(
	        ada, world,
	        ada.FundExpedition(
	            std::string{kOriginGate}, std::string{kTarget}, std::string{kTargetGate})) ==
	    Result::Succeeded);
	CHECK(view.credits < before);
	REQUIRE(view.expeditions.size() == 1);
	const auto expedition = [&view]
	{
		const auto found = std::ranges::find(
		    view.expeditions, "Expedition1", &Manifest::Client::ExpeditionRow::expeditionId);
		REQUIRE(found != view.expeditions.end());
		return *found;
	};
	Manifest::Client::ExpeditionRow row = expedition();
	CHECK(row.sponsorId == "Company1");
	CHECK(row.venueId == kOrigin);
	CHECK(row.jumpPoint == kOriginGate);
	CHECK(row.targetSystemId == kTarget);
	CHECK(row.targetJumpPoint == kTargetGate);
	CHECK(row.own);
	CHECK(row.phase == "Preparing");
	CHECK(row.deadlineDay == 1 + tuning.deadlineDays);
	CHECK(row.readyDay == 0);
	CHECK(row.delivered == 0);
	CHECK(row.needed > 0);
	CHECK(row.reserved > 0);
	CHECK(
	    Answer(
	        ada, world,
	        ada.FundExpedition(
	            std::string{kOriginGate}, std::string{kTarget}, std::string{kTargetGate})) ==
	    Result::SiteTaken);

	// Not launched before its gate is worked; its equipment delivered from the ship, which is empty
	// first, then worked the days it takes.
	CHECK(Answer(ada, world, ada.LaunchExpedition("Expedition1")) == Result::Closed);
	CHECK(Answer(ada, world, ada.DeliverExpedition("Expedition1")) == Result::InsufficientStock);
	Manifest::World::Cargo &cargo =
	    registry.get<Manifest::World::Cargo>(entity(Manifest::World::Kind::Ship, "Ship1"));
	for (const Manifest::Content::ItemTotes &good : tuning.inputs)
		cargo.lots.push_back({good.itemId, good.totes});
	std::ranges::sort(cargo.lots, {}, &Manifest::World::Lot::itemId);
	CHECK(Answer(ada, world, ada.DeliverExpedition("Expedition1")) == Result::Succeeded);
	row = expedition();
	CHECK(row.phase == "Building");
	CHECK(row.readyDay > 0);
	CHECK(Answer(ada, world, ada.LaunchExpedition("Expedition1")) == Result::Closed);
	const Manifest::World::Periods periods = Manifest::World::PeriodsOf(
	    world.FixedStep(), services.fleet.Content().tuning.economy.intervalSeconds);
	const std::uint64_t ready =
	    registry
	        .get<Manifest::World::Expedition>(entity(Manifest::World::Kind::Expedition, "Expedition1"))
	        .begun +
	    periods.daySteps * tuning.workDays;
	while (world.Clock().Step() < ready)
		if (world.FastForward(ready) == 0)
			world.Step();
	CHECK(Answer(ada, world, ada.LaunchExpedition("Expedition1")) == Result::Succeeded);
	row = expedition();
	CHECK(row.phase == "InFlight");
	CHECK(row.deadlineDay == 0);
}


TEST_CASE(
    "The client's model bids on a tender with influence, and replaces the bid, as the console does")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "governance"});
	Jettison::Sim::SimWorld &world = session->World();
	ClientModel model{world, Manifest::Host::HostedServices(*session)};
	REQUIRE(Answer(model, world, model.Provision("Ada", "Ada Co", "Kestrel")) == Result::Succeeded);
	const Manifest::Client::Screen &view = model.View();
	model.WatchMarket(true);
	model.Refresh();
	REQUIRE(view.tenders.size() == 2);
	const std::string tenderId = view.tenders[0].tenderId;
	const std::int64_t budget = view.tenders[0].budget;
	const std::int64_t step = std::max<std::int64_t>(1, budget / 100);
	CHECK_FALSE(view.tenders[0].bidPlaced);
	CHECK(view.tenders[0].bidTotal == budget);
	CHECK(view.tenders[0].bidInfluence == 0);
	CHECK_FALSE(view.tenders[0].bidEdited);

	// A press moves the bid within 1 to the budget and the influence from 0, the screen alone.
	model.AdjustBid(tenderId, "total", 1);
	CHECK(view.tenders[0].bidTotal == budget);
	model.AdjustBid(tenderId, "total", -3);
	model.AdjustBid(tenderId, "influence", -1);
	model.AdjustBid(tenderId, "influence", 2);
	model.AdjustBid("TenderNothing", "total", 1);
	model.Refresh();
	CHECK(view.tenders[0].bidTotal == budget - 3 * step);
	CHECK(view.tenders[0].bidInfluence == 2 * step);
	CHECK(view.tenders[0].bidEdited);
	CHECK(model.Snapshot().companies.front().bids.empty());
	const std::int64_t credits = view.credits;

	// Sent, the bid is the world's with its influence paid; what was sent is no longer to pay.
	CHECK(Answer(model, world, model.PlaceBid(tenderId)) == Result::Succeeded);
	REQUIRE(model.Snapshot().companies.front().bids.size() == 1);
	const Manifest::World::Bid &bid = model.Snapshot().companies.front().bids.front().bid;
	CHECK(bid.tenderId == tenderId);
	CHECK(bid.total == budget - 3 * step);
	CHECK(bid.influence == 2 * step);
	CHECK(view.credits == credits - 2 * step);
	CHECK(view.tenders[0].bidPlaced);
	CHECK(view.tenders[0].bidTotal == bid.total);
	CHECK(view.tenders[0].influencePaid == 2 * step);
	CHECK(view.tenders[0].bidInfluence == 0);
	CHECK_FALSE(view.tenders[0].bidEdited);

	// Replaced at its revision, a credit more of influence added to the bid's.
	model.AdjustBid(tenderId, "total", -1);
	model.AdjustBid(tenderId, "influence", 1);
	CHECK(Answer(model, world, model.PlaceBid(tenderId)) == Result::Succeeded);
	REQUIRE(model.Snapshot().companies.front().bids.size() == 1);
	CHECK(model.Snapshot().companies.front().bids.front().bid.total == budget - 4 * step);
	CHECK(model.Snapshot().companies.front().bids.front().bid.influence == 3 * step);
	CHECK(view.tenders[0].influencePaid == 3 * step);
	CHECK(model.PlaceBid("TenderNothing").status == Receipt::Status::Refused);
	CHECK(model.LastResult() == Result::UnknownTarget);
}


TEST_CASE(
    "The client's model posts a load, another company bids and wins it, collects and delivers it, and "
    "each sees the contract's state")
{
	namespace World = Manifest::World;
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Jettison::Sim::SimWorld &world = session->World();
	ClientModel ada{world, Manifest::Host::HostedServices(*session)};
	ClientModel bea{world, Manifest::Host::HostedServices(*session)};
	REQUIRE(Answer(ada, world, ada.Provision("Ada", "Ada Co", "Kestrel")) == Result::Succeeded);
	REQUIRE(Answer(bea, world, bea.Provision("Bea", "Bea Co", "Wren")) == Result::Succeeded);
	const auto sync = [&]
	{
		ada.Refresh();
		bea.Refresh();
	};
	const Manifest::Client::Screen &adas = ada.View();
	const Manifest::Client::Screen &beas = bea.View();
	CHECK(adas.freight.empty());
	REQUIRE(Answer(ada, world, ada.Buy("ItemFurs")) == Result::Succeeded);
	REQUIRE(Answer(ada, world, ada.Buy("ItemFurs")) == Result::Succeeded);
	CHECK(adas.holdings.front().available == 2);
	bea.WatchMarket(true);
	sync();
	CHECK(beas.freight.empty());

	// A post needs a ship docked and a company, and goods in the warehouse: the world refuses the rest.
	CHECK(
	    Answer(ada, world, ada.PostFreight("ItemFurs", "VenueBreidablik", 3, 5'000, 1, 30)) ==
	    Result::InsufficientStock);
	REQUIRE(
	    Answer(ada, world, ada.PostFreight("ItemFurs", "VenueBreidablik", 2, 5'000, 1, 30)) ==
	    Result::Succeeded);
	sync();
	REQUIRE(adas.freight.size() == 1);
	const std::string id = adas.freight.front().freightId;
	CHECK(id == "Freight1");

	// What a player's snapshot holds of it, from the venue they watch.
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*session);
	const auto sees = [&](const std::string &player, std::string_view watched)
	{
		const Manifest::Query::Snapshot seen = Manifest::Query::Observe(
		    world, services.identities, {Manifest::Command::ActorKind::Principal, player}, watched);
		return seen.freight.size() == 1;
	};

	// A third player sees it while it is open, watching its origin alone.
	CHECK_FALSE(sees("Cy", ""));
	CHECK_FALSE(sees("Cy", "VenueBreidablik"));
	CHECK(sees("Cy", "VenueKaupangr"));
	CHECK_FALSE(sees("Bea", ""));

	// Open, it is the shipper's own and every watcher's of the venue; a bid is not the shipper's to
	// see.
	const auto contract = [&id](const Manifest::Client::Screen &view)
	{
		const auto found =
		    std::ranges::find(view.freight, id, &Manifest::Client::FreightRow::freightId);
		REQUIRE(found != view.freight.end());
		return *found;
	};
	const auto mine = [&] { return contract(adas); };
	const auto seen = [&] { return contract(beas); };
	CHECK(mine().state == "Open");
	CHECK(mine().shipper);
	CHECK_FALSE(mine().carrier);
	CHECK(mine().itemId == "ItemFurs");
	CHECK(mine().totes == 2);
	CHECK(mine().originId == "VenueKaupangr");
	CHECK(mine().destinationId == "VenueBreidablik");
	CHECK(mine().mostFee == 5'000);
	CHECK(mine().hoursLeft == 24);
	CHECK(mine().deliveryDays == 30);
	CHECK(seen().state == "Open");
	CHECK_FALSE(seen().shipper);
	CHECK_FALSE(seen().bidPlaced);
	CHECK(seen().bidFee == 5'000);

	// A press moves the fee within 1 to the most, the screen alone; sent, it is a sealed bid.
	bea.AdjustFreightBid(id, 1);
	bea.AdjustFreightBid(id, -3);
	bea.AdjustFreightBid("Freight99", -1);
	bea.Refresh();
	CHECK(seen().bidFee == 5'000 - 3 * 50);
	CHECK(seen().bidEdited);
	CHECK(bea.Snapshot().companies.front().bids.empty());
	CHECK(Answer(bea, world, bea.BidFreight(id)) == Result::Succeeded);
	ada.Refresh();
	CHECK(seen().bidPlaced);
	CHECK(seen().bidFee == 4'850);
	CHECK(seen().bidRevision == 1);
	CHECK_FALSE(seen().bidEdited);
	REQUIRE(bea.Snapshot().companies.front().bids.size() == 1);
	CHECK(bea.Snapshot().companies.front().bids.front().bid.tenderId == id);

	// Another player sees the contract and no bid: not that one exists, nor its fee.
	CHECK(ada.Snapshot().companies.front().bids.empty());
	CHECK_FALSE(mine().bidPlaced);
	CHECK(mine().bidFee == 5'000);
	CHECK(mine().state == "Open");

	// Replaced at its revision, withdrawn, and placed again.
	bea.AdjustFreightBid(id, -2);
	CHECK(Answer(bea, world, bea.BidFreight(id)) == Result::Succeeded);
	CHECK(seen().bidFee == 4'750);
	CHECK(seen().bidRevision == 2);
	CHECK(sees("Bea", ""));
	CHECK(Answer(bea, world, bea.WithdrawFreight(id)) == Result::Succeeded);
	CHECK_FALSE(seen().bidPlaced);
	CHECK_FALSE(sees("Bea", ""));
	CHECK(Answer(bea, world, bea.BidFreight(id)) == Result::Succeeded);
	CHECK(seen().bidPlaced);
	CHECK(seen().bidFee == 5'000);
	bea.AdjustFreightBid(id, -2);
	CHECK(Answer(bea, world, bea.BidFreight(id)) == Result::Succeeded);
	CHECK(seen().bidFee == 4'900);
	CHECK(bea.BidFreight("Freight99").status == Receipt::Status::Refused);
	CHECK(bea.LastResult() == Result::UnknownTarget);

	// The bid close awards it to the bid, its bond locked; each sees the award.
	const std::uint64_t close = ada.Snapshot().freight.front().freight.bidClose;
	while (world.Clock().Step() <= close)
		if (world.FastForward(close + 1) == 0)
			world.Step();
	sync();
	CHECK_FALSE(sees("Cy", "VenueKaupangr"));
	CHECK(sees("Bea", ""));
	CHECK(mine().state == "Awarded");
	CHECK(mine().carrierId == "Company2");
	CHECK(mine().price == 4'900);
	CHECK(mine().bond == 490);
	CHECK(mine().deliveryCloseDay > adas.day);
	CHECK_FALSE(seen().shipper);
	CHECK(seen().carrier);
	CHECK(seen().state == "Awarded");
	CHECK(seen().collected == 0);
	CHECK(beas.credits < 25'000);

	// Only the carrier collects; the goods are the shipper's still, aboard the carrier's ship.
	CHECK(Answer(ada, world, ada.CollectFreight(id)) == Result::NotAuthorised);
	CHECK(Answer(bea, world, bea.DeliverFreight(id)) == Result::WrongVenue);
	const std::uint64_t carried = beas.ships.front().aboard;
	REQUIRE(Answer(bea, world, bea.CollectFreight(id)) == Result::Succeeded);
	CHECK(beas.ships.front().aboard == carried + 2);
	CHECK(beas.ships.front().cargo.empty());
	ada.Refresh();
	CHECK(mine().collected == 2);
	CHECK(mine().delivered == 0);
	CHECK(mine().shipId == beas.ships.front().shipId);
	CHECK(seen().shipId == mine().shipId);
	CHECK(Answer(bea, world, bea.DeliverFreight(id)) == Result::WrongVenue);

	// Flown to the destination, delivered into the shipper's warehouse, and paid.
	const std::int64_t before = beas.credits;
	REQUIRE(Answer(bea, world, bea.Travel("VenueBreidablik")) == Result::Succeeded);
	for (int frame = 0; frame < 10'000 && bea.UnderWay(); ++frame)
		bea.FastForward(std::chrono::milliseconds{50});
	REQUIRE_FALSE(bea.UnderWay());
	sync();
	REQUIRE(beas.ships.front().dockedAt == "VenueBreidablik");
	REQUIRE(Answer(bea, world, bea.DeliverFreight(id)) == Result::Succeeded);
	CHECK(beas.ships.front().aboard == carried);
	ada.Refresh();
	CHECK(mine().state == "Fulfilled");
	CHECK(mine().delivered == 2);
	CHECK(seen().state == "Fulfilled");
	CHECK(seen().delivered == 2);
	CHECK(beas.credits > before + 4'900 - 1'000);
	const auto &holdings = adas.holdings;
	const auto held = std::ranges::find_if(
	    holdings, [](const Manifest::Client::HoldingRow &row)
	    { return row.venueId == "VenueBreidablik" && row.itemId == "ItemFurs"; });
	REQUIRE(held != holdings.end());
	CHECK(held->available == 2);
}


TEST_CASE(
    "The client's model cancels an open post, and refuses the contract's actions to the wrong company")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Jettison::Sim::SimWorld &world = session->World();
	ClientModel ada{world, Manifest::Host::HostedServices(*session)};
	ClientModel bea{world, Manifest::Host::HostedServices(*session)};
	REQUIRE(Answer(ada, world, ada.Provision("Ada", "Ada Co", "Kestrel")) == Result::Succeeded);
	REQUIRE(Answer(bea, world, bea.Provision("Bea", "Bea Co", "Wren")) == Result::Succeeded);
	REQUIRE(Answer(ada, world, ada.Buy("ItemFurs")) == Result::Succeeded);
	REQUIRE(
	    Answer(ada, world, ada.PostFreight("ItemFurs", "VenueBreidablik", 1, 3'000, 1, 30)) ==
	    Result::Succeeded);
	ada.Refresh();
	REQUIRE(ada.View().freight.size() == 1);
	CHECK(ada.View().freight.front().state == "Open");

	// Not Bea's to cancel nor abandon; the post's own company's, which gives the goods back.
	CHECK(Answer(bea, world, bea.CancelFreight("Freight1")) == Result::NotAuthorised);
	CHECK(Answer(bea, world, bea.AbandonFreight("Freight1")) == Result::Closed);
	CHECK(Answer(ada, world, ada.CancelFreight("Freight1")) == Result::Succeeded);
	CHECK(ada.View().freight.front().state == "Cancelled");
	CHECK(ada.View().freight.front().shipper);
	CHECK(bea.CollectFreight("Freight99").status == Receipt::Status::Refused);
	CHECK(bea.LastResult() == Result::UnknownTarget);
	CHECK(bea.DeliverFreight("Freight99").status == Receipt::Status::Refused);
	CHECK(
	    std::ranges::any_of(
	        ada.View().holdings, [](const Manifest::Client::HoldingRow &row)
	        { return row.itemId == "ItemFurs" && row.available == 1; }));
}


TEST_CASE("The client's model exchanges a ship's tank as the console's service does")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Jettison::Sim::SimWorld &world = session->World();
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*session);
	ClientModel model{world, services};
	REQUIRE(Answer(model, world, model.Provision("Ada", "Ada Co", "Kestrel")) == Result::Succeeded);
	const Manifest::Client::Screen &view = model.View();
	CHECK(view.loose.empty());

	// Every tank full, nothing to exchange.
	CHECK(Answer(model, world, model.ExchangeTank()) == Result::CapacityExceeded);

	// Fixture bootstrap: the tank drawn down. Exchanged for a full one, the removed tank's oxygen is
	// the company's at the venue, whole totes held and what is less than a tote loose, as the world has
	// it.
	Manifest::World::LifeSupport &support = world.Registry().get<Manifest::World::LifeSupport>(
	    services.identities.Require(Manifest::World::Kind::Ship, "Ship1"));
	const double full = support.tanks.front();
	support.tanks.front() = 2.5;
	CHECK(Answer(model, world, model.ExchangeTank()) == Result::Succeeded);
	CHECK(support.tanks.front() == full);
	CHECK(
	    view.ships.front().oxygen ==
	    std::llround(std::accumulate(support.tanks.begin(), support.tanks.end(), 0.0)));
	const auto &loose = model.Snapshot().companies.front().loose;
	REQUIRE(view.loose.size() == loose.size());
	for (std::size_t at = 0; at < loose.size(); ++at)
	{
		CHECK(view.loose[at].venueId == loose[at].venueId);
		CHECK(view.loose[at].itemId == loose[at].itemId);
		CHECK(view.loose[at].quantity == loose[at].quantity);
	}
	REQUIRE(view.loose.size() == 1);
	CHECK(view.loose.front().itemId == services.fleet.Content().tuning.lifeSupport.oxygenItemId);
	CHECK(view.loose.front().quantity > 0.0);
	CHECK(Answer(model, world, model.ExchangeTank()) == Result::CapacityExceeded);
}


TEST_CASE("The client's model bids for a public port's operation, its bid sealed to its company")
{
	constexpr std::string_view kNorth = "VenueGlaukosNorthPort";
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "governance"});
	Jettison::Sim::SimWorld &world = session->World();
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*session);
	ClientModel ada{world, services};
	ClientModel bea{world, services};
	REQUIRE(Answer(ada, world, ada.Provision("Ada", "Ada Co", "Kestrel")) == Result::Succeeded);
	REQUIRE(Answer(bea, world, bea.Provision("Bea", "Bea Co", "Wren")) == Result::Succeeded);
	const auto site = [&](const ClientModel &model)
	{
		const auto &sites = model.View().sites;
		const auto found = std::ranges::find(sites, kNorth, &Manifest::Client::SiteRow::venueId);
		REQUIRE(found != sites.end());
		return *found;
	};
	ada.Refresh();
	CHECK_FALSE(site(ada).publicPort);
	CHECK(ada.Snapshot().operations.empty());

	// No operation, nothing to move or bid on.
	ada.AdjustOperationBid(std::string{kNorth}, 1);
	CHECK(ada.BidOperation(std::string{kNorth}).status == Receipt::Status::Refused);
	CHECK(ada.LastResult() == Result::UnknownTarget);

	// Fixture bootstrap: a public port, its operation tendered for three days.
	const std::uint64_t days = 3;
	Manifest::World::Operation &operation = world.Registry().emplace<Manifest::World::Operation>(
	    services.identities.Require(Manifest::World::Kind::Market, std::string{kNorth}));
	operation.bidClose =
	    world.Clock().Step() +
	    days * Manifest::World::PeriodsOf(
	               world.FixedStep(), services.fleet.Content().tuning.economy.intervalSeconds)
	               .daySteps;
	ada.Refresh();
	bea.Refresh();
	CHECK(site(ada).publicPort);
	CHECK(site(ada).operatorId.empty());
	CHECK(site(ada).bidHours > 0);
	CHECK(site(ada).bidHours <= static_cast<std::int64_t>(days * 24));
	CHECK_FALSE(site(ada).bidPlaced);
	CHECK(site(ada).bidPercent == 10);

	// A press moves the share a percent; sent, it is the company's sealed bid, and Bea's own is hers.
	ada.AdjustOperationBid(std::string{kNorth}, 5);
	ada.Refresh();
	CHECK(site(ada).bidPercent == 15);
	CHECK(site(ada).bidEdited);
	CHECK(operation.bids.empty());
	CHECK(Answer(ada, world, ada.BidOperation(std::string{kNorth})) == Result::Succeeded);
	REQUIRE(operation.bids.size() == 1);
	CHECK(operation.bids.front().companyId == "Company1");
	CHECK(operation.bids.front().shareBps == 1'500);
	CHECK(site(ada).bidPlaced);
	CHECK(site(ada).bidPercent == 15);
	CHECK_FALSE(site(ada).bidEdited);
	bea.Refresh();
	CHECK_FALSE(site(bea).bidPlaced);
	CHECK(bea.Snapshot().operations.front().operation.bids.empty());
	CHECK(Answer(bea, world, bea.BidOperation(std::string{kNorth})) == Result::Succeeded);
	REQUIRE(operation.bids.size() == 2);
	ada.Refresh();
	REQUIRE(ada.Snapshot().operations.front().operation.bids.size() == 1);
	CHECK(ada.Snapshot().operations.front().operation.bids.front().shareBps == 1'500);

	// Replaced down to 12 percent, the share held within 1 to 100 percent.
	ada.AdjustOperationBid(std::string{kNorth}, -3);
	CHECK(Answer(ada, world, ada.BidOperation(std::string{kNorth})) == Result::Succeeded);
	CHECK(operation.bids.size() == 2);
	CHECK(operation.bids.front().shareBps == 1'200);
	ada.AdjustOperationBid(std::string{kNorth}, -100);
	ada.Refresh();
	CHECK(site(ada).bidPercent == 1);
	ada.AdjustOperationBid(std::string{kNorth}, 1'000);
	ada.Refresh();
	CHECK(site(ada).bidPercent == 100);

	// Past its close, it takes no bid as the command refuses it, and the screen offers none.
	while (world.Clock().Step() < operation.bidClose)
		if (world.FastForward(operation.bidClose) == 0)
			world.Step();
	ada.Refresh();
	CHECK(Answer(ada, world, ada.BidOperation(std::string{kNorth})) == Result::Closed);
}


TEST_CASE(
    "The player is told of a trip that strands the ship, the stations short of fuel and a call for "
    "some")
{
	namespace World = Manifest::World;
	constexpr const char *kPellets = "ItemFusionPellets";
	constexpr const char *kShort = "VenueNoatun";
	constexpr const char *kRefinery = "VenueHiminbjorg";
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Jettison::Sim::SimWorld &world = session->World();
	World::Identities &identities = Manifest::Host::HostedServices(*session).identities;
	ClientModel model{world, Manifest::Host::HostedServices(*session)};
	CHECK(Answer(model, world, model.Provision("Ada", "Ada Co", "Kestrel")) == Result::Succeeded);
	const Manifest::Client::Screen &view = model.View();
	CHECK(view.fuelWanted.empty());
	CHECK(view.fuelCall == 0);

	// Noatun's two totes gone, the player learns of it as its report is published.
	entt::registry &registry = world.Registry();
	Manifest::Trade::CancelAt(world, identities, World::Kind::Broker, kShort, kShort, kPellets);
	std::erase_if(
	    registry.get<World::Stock>(identities.Require(World::Kind::Broker, kShort)).holdings,
	    [&](const World::Holding &holding) { return holding.itemId == kPellets; });
	const std::uint64_t minute = std::uint64_t{60} * 60;
	const std::uint64_t published = world.Clock().Step() + 35 * minute;
	while (world.Clock().Step() < published)
		if (world.FastForward(published) == 0)
			world.Step();
	model.WatchRoutes(true);
	model.Refresh();
	REQUIRE(view.fuelWanted.size() == 1);
	const Manifest::Client::FuelWantedRow &wanted = view.fuelWanted.front();
	CHECK(wanted.venueId == kShort);
	CHECK(wanted.itemId == kPellets);
	CHECK(wanted.sellerId == kRefinery);
	CHECK(wanted.pays > 2 * wanted.costs);
	CHECK(wanted.hours > 0.0);
	CHECK(wanted.hours < 2.0);
	CHECK(wanted.ageMinutes >= 10);

	// Just over a quarter of its magazine left and no credits for a tote, it lands under one.
	const entt::entity ship = identities.Require(World::Kind::Ship, "Ship1");
	registry.get<World::Fuel>(ship).pellets = 3.1251;
	registry.get<World::Account>(identities.Require(World::Kind::CompanyAccount, "Company1")).balance =
	    1'000;
	world.Step();
	model.Refresh();
	CHECK(view.fuelCall == 0);
	const auto fuelShort = [&](std::string_view venueId)
	{
		for (const Manifest::Client::RouteGroup &group : view.routes)
			for (const Manifest::Client::RouteRow &route : group.venues)
				if (route.venueId == venueId)
				{
					CHECK(route.refusal.empty());
					return route.fuelShort;
				}
		FAIL("no such route");
		return false;
	};
	CHECK(fuelShort(kShort));
	CHECK_FALSE(fuelShort(kRefinery));

	// Under a quarter, it may call: for the 5,000 credits of a rescue and a quarter's pellets.
	registry.get<World::Fuel>(ship).pellets = 0.0;
	world.Step();
	model.Refresh();
	CHECK(view.fuelCall == 5'000 + 3'750);
	CHECK(Answer(model, world, model.CallFuel()) == Result::Succeeded);
	CHECK(registry.get<const World::Fuel>(ship).pellets == doctest::Approx(3.125));
	CHECK(view.fuelCall == 0);
	CHECK(view.fuelWanted.size() == 1);
}
