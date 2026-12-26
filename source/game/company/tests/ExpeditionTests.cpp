#include "Scenario.h"
#include "TestHelpers.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <glm/geometric.hpp>

#include <jettison/ai/Steering.h>
#include <jettison/host/Session.h>
#include <jettison/sim/SimWorld.h>
#include <jettison/sim/Snapshot.h>
#include <jettison/time/FixedStep.h>
#include <jettison/transit/Link.h>

#include <manifest/company/Company.h>
#include <manifest/content/Content.h>
#include <manifest/host/Start.h>
#include <manifest/procurement/Procurement.h>
#include <manifest/query/Query.h>
#include <manifest/space/Cruise.h>
#include <manifest/space/Gates.h>
#include <manifest/space/Lanes.h>
#include <manifest/space/Routes.h>
#include <manifest/space/StarSystem.h>
#include <manifest/trade/Economy.h>
#include <manifest/trade/Trade.h>
#include <manifest/travel/Travel.h>
#include <manifest/types/Pricing.h>
#include <manifest/world/Haulage.h>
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
namespace Procurement = Manifest::Procurement;
namespace Query = Manifest::Query;
namespace Trade = Manifest::Trade;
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
constexpr std::string_view kOriginRegion = "RegionAriadneBifrost";
constexpr std::string_view kOriginSystem = "SystemTiryns";
constexpr std::string_view kOriginGate = "GateAriadneFrontier";
constexpr std::string_view kTarget = "SystemUndina";
constexpr std::string_view kTargetGate = "GateZeliaFrontier";
const double kLightYears = std::sqrt(116.0);

// Pylos, which no lane reaches (L10), its gate site 4 light years from Ariadne's, and its outpost.
constexpr std::string_view kPylos = "SystemPylos";
constexpr std::string_view kPylosGate = "GatePenelopeFrontier";
constexpr std::string_view kVinland = "VenueVinland";

// A rival pair (L11): from Zelia's gate site, built from Miklagardr in Undina, to a site of its own in
// Pylos, the second expedition's.
constexpr std::string_view kRivalOrigin = "VenueMiklagardr";
constexpr std::string_view kRivalSite = "GateExpedition2";

// The first system a crowded world generates (L12), its first planet's gate site and empty frontier
// region.
constexpr std::string_view kFrontier = "SystemFrontier1";
constexpr std::string_view kFrontierGate = "GateFrontier1B";
constexpr std::string_view kFrontierRegion = "RegionFrontier1B";

// That region's port site (L90).
constexpr std::string_view kFrontierPort = "VenueFrontier1B";

// The region Birka serves, beside Bifrost on Ariadne, whose government a player may buy to sponsor an
// expedition (L88), and Birka, which prices every piece of its equipment, fusion pellets included.
constexpr std::string_view kRegion = "RegionAriadneBirka";
constexpr std::string_view kPublicOrigin = "VenueBirka";

constexpr std::int64_t kWealth = 10'000'000;
constexpr std::uint64_t kHour = 3'600'000;


// The stargates scenario as the host starts it, each player provisioned in order, so the n-th's
// company is Company<n> and ship Ship<n>, as rich as kWealth.
struct Hosted
{
	// The world's content overlays, which a rebuild of the same world mounts again (Either).
	std::vector<std::filesystem::path> overlays;
	std::unique_ptr<Jettison::Host::Session> session;
	Jettison::Sim::SimWorld &world{session->World()};
	Manifest::Host::Services services{Manifest::Host::HostedServices(*session)};


	// Its map grows by its crowding alone (L12), unless given other overlays: none for the scenario as
	// it ships, its regions kept open to founding (L42).
	explicit Hosted(
	    std::vector<std::string> players = {"Ada", "Bea"},
	    std::vector<std::filesystem::path> worldOverlays = {MANIFEST_CROWD_ONLY_OVERLAY})
	    : overlays{worldOverlays},
	      session{Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, overlays, "stargates"})}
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


	template <typename T>
	Result Run(
	    const Actor &actor, std::string_view command, const T &payload,
	    std::uint32_t version = Company::kVersion)
	{
		const Manifest::Command::Submitted submitted =
		    services.requests.Submit(world, actor, command, version, payload);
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
		        companyId,
		        std::string{venueId},
		        std::string{jumpPoint},
		        std::string{targetSystemId},
		        std::string{targetJumpPoint},
		        {}});
	}


	// A government's (L88), Birka's region's by default, to Pylos.
	Result FundPublic(
	    const Actor &actor = kAda, std::string_view regionId = kRegion,
	    std::string_view venueId = kPublicOrigin, std::string_view jumpPoint = kOriginGate)
	{
		return Run(
		    actor, Company::kFundExpedition,
		    Company::FundExpedition{
		        {},
		        std::string{venueId},
		        std::string{jumpPoint},
		        std::string{kPylos},
		        std::string{kPylosGate},
		        std::string{regionId}});
	}


	// Ada buys Birka's region for her company, whose government she then directs, as rich as kWealth
	// after, as its treasury is.
	void Govern()
	{
		const std::optional<std::int64_t> price = World::RegionPrice(
		    world.Registry(), services.identities, Find(Kind::Region, std::string{kRegion}), 0);
		REQUIRE(price);
		Balance("Company1") = *price;
		REQUIRE(
		    Run(kAda, Company::kBuy, Company::Buy{std::string{kRegion}, "Company1", *price}) ==
		    Result::Succeeded);
		Balance("Company1") = kWealth;
		Treasury() = kWealth;
	}


	std::int64_t &Treasury()
	{
		return world.Registry()
		    .get<World::Account>(Find(Kind::PublicAccount, std::string{kRegion}))
		    .balance;
	}


	// The tender's ID for the item that is open for the expedition.
	std::string OpenTender(std::string_view itemId, const std::string &expeditionId = "Expedition1")
	{
		for (const auto [entity, identity, tender] :
		     world.Registry().view<const World::Identity, const World::Tender>().each())
			if (tender.projectId == expeditionId && tender.itemId == itemId &&
			    tender.state == World::TenderState::Open)
				return identity.id;
		FAIL("no tender open for ", itemId);
		return {};
	}


	// What the AI issuer would offer for the goods at the expedition's venue, at its premium.
	std::int64_t Offer(const Content::ItemTotes &good)
	{
		const std::optional<std::int64_t> price =
		    Manifest::Trade::MakePricer(world, services.identities, Contents())
		        .tenderPrice(world, kPublicOrigin, good.itemId);
		REQUIRE_MESSAGE(price, good.itemId);
		const auto item = std::ranges::find(
		    Contents().gameMode.items, good.itemId, &Manifest::Core::ItemNode::itemId);
		REQUIRE(item != Contents().gameMode.items.end());
		const std::optional<std::int64_t> budget = Manifest::Trade::Budget(
		    *price, static_cast<double>(good.totes) * Content::UnitsPerTote(*item),
		    Contents().tuning.expeditions.priorityPremium);
		REQUIRE(budget);
		return *budget;
	}


	// The government tenders the goods for its expedition at its venue for the budget, and once it is
	// published Bea's company bids all of it.
	Result Publish(const Content::ItemTotes &good, std::int64_t budget)
	{
		const Content::ProcurementTuning &procurement = Contents().tuning.procurement;
		const Result published =
		    Run(kAda, Procurement::kPublish,
		        Procurement::Publish{
		            std::string{kRegion}, "Expedition1", good.itemId, std::string{kPublicOrigin},
		            good.totes, budget, procurement.minBidDays, procurement.maxDeliveryDays},
		        Procurement::kVersion);
		if (published == Result::Succeeded)
			REQUIRE(
			    Run(kBea, Procurement::kBid,
			        Procurement::Bid{OpenTender(good.itemId), "Company2", budget, 0, 0},
			        Procurement::kVersion) == Result::Succeeded);
		return published;
	}


	// Each of the goods tendered at its offer and bid on: what the budgets came to.
	std::int64_t Tender(const std::vector<Content::ItemTotes> &goods)
	{
		std::int64_t budgets = 0;
		for (const Content::ItemTotes &good : goods)
		{
			const std::int64_t budget = Offer(good);
			REQUIRE(Publish(good, budget) == Result::Succeeded);
			budgets += budget;
		}
		return budgets;
	}


	// Passes the tenders' bid close, each awarded as the step at it runs.
	void Award()
	{
		std::uint64_t close = 0;
		for (const auto [entity, tender] : world.Registry().view<const World::Tender>().each())
			if (tender.state == World::TenderState::Open)
				close = std::max(close, tender.bidClose);
		PassTo(close + 1);
	}


	// Fixture bootstrap: Bea's ship docked at the government's origin with the tender's goods aboard as
	// it delivers them to the contract, then back where it was.
	Result Supply(const std::string &tenderId)
	{
		const World::Tender &tender =
		    world.Registry().get<const World::Tender>(Find(Kind::Tender, tenderId));
		World::Ship &ship = world.Registry().get<World::Ship>(Find(Kind::Ship, "Ship2"));
		const std::string was = ship.dockedAt;
		ship.dockedAt = kPublicOrigin;
		world.Registry().get<World::Cargo>(Find(Kind::Ship, "Ship2")).lots = {
		    {tender.itemId, tender.totes}};
		const Result result =
		    Run(kBea, Procurement::kDeliver, Procurement::Deliver{tenderId, "Ship2"},
		        Procurement::kVersion);
		world.Registry().get<World::Ship>(Find(Kind::Ship, "Ship2")).dockedAt = was;
		return result;
	}


	// Each awarded tender's goods supplied, in ID order.
	void SupplyAll()
	{
		std::vector<std::string> awarded;
		for (const auto [entity, identity, tender] :
		     world.Registry().view<const World::Identity, const World::Tender>().each())
			if (tender.state == World::TenderState::Awarded)
				awarded.push_back(identity.id);
		std::ranges::sort(awarded);
		for (const std::string &id : awarded)
			REQUIRE(Supply(id) == Result::Succeeded);
	}


	Result Cancel(const Actor &actor = kAda, const std::string &expeditionId = "Expedition1")
	{
		return Run(actor, Company::kCancelExpedition, Company::CancelExpedition{expeditionId});
	}


	Result Extend(const Actor &actor = kAda, const std::string &expeditionId = "Expedition1")
	{
		return Run(actor, Company::kExtendExpedition, Company::ExtendExpedition{expeditionId});
	}


	Result Raise(
	    std::int64_t credits, const Actor &actor = kAda,
	    const std::string &expeditionId = "Expedition1")
	{
		return Run(
		    actor, Company::kRaiseExpeditionCap, Company::RaiseExpeditionCap{expeditionId, credits});
	}


	std::uint64_t DaySteps() const
	{
		return World::PeriodsOf(world.FixedStep(), Contents().tuning.economy.intervalSeconds).daySteps;
	}


	Result Launch(const Actor &actor = kAda, const std::string &expeditionId = "Expedition1")
	{
		return Run(actor, Company::kLaunchExpedition, Company::LaunchExpedition{expeditionId});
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


	World::Expedition &Expedition(const std::string &expeditionId = "Expedition1")
	{
		return world.Registry().get<World::Expedition>(Find(Kind::Expedition, expeditionId));
	}


	std::size_t Links() const
	{
		return world.Registry().view<const Jettison::Transit::Link>().size();
	}


	std::size_t SystemIndex(std::string_view systemId) const
	{
		return static_cast<std::size_t>(Contents().galaxy.Find(systemId));
	}


	// Fixture bootstrap: the ship docked at the expedition's origin with the equipment aboard as it
	// delivers it, then back where it was; Ada's at Bifrost by default.
	Result Deliver(
	    const std::string &expeditionId = "Expedition1", const Actor &actor = kAda,
	    const std::string &shipId = "Ship1", std::string_view venueId = kOrigin)
	{
		World::Ship &ship = world.Registry().get<World::Ship>(Find(Kind::Ship, shipId));
		const std::string was = ship.dockedAt;
		ship.dockedAt = venueId;
		World::Cargo &cargo = world.Registry().get<World::Cargo>(Find(Kind::Ship, shipId));
		cargo.lots.clear();
		for (const Content::ItemTotes &good : Contents().tuning.expeditions.inputs)
			cargo.lots.push_back({good.itemId, good.totes});
		std::ranges::sort(cargo.lots, {}, &World::Lot::itemId);
		const Result result =
		    Run(actor, Company::kDeliverExpedition, Company::DeliverExpedition{expeditionId, shipId});
		world.Registry().get<World::Ship>(Find(Kind::Ship, shipId)).dockedAt = was;
		if (result != Result::Succeeded)
			world.Registry().get<World::Cargo>(Find(Kind::Ship, shipId)).lots.clear();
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
	void Work(const std::string &expeditionId = "Expedition1")
	{
		const World::Periods periods =
		    World::PeriodsOf(world.FixedStep(), Contents().tuning.economy.intervalSeconds);
		PassTo(
		    Expedition(expeditionId).begun +
		    (periods.daySteps * Contents().tuning.expeditions.workDays));
	}


	// Fixture bootstrap: the company's store of the pair's crossing supplies at its origin venue.
	void Store(const std::string &companyId, std::uint64_t totes, std::string_view venueId = kOrigin)
	{
		World::Stock &stock =
		    world.Registry().get_or_emplace<World::Stock>(Find(Kind::Company, companyId));
		const std::string &item = Contents().tuning.expeditions.crossing.itemId;
		std::erase_if(
		    stock.holdings,
		    [&](const World::Holding &each) { return each.venueId == venueId && each.itemId == item; });
		if (totes > 0)
		{
			stock.holdings.push_back({std::string{venueId}, item, totes});
			std::ranges::sort(stock.holdings, {}, World::KeyOf);
		}
	}


	std::uint64_t Stored(const std::string &companyId, std::string_view venueId = kOrigin) const
	{
		const World::Holding *pHeld = World::Find(
		    world.Registry().get<World::Stock>(Find(Kind::Company, companyId)).holdings, venueId,
		    Contents().tuning.expeditions.crossing.itemId);
		return pHeld ? pHeld->available : 0;
	}


	// Ada's pair from Ariadne's gate site to Pylos's, the system no lane reaches, opened.
	void OpenPylos()
	{
		OpenPair(kPylos, kPylosGate);
	}


	// Ada's pair from Ariadne's gate site to the target's, opened.
	void OpenPair(std::string_view targetSystemId, std::string_view targetJumpPoint)
	{
		REQUIRE(
		    Fund(kAda, "Company1", kOrigin, kOriginGate, targetSystemId, targetJumpPoint) ==
		    Result::Succeeded);
		REQUIRE(Deliver() == Result::Succeeded);
		Work();
		REQUIRE(Launch() == Result::Succeeded);
		REQUIRE(Observe(Expedition().flightMilliseconds) == Result::Succeeded);
		REQUIRE(Observe(2 * kHour) == Result::Succeeded);
		REQUIRE(Expedition().phase == ExpeditionPhase::Open);
	}


	// Ada's colony on the first generated system's region, founded through her pair there. Fixture
	// bootstrap: that region of the kind of world given (L33), whatever the seed drew.
	void FoundColony(Content::WorldKind kind = Content::WorldKind::Resource)
	{
		Crowd();
		Interval();
		world.Registry().get<World::Deposits>(Find(Kind::Region, std::string{kFrontierRegion})).kind =
		    kind;
		REQUIRE(
		    Run(kAda, Company::kStartColony,
		        Company::StartColony{std::string{kFrontierRegion}, "Company1", "New Ithaca"}) ==
		    Result::Succeeded);
		Settle();
	}


	// Ada's colony started on that region supplied and founded through her pair there.
	void Settle()
	{
		OpenPair(kFrontier, kFrontierGate);
		World::Ship &ship = world.Registry().get<World::Ship>(Find(Kind::Ship, "Ship1"));
		const std::string was = ship.dockedAt;
		ship.dockedAt = kOrigin;
		World::Cargo &cargo = world.Registry().get<World::Cargo>(Find(Kind::Ship, "Ship1"));
		for (const Content::ItemTotes &good : Contents().tuning.colony.inputs)
			cargo.lots.push_back({good.itemId, good.totes});
		std::ranges::sort(cargo.lots, {}, &World::Lot::itemId);
		REQUIRE(
		    Run(kAda, Company::kDeliverColony, Company::DeliverColony{"Colony1", "Ship1"}) ==
		    Result::Succeeded);
		world.Registry().get<World::Ship>(Find(Kind::Ship, "Ship1")).dockedAt = was;
	}


	Result StartPort(const Actor &actor = kAda, const std::string &companyId = "Company1")
	{
		return Run(
		    actor, Company::kStartPort, Company::StartPort{std::string{kFrontierPort}, companyId});
	}


	// Fixture bootstrap: Ada's ship docked at the venue with the goods aboard as it delivers them to
	// the port, then back where it was.
	Result DeliverPort(const std::vector<Content::ItemTotes> &goods, std::string_view venueId = kOrigin)
	{
		World::Ship &ship = world.Registry().get<World::Ship>(Find(Kind::Ship, "Ship1"));
		const std::string was = ship.dockedAt;
		ship.dockedAt = venueId;
		World::Cargo &cargo = world.Registry().get<World::Cargo>(Find(Kind::Ship, "Ship1"));
		cargo.lots.clear();
		for (const Content::ItemTotes &good : goods)
			cargo.lots.push_back({good.itemId, good.totes});
		std::ranges::sort(cargo.lots, {}, &World::Lot::itemId);
		const Result result =
		    Run(kAda, Company::kDeliverPort, Company::DeliverPort{std::string{kFrontierPort}, "Ship1"});
		world.Registry().get<World::Ship>(Find(Kind::Ship, "Ship1")).dockedAt = was;
		world.Registry().get<World::Cargo>(Find(Kind::Ship, "Ship1")).lots.clear();
		return result;
	}


	// Ada's colony founded and its port built over it, so its market is open (L90).
	void BuildPort(Content::WorldKind kind = Content::WorldKind::Resource)
	{
		FoundColony(kind);
		OpenPort();
	}


	// The port of Ada's colony, founded, built.
	void OpenPort()
	{
		REQUIRE(StartPort() == Result::Succeeded);
		REQUIRE(DeliverPort(Contents().tuning.ports.inputs) == Result::Succeeded);
		PassTo(Port()->begun + (DaySteps() * Contents().tuning.ports.workDays) + 1);
		REQUIRE(Port()->phase == World::PortPhase::Built);
	}


	// Fixture bootstrap: Ada's ship docked at the colony's port with the goods aboard as the command
	// given runs, then back where it was, its hold emptied.
	template <typename T>
	Result AtPort(
	    const std::vector<Content::ItemTotes> &goods, std::string_view command, const T &payload,
	    std::uint32_t version = Company::kVersion)
	{
		World::Ship &ship = world.Registry().get<World::Ship>(Find(Kind::Ship, "Ship1"));
		const std::string was = ship.dockedAt;
		ship.dockedAt = kFrontierPort;
		World::Cargo &cargo = world.Registry().get<World::Cargo>(Find(Kind::Ship, "Ship1"));
		cargo.lots.clear();
		for (const Content::ItemTotes &good : goods)
			cargo.lots.push_back({good.itemId, good.totes});
		std::ranges::sort(cargo.lots, {}, &World::Lot::itemId);
		const Result result = Run(kAda, command, payload, version);
		world.Registry().get<World::Ship>(Find(Kind::Ship, "Ship1")).dockedAt = was;
		world.Registry().get<World::Cargo>(Find(Kind::Ship, "Ship1")).lots.clear();
		return result;
	}


	// Fixture bootstrap: what ships would do at the colony's port through each of the days, its broker
	// left with the stock it aims to hold of each good they bring, half of it of each its region
	// makes, but copper, a quarter more of water, below which its people wait for the price to rise,
	// and its people as well and happy as they can be.
	void LiveFor(std::uint64_t days)
	{
		entt::registry &registry = world.Registry();
		for (std::uint64_t day = 0; day < days; ++day)
		{
			World::Stock &broker =
			    registry.get<World::Stock>(Find(Kind::Broker, std::string{kFrontierPort}));
			for (const Content::MarketEntry &row :
			     Content::FindVenue(Contents(), kFrontierPort)->market)
			{
				if (row.itemId == "ItemCopper")
					continue;
				std::uint64_t left = row.production > 0.0 ? row.stock / 2 : row.stock;
				if (row.itemId == "ItemDrinkingWater")
					left = row.stock + row.stock / 4;
				const auto held =
				    std::ranges::find(broker.holdings, row.itemId, &World::Holding::itemId);
				if (held == broker.holdings.end())
					broker.holdings.push_back({std::string{kFrontierPort}, row.itemId, left, 0});
				else
					held->available = left;
			}
			std::ranges::sort(broker.holdings, {}, World::KeyOf);
			World::Region &people =
			    registry.get<World::Region>(Find(Kind::Region, std::string{kFrontierRegion}));
			people.health = 100.0;
			people.happiness = 100.0;
			PassTo(world.Clock().Step() + DaySteps());
		}
	}


	Result QueueWork(const std::string &projectId, std::string_view regionId = kFrontierRegion)
	{
		return Run(
		    kAda, Procurement::kQueue, Procurement::Queue{std::string{regionId}, projectId},
		    Procurement::kVersion);
	}


	// The colony's project queued by its director, tendered from its treasury, its goods delivered by
	// Ada's own company and worked to its end.
	void Develop(const std::string &projectId)
	{
		entt::registry &registry = world.Registry();
		const std::string region{kFrontierRegion};
		REQUIRE(QueueWork(projectId) == Result::Succeeded);
		REQUIRE(
		    Run(kAda, Procurement::kSetDevelopment, Procurement::SetDevelopment{region, true, kWealth},
		        Procurement::kVersion) == Result::Succeeded);
		const auto phase = [&]
		{
			return registry
			    .get<const World::Project>(Find(Kind::Project, World::ProjectId(region, projectId)))
			    .phase;
		};
		constexpr int kMostDays = 14;
		for (int day = 0; day < kMostDays && phase() != World::ProjectPhase::Done; ++day)
		{
			std::vector<std::pair<std::string, World::Tender>> tenders;
			for (const auto [entity, identity, tender] :
			     registry.view<const World::Identity, const World::Tender>().each())
				if (tender.regionId == region && tender.projectId == projectId)
					tenders.emplace_back(identity.id, tender);
			std::ranges::sort(tenders, {}, &std::pair<std::string, World::Tender>::first);
			for (const auto &[id, tender] : tenders)
				if (tender.state == World::TenderState::Open && world.Clock().Step() < tender.bidClose)
					(void)Run(
					    kAda, Procurement::kBid, Procurement::Bid{id, "Company1", tender.budget},
					    Procurement::kVersion);
				else if (tender.state == World::TenderState::Awarded)
					REQUIRE(
					    AtPort(
					        {{tender.itemId, tender.totes}}, Procurement::kDeliver,
					        Procurement::Deliver{id, "Ship1"},
					        Procurement::kVersion) == Result::Succeeded);
			LiveFor(1);
		}
		REQUIRE_MESSAGE(phase() == World::ProjectPhase::Done, projectId);
	}


	// What the colony's employer makes of the item a day, in its unit, at the rate its batch under way
	// is worked for an hour, its people well and happy.
	double MadePerDay(const std::string &itemId)
	{
		entt::registry &registry = world.Registry();
		const auto progress = [&]
		{
			const auto &batches =
			    registry
			        .get<const World::Production>(Find(Kind::Employer, std::string{kFrontierRegion}))
			        .batches;
			const auto batch = std::ranges::find(batches, itemId, &World::Batch::itemId);
			return batch == batches.end() ? 0.0 : batch->progress;
		};
		const auto &market = Content::FindVenue(Contents(), kFrontierPort)->market;
		const auto row = std::ranges::find(market, itemId, &Content::MarketEntry::itemId);
		REQUIRE(row != market.end());
		constexpr int kMostHours = 24;
		constexpr double kSecondsPerHour = 3'600.0;
		for (int hour = 0; hour < kMostHours; ++hour)
		{
			World::Region &people =
			    registry.get<World::Region>(Find(Kind::Region, std::string{kFrontierRegion}));
			people.health = 100.0;
			people.happiness = 100.0;
			const double before = progress();
			PassTo(world.Clock().Step() + DaySteps() / 24);

			// A batch finished within the hour, or none under way, tells nothing.
			if (before > 0.0 && progress() > before)
				return row->production * (progress() - before) / kSecondsPerHour;
		}
		FAIL("no batch was worked through an hour");
		return 0.0;
	}


	// The colony's people's need of staples a day, as many as they are now.
	double StapleNeed() const
	{
		CHECK(
		    world.Registry().get<const World::Colony>(Find(Kind::Colony, "Colony1")).phase ==
		    World::ColonyPhase::Founded);
		const auto &needs = Contents().tuning.needs;
		return std::ranges::find(needs, "NeedStapleFood", &Content::NeedDefinition::needId)
		           ->perThousandPerDay *
		       world.Registry()
		           .get<const World::Region>(Find(Kind::Region, std::string{kFrontierRegion}))
		           .population /
		       1'000.0;
	}


	Result AbandonPort()
	{
		return Run(kAda, Company::kAbandonPort, Company::AbandonPort{std::string{kFrontierPort}});
	}


	const World::Construction *Port() const
	{
		return world.Registry().try_get<const World::Construction>(
		    Find(Kind::Market, std::string{kFrontierPort}));
	}


	// The credits the port holds as it starts: its cost less its charge, and its colony's capital.
	std::int64_t Reserved() const
	{
		const Content::PortTuning &ports = Contents().tuning.ports;
		return ports.cost - (ports.cost * ports.mobilisationBps / 10'000) +
		       Contents().tuning.colony.capital.Total();
	}


	// Bea's rival pair from Zelia's gate site to a site of its own in Pylos, beside Ada's, funded,
	// equipped, worked and launched.
	void LaunchRival()
	{
		REQUIRE(Fund(kBea, "Company2", kRivalOrigin, kTargetGate, kPylos, "") == Result::Succeeded);
		REQUIRE(Expedition("Expedition2").targetJumpPoint == kRivalSite);
		REQUIRE(Deliver("Expedition2", kBea, "Ship2", kRivalOrigin) == Result::Succeeded);
		Work("Expedition2");
		REQUIRE(Launch(kBea, "Expedition2") == Result::Succeeded);
	}


	// Fixture bootstrap: a thousand people in each region, fewer than the frontier's for each ship.
	void Crowd()
	{
		for (auto [entity, region] : world.Registry().view<World::Region>().each())
			region.population = 1'000.0;
	}


	// The last step of the frontier's interval the world is in.
	std::uint64_t IntervalEnd() const
	{
		const World::Periods periods =
		    World::PeriodsOf(world.FixedStep(), Contents().tuning.economy.intervalSeconds);
		return World::LastStepOf(
		    world.Clock().Step(), periods.daySteps * Contents().tuning.frontier.intervalDays);
	}


	// Through the frontier's interval, its last step run.
	void Interval()
	{
		PassTo(IntervalEnd() + 1);
	}


	const Space::GeneratedSystem *Generated(std::string_view systemId = kFrontier) const
	{
		return Space::GeneratedOf(world.Registry(), Jettison::Sim::FrameId(systemId));
	}


	std::size_t GeneratedCount() const
	{
		return world.Registry().view<const Space::GeneratedSystem>().size();
	}


	Result LaunchWith(std::uint32_t regions)
	{
		return Run(kHost, Company::kLaunchRegions, Company::LaunchRegions{regions});
	}


	// The share of the world's regions no one governs.
	double ShareOpen() const
	{
		double open = 0.0;
		double all = 0.0;
		for (const auto [entity, region] : world.Registry().view<const World::Region>().each())
		{
			open += region.governorId.empty() ? 1.0 : 0.0;
			all += 1.0;
		}
		return open / all;
	}


	// Fixture bootstrap: every region no one governs founded, by a polity of the scenario's.
	void GovernAll()
	{
		const std::string council =
		    world.Registry()
		        .get<const World::Region>(Find(Kind::Region, std::string{kOriginRegion}))
		        .governorId;
		for (auto [entity, region] : world.Registry().view<World::Region>().each())
			if (region.governorId.empty())
				region.governorId = council;
	}


	// The way the ship would take to the venue now, round the pairs that refuse it.
	std::optional<Manifest::Travel::Itinerary> Plan(const std::string &shipId, std::string_view venueId)
	{
		const entt::registry &registry = world.Registry();
		const entt::entity ship = Find(Kind::Ship, shipId);
		return Manifest::Travel::Plan(
		    registry, Contents(), registry.get<const Jettison::Sim::InFrame>(ship).frame,
		    registry.get<const Jettison::Sim::Transform>(ship).position,
		    registry.get<const World::Ship>(ship).dockedAt, venueId, false, ship);
	}


	Result Go(const Actor &actor, const std::string &shipId, std::string_view venueId)
	{
		return Run(
		    actor, Manifest::Travel::kTravel, Manifest::Travel::Travel{shipId, std::string{venueId}},
		    Manifest::Travel::kVersion);
	}


	const World::Journey &Journey(const std::string &shipId)
	{
		return world.Registry().get<World::Journey>(Find(Kind::Ship, shipId));
	}


	// Flies the ship's journey to its end, fast-forwarding, within a day.
	void Fly(const std::string &shipId)
	{
		const std::uint64_t until =
		    world.Clock().Step() +
		    Jettison::Time::StepsFor(86'400.0, world.FixedStep(), Jettison::Time::StepRounding::Up)
		        .value();
		while (!Journey(shipId).Ended() && world.Clock().Step() < until)
		{
			if (world.FastForward(until) == 0)
				world.Step();
			(void)world.Events().Take();
		}
		REQUIRE(Journey(shipId).leg == World::Leg::Arrived);
	}


	// What the ship's company owes where it is docked, paid as its next journey starts.
	std::int64_t Owed(const std::string &shipId)
	{
		const auto *pArrears = world.Registry().try_get<World::Arrears>(Find(Kind::Ship, shipId));
		return pArrears ? pArrears->owed : 0;
	}


	std::int64_t DockingFee(const std::string &shipId, std::string_view venueId)
	{
		const entt::registry &registry = world.Registry();
		return World::Find(
		           registry.get<World::Fees>(Find(Kind::Market, std::string{venueId})),
		           Content::FeeClass(
		               Contents(), registry.get<World::Ship>(Find(Kind::Ship, shipId)).hullId))
		    ->docking;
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


// The event replayed from a save before it lands on the same world, and a save after it loads as it
// is.
void Either(Hosted &hosted, const auto &event)
{
	const auto reloaded = [&hosted](const std::vector<std::byte> &save)
	{
		auto loaded = std::make_unique<Hosted>(std::vector<std::string>{"Ada", "Bea"}, hosted.overlays);
		loaded->world.Load(save);
		return loaded;
	};
	const std::vector<std::byte> before = hosted.world.Save();
	REQUIRE(event(hosted) == Result::Succeeded);
	const auto replayed = reloaded(before);
	REQUIRE(event(*replayed) == Result::Succeeded);
	CHECK(replayed->world.StateHash() == hosted.world.StateHash());
	CHECK(replayed->Expedition() == hosted.Expedition());
	const auto loaded = reloaded(hosted.world.Save());
	CHECK(loaded->world.StateHash() == hosted.world.StateHash());
	CHECK(loaded->Expedition() == hosted.Expedition());
}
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
	CHECK(hosted.Expedition().reserved == held - (tuning.services * tuning.mobilisationBps / 10'000));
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
	CHECK_FALSE(
	    Space::ExitThrough(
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

	// Both sponsors, no deadline, or credits held once cancelled (L88).
	expedition = kept;
	expedition.regionId = kRegion;
	refused();
	expedition = kept;
	expedition.deadline = 0;
	refused();
	expedition = kept;
	expedition.phase = ExpeditionPhase::Cancelled;
	refused();
}


TEST_CASE("A ship crosses an open pair to a system no lane reaches, paying its fares and supplies")
{
	Hosted hosted;
	const Content::ContentSet &content = hosted.Contents();
	const entt::registry &registry = hosted.world.Registry();
	const entt::entity bea = hosted.Find(Kind::Ship, "Ship2");
	const auto plan = [&]
	{
		return Manifest::Travel::Plan(
		    registry, content, registry.get<const Jettison::Sim::InFrame>(bea).frame,
		    registry.get<const Jettison::Sim::Transform>(bea).position,
		    registry.get<const World::Ship>(bea).dockedAt, kVinland, false, bea);
	};

	// Before the pair, no way there.
	CHECK_FALSE(plan());
	CHECK(hosted.Go(kBea, "Ship2", kVinland) == Result::NoCourse);
	hosted.OpenPylos();

	// The pair's gates are Ada's: she scales their fares, Bea cannot.
	const auto fareOf = [&](std::string_view systemId, std::string_view gate) -> const World::GateFare &
	{
		return registry.get<const World::GateFare>(
		    Space::Gates::FindGate(registry, Jettison::Sim::FrameId(systemId), gate));
	};
	CHECK(fareOf(kOriginSystem, kOriginGate).companyId == "Company1");
	CHECK(fareOf(kPylos, kPylosGate).companyId == "Company1");
	CHECK(fareOf(kPylos, kPylosGate).operatorId.empty());
	const auto scale = [&](const Actor &actor, int scaleBps)
	{
		return hosted.Run(
		    actor, Manifest::Travel::kSetFareScale,
		    Manifest::Travel::SetFareScale{std::string{kOriginGate}, scaleBps},
		    Manifest::Travel::kVersion);
	};
	CHECK(scale(kBea, 20'000) == Result::NotAuthorised);
	REQUIRE(scale(kAda, 20'000) == Result::Succeeded);

	// Routed through Ariadne and the pair, at twice the pair's toll in, and its return held at the far
	// gate's fare; a crossing of 4 light years takes a tote of pellets, and the return's one more.
	const auto way = plan();
	REQUIRE(way);
	REQUIRE(way->jumps.size() == 2);
	CHECK(way->jumps[1].gate == kOriginGate);
	CHECK(way->jumps[1].arrivalGate == kPylosGate);
	const std::int64_t pairToll = std::llround(4.0 * 110.0);
	CHECK(way->jumps[1].toll == 2 * pairToll);
	hosted.Store("Company1", 1);
	CHECK(hosted.Go(kBea, "Ship2", kVinland) == Result::InsufficientStock);
	hosted.Store("Company1", 5);
	const std::int64_t fee = hosted.DockingFee("Ship2", kVinland);
	const std::int64_t tolls = way->jumps[0].toll + way->jumps[1].toll;
	const std::int64_t ada = hosted.Balance("Company1");
	const std::int64_t bea1 = hosted.Balance("Company2") - hosted.Owed("Ship2");
	REQUIRE(hosted.Go(kBea, "Ship2", kVinland) == Result::Succeeded);
	CHECK(hosted.Balance("Company2") == bea1 - fee - tolls - pairToll);
	CHECK(hosted.Balance("Company1") == ada + (2 * pairToll) - (2 * pairToll * 2'000 / 10'000));
	CHECK(hosted.Stored("Company1") == 3);
	REQUIRE(hosted.Expedition().returns.size() == 1);
	CHECK(
	    hosted.Expedition().returns[0] ==
	    World::PairReturn{"Ship2", std::string{kPylosGate}, pairToll, 1});
	hosted.Fly("Ship2");
	CHECK(registry.get<const World::Ship>(bea).dockedAt == kVinland);
	CHECK(registry.get<const Jettison::Sim::InFrame>(bea).frame == Jettison::Sim::FrameId(kPylos));

	// Barred after it entered, it still goes back, once, at the fare it holds, whatever the fare now.
	REQUIRE(
	    hosted.Run(kAda, Company::kSetPairBans, Company::SetPairBans{"Expedition1", {"Company2"}}) ==
	    Result::Succeeded);
	REQUIRE(
	    hosted.Run(
	        kAda, Manifest::Travel::kSetFareScale,
	        Manifest::Travel::SetFareScale{std::string{kPylosGate}, 30'000},
	        Manifest::Travel::kVersion) == Result::Succeeded);
	const std::int64_t back = hosted.DockingFee("Ship2", kOrigin);
	const std::int64_t bea2 = hosted.Balance("Company2") - hosted.Owed("Ship2");
	const std::int64_t ada2 = hosted.Balance("Company1");
	REQUIRE(hosted.Go(kBea, "Ship2", kOrigin) == Result::Succeeded);
	CHECK(hosted.Balance("Company2") == bea2 - back);
	CHECK(hosted.Balance("Company1") == ada2 + pairToll - (pairToll * 2'000 / 10'000));
	CHECK(hosted.Stored("Company1") == 3);
	CHECK(hosted.Expedition().returns.empty());
	hosted.Fly("Ship2");

	// A return mints none: barred, it may not cross again, and its route says so.
	CHECK(hosted.Go(kBea, "Ship2", kVinland) == Result::NotAuthorised);
	CHECK_FALSE(plan());
	REQUIRE(
	    hosted.Run(kAda, Company::kSetPairBans, Company::SetPairBans{"Expedition1", {}}) ==
	    Result::Succeeded);
	CHECK(plan());
}


TEST_CASE("An outage refuses a pair's crossings until the running clock ends it, keeping its returns")
{
	Hosted hosted;
	hosted.OpenPylos();
	hosted.Store("Company1", 10);
	const auto outage = [&](const Actor &actor, double hours)
	{
		return hosted.Run(actor, Company::kSetPairOutage, Company::SetPairOutage{"Expedition1", hours});
	};
	CHECK(outage(kBea, 1.0) == Result::NotAuthorised);
	CHECK(outage(kAda, -1.0) == Result::InvalidQuantity);
	CHECK(outage(kAda, std::nan("")) == Result::InvalidQuantity);
	CHECK(
	    hosted.Run(kAda, Company::kSetPairOutage, Company::SetPairOutage{"Expedition9", 1.0}) ==
	    Result::UnknownTarget);

	// Bea's ship goes out before it; Ada's is refused new passage while it lasts.
	REQUIRE(hosted.Go(kBea, "Ship2", kVinland) == Result::Succeeded);
	hosted.Fly("Ship2");
	REQUIRE(outage(kAda, 3.0) == Result::Succeeded);
	CHECK(hosted.Expedition().outageUntil > 0);
	CHECK(hosted.Go(kAda, "Ship1", kVinland) == Result::Closed);
	CHECK(hosted.Go(kBea, "Ship2", kOrigin) == Result::Closed);
	CHECK(hosted.Expedition().returns.size() == 1);

	// Stepping does not end it; the running clock does, and the return is used after.
	hosted.PassTo(hosted.world.Clock().Step() + 1'000'000);
	CHECK(hosted.Go(kBea, "Ship2", kOrigin) == Result::Closed);
	REQUIRE(hosted.Observe((3 * kHour) - 1) == Result::Succeeded);
	CHECK(hosted.Go(kBea, "Ship2", kOrigin) == Result::Closed);
	REQUIRE(hosted.Observe(1) == Result::Succeeded);
	CHECK(hosted.Expedition().outageUntil == 0);
	const std::int64_t bea = hosted.Balance("Company2") - hosted.Owed("Ship2");
	REQUIRE(hosted.Go(kBea, "Ship2", kOrigin) == Result::Succeeded);
	CHECK(hosted.Balance("Company2") == bea - hosted.DockingFee("Ship2", kOrigin));
	CHECK(hosted.Expedition().returns.empty());

	// One under way waits at the gate through an outage begun as it flies, and crosses as it ends.
	hosted.Fly("Ship2");
	REQUIRE(hosted.Go(kAda, "Ship1", kVinland) == Result::Succeeded);
	REQUIRE(outage(kAda, 1.0) == Result::Succeeded);
	const std::uint64_t day =
	    hosted.world.Clock().Step() +
	    Jettison::Time::StepsFor(86'400.0, hosted.world.FixedStep(), Jettison::Time::StepRounding::Up)
	        .value();
	while (
	    hosted.Journey("Ship1").leg != World::Leg::Transiting ||
	    !hosted.world.Registry().all_of<Jettison::Sim::InFrame>(hosted.Find(Kind::Ship, "Ship1")) ||
	    hosted.world.Registry().get<Jettison::Sim::InFrame>(hosted.Find(Kind::Ship, "Ship1")).frame !=
	        Jettison::Sim::FrameId(kOriginSystem))
	{
		REQUIRE(hosted.world.Clock().Step() < day);
		if (hosted.world.FastForward(day) == 0)
			hosted.world.Step();
		(void)hosted.world.Events().Take();
	}
	hosted.PassTo(hosted.world.Clock().Step() + 10'000);
	CHECK(hosted.Journey("Ship1").leg == World::Leg::Transiting);
	CHECK(
	    hosted.world.Registry().get<Jettison::Sim::InFrame>(hosted.Find(Kind::Ship, "Ship1")).frame ==
	    Jettison::Sim::FrameId(kOriginSystem));
	REQUIRE(hosted.Observe(kHour) == Result::Succeeded);
	hosted.Fly("Ship1");
	CHECK(
	    hosted.world.Registry().get<World::Ship>(hosted.Find(Kind::Ship, "Ship1")).dockedAt ==
	    kVinland);
}


TEST_CASE("A pair commissioned in an outage is Blocked, and opens once as it ends, across a stop")
{
	Hosted hosted;
	REQUIRE(
	    hosted.Fund(kAda, "Company1", kOrigin, kOriginGate, kPylos, kPylosGate) == Result::Succeeded);
	REQUIRE(
	    hosted.Run(kAda, Company::kSetPairOutage, Company::SetPairOutage{"Expedition1", 1.0}) ==
	    Result::Closed);
	REQUIRE(hosted.Deliver() == Result::Succeeded);
	hosted.Work();
	REQUIRE(hosted.Launch() == Result::Succeeded);
	REQUIRE(hosted.Observe(hosted.Expedition().flightMilliseconds) == Result::Succeeded);
	REQUIRE(
	    hosted.Run(kAda, Company::kSetPairOutage, Company::SetPairOutage{"Expedition1", 5.0}) ==
	    Result::Succeeded);
	REQUIRE(hosted.Observe(2 * kHour) == Result::Succeeded);
	CHECK(hosted.Expedition().phase == ExpeditionPhase::Blocked);
	CHECK(hosted.Links() == 0);

	// Stopped and started again: the time it was down counts for nothing, nor does stepping.
	auto restarted = std::make_unique<Hosted>();
	restarted->world.Load(hosted.world.Save());
	restarted->PassTo(restarted->world.Clock().Step() + 1'000'000);
	CHECK(restarted->Expedition().phase == ExpeditionPhase::Blocked);
	REQUIRE(restarted->Observe((3 * kHour) - 1) == Result::Succeeded);
	CHECK(restarted->Expedition().phase == ExpeditionPhase::Blocked);

	// The observation that ends it opens the pair, the same replayed from the save before it, and
	// only once however often it is observed after.
	const std::vector<std::byte> before = restarted->world.Save();
	REQUIRE(restarted->Observe(1) == Result::Succeeded);
	CHECK(restarted->Expedition().phase == ExpeditionPhase::Open);
	CHECK(restarted->Links() == 1);
	Hosted replayed;
	replayed.world.Load(before);
	REQUIRE(replayed.Observe(1) == Result::Succeeded);
	CHECK(replayed.world.StateHash() == restarted->world.StateHash());
	REQUIRE(restarted->Observe(kHour) == Result::Succeeded);
	CHECK(restarted->Links() == 1);
	Hosted loaded;
	loaded.world.Load(restarted->world.Save());
	CHECK(loaded.Expedition() == restarted->Expedition());
	CHECK(loaded.Links() == 1);
}


TEST_CASE("Saves either side of a pair's crossing load as they were, and fly on to the same world")
{
	Hosted hosted;
	hosted.OpenPylos();
	hosted.Store("Company1", 4);

	// Admitted: replayed from the save before, and loaded from the one after, alike.
	const std::vector<std::byte> before = hosted.world.Save();
	REQUIRE(hosted.Go(kBea, "Ship2", kVinland) == Result::Succeeded);
	Hosted replayed;
	replayed.world.Load(before);
	REQUIRE(replayed.Go(kBea, "Ship2", kVinland) == Result::Succeeded);
	CHECK(replayed.world.StateHash() == hosted.world.StateHash());

	// Saved on the pair's link and loaded into another world, it arrives as the one saved does.
	const entt::entity ship = hosted.Find(Kind::Ship, "Ship2");
	const std::uint64_t day =
	    hosted.world.Clock().Step() +
	    Jettison::Time::StepsFor(86'400.0, hosted.world.FixedStep(), Jettison::Time::StepRounding::Up)
	        .value();
	const auto onPair = [&]
	{
		const auto *pLane = hosted.world.Registry().try_get<Space::OnLane>(ship);
		return pLane && pLane->departure == kOriginGate;
	};
	while (!onPair())
	{
		REQUIRE(hosted.world.Clock().Step() < day);
		if (hosted.world.FastForward(day) == 0)
			hosted.world.Step();
		(void)hosted.world.Events().Take();
	}
	Hosted loaded;
	loaded.world.Load(hosted.world.Save());
	CHECK(loaded.Expedition() == hosted.Expedition());
	hosted.Fly("Ship2");
	loaded.Fly("Ship2");
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
	CHECK(
	    loaded.world.Registry().get<World::Ship>(loaded.Find(Kind::Ship, "Ship2")).dockedAt ==
	    kVinland);
}


TEST_CASE("A ship that leaves a pair's far system another way has its held return given back")
{
	// Fixture bootstrap: Bea's ship at Bifrost holding a return into Pylos, as a ship that came out of
	// Pylos would; Tiryns's lanes are another way out.
	Hosted hosted;
	hosted.OpenPylos();
	hosted.Store("Company1", 3);
	World::Ship &ship = hosted.world.Registry().get<World::Ship>(hosted.Find(Kind::Ship, "Ship2"));
	REQUIRE(hosted.Go(kBea, "Ship2", kOrigin) == Result::Succeeded);
	hosted.Fly("Ship2");
	REQUIRE(ship.dockedAt == kOrigin);
	hosted.Expedition().returns.push_back({"Ship2", std::string{kOriginGate}, 500, 1});
	const std::int64_t bea = hosted.Balance("Company2") - hosted.Owed("Ship2");
	REQUIRE(hosted.Go(kBea, "Ship2", "VenueKaupangr") == Result::Succeeded);
	CHECK(hosted.Expedition().returns.empty());
	CHECK(hosted.Stored("Company1") == 4);
	const std::int64_t paid = bea - hosted.Balance("Company2");
	CHECK(
	    paid == hosted.DockingFee("Ship2", "VenueKaupangr") +
	                std::llround(
	                    Space::LightYears(
	                        hosted.Contents().galaxy, hosted.SystemIndex("SystemAlba"),
	                        hosted.SystemIndex(kOriginSystem)) *
	                    110.0) -
	                500);
}


TEST_CASE("A ship sold has its held return through a pair given back (L48)")
{
	// Fixture bootstrap: Bifrost with a dry dock, and Bea's second ship, bought there, holding a return
	// into Pylos.
	Hosted hosted;
	hosted.OpenPylos();
	hosted.Store("Company1", 3);
	hosted.world.Registry()
	    .get_or_emplace<World::Systems>(hosted.Find(Kind::Market, std::string{kOrigin}))
	    .fitted = {{"SkillYardDrydock", 1}, {"SkillYardOutfitting", 1}};
	REQUIRE(
	    hosted.Run(
	        kBea, Company::kBuyShip,
	        Company::BuyShip{std::string{kOrigin}, "HullLoneTraderStarter", 60'000}) ==
	    Result::Succeeded);
	hosted.Expedition().returns.push_back({"Ship3", std::string{kOriginGate}, 500, 1});
	const std::int64_t before = hosted.Balance("Company2");
	REQUIRE(hosted.Run(kBea, Company::kSellShip, Company::SellShip{"Ship3"}) == Result::Succeeded);
	CHECK(hosted.Balance("Company2") == before + 30'000 + 500);
	CHECK(hosted.Expedition().returns.empty());
	CHECK(hosted.Stored("Company1") == 4);
	hosted.world.Step();

	// A save names no return of a ship it has not.
	const std::vector<std::byte> save = hosted.world.Save();
	Hosted loaded;
	loaded.world.Load(save);
	loaded.world.Step();
	hosted.world.Step();
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
}


TEST_CASE(
    "A pair's owner bars only companies the world holds, and a save that breaks a pair's rules "
    "does not load")
{
	Hosted hosted;
	hosted.OpenPylos();
	const auto ban = [&](const Actor &actor, std::vector<std::string> banned)
	{
		return hosted.Run(
		    actor, Company::kSetPairBans, Company::SetPairBans{"Expedition1", std::move(banned)});
	};
	CHECK(ban(kAda, {"Company9"}) == Result::UnknownTarget);
	CHECK(ban(kAda, {"Company2", "Company2"}) == Result::UnknownTarget);
	CHECK(ban(kBea, {"Company1"}) == Result::NotAuthorised);
	CHECK(hosted.Expedition().banned.empty());
	REQUIRE(ban(kAda, {"Company2", "Company1"}) == Result::Succeeded);
	CHECK(hosted.Expedition().banned == std::vector<std::string>{"Company1", "Company2"});

	World::Expedition &expedition = hosted.Expedition();
	const World::Expedition kept = expedition;
	const auto refused = [&]
	{
		Hosted loaded;
		CHECK_THROWS(loaded.world.Load(hosted.world.Save()));
	};
	expedition.banned = {"Company2", "Company1"};
	refused();
	expedition = kept;
	expedition.banned = {"Company9"};
	refused();
	expedition = kept;
	expedition.returns = {{"Ship9", std::string{kPylosGate}, 1, 1}};
	refused();
	expedition = kept;
	expedition.returns = {{"Ship2", "GateNowhere", 1, 1}};
	refused();
	expedition = kept;
	expedition.returns = {{"Ship2", std::string{kPylosGate}, 1, 0}};
	refused();
	expedition = kept;
	expedition.phase = ExpeditionPhase::Blocked;
	expedition.returns = {{"Ship2", std::string{kPylosGate}, 1, 1}};
	refused();
}


TEST_CASE(
    "A rival pair into a connected system makes its own gate site, and routes round a pair barring")
{
	Hosted hosted;
	const entt::registry &registry = hosted.world.Registry();
	const std::uint64_t pylos = Jettison::Sim::FrameId(kPylos);
	hosted.OpenPylos();

	// Barred from Ada's pair, Bea has no way to Pylos; the ban does not stop her own expedition there.
	REQUIRE(
	    hosted.Run(kAda, Company::kSetPairBans, Company::SetPairBans{"Expedition1", {"Company2"}}) ==
	    Result::Succeeded);
	CHECK_FALSE(hosted.Plan("Ship2", kVinland));
	CHECK(hosted.Go(kBea, "Ship2", kVinland) == Result::NotAuthorised);
	CHECK(
	    hosted.Fund(kBea, "Company2", kRivalOrigin, kTargetGate, kPylos, kPylosGate) ==
	    Result::SiteTaken);
	hosted.LaunchRival();
	CHECK(Space::Gates::FindGate(registry, pylos, kRivalSite) == entt::null);
	CHECK_FALSE(Space::SitesOf(registry, pylos));

	// It comes out at a site its carrier makes round Penelope, as Pylos's own is, and its gate with it;
	// nothing joins it yet, and Ada's pair is as it was.
	REQUIRE(hosted.Observe(hosted.Expedition("Expedition2").flightMilliseconds) == Result::Succeeded);
	CHECK(hosted.Expedition("Expedition2").phase == ExpeditionPhase::Commissioning);
	const Space::GateSites *pSites = Space::SitesOf(registry, pylos);
	REQUIRE(pSites);
	REQUIRE(pSites->sites.size() == 1);
	CHECK(pSites->sites[0].name == kRivalSite);
	CHECK(pSites->sites[0].parent == "PlanetPenelope");
	CHECK(pSites->sites[0].kind == Space::BodyKind::JumpPoint);
	const entt::entity site = Space::Gates::FindGate(registry, pylos, kRivalSite);
	const entt::entity first = Space::Gates::FindGate(registry, pylos, kPylosGate);
	REQUIRE(site != entt::null);
	CHECK(
	    glm::distance(
	        registry.get<const Jettison::Sim::Transform>(site).position,
	        registry.get<const Jettison::Sim::Transform>(first).position) > 1'000'000.0);
	CHECK(
	    registry.get<const Jettison::Sim::InFrame>(hosted.Find(Kind::Expedition, "Expedition2"))
	        .frame == pylos);
	CHECK(hosted.Links() == 1);
	CHECK_FALSE(hosted.Plan("Ship2", kVinland));
	CHECK(hosted.Expedition().phase == ExpeditionPhase::Open);
	CHECK(registry.get<const World::GateFare>(first).companyId == "Company1");

	// Open: a second link, its gates Bea's, and Bea's way to Pylos round Ada's pair, by Undina and her
	// own; Ada, whom nothing bars, keeps to her quicker one.
	REQUIRE(hosted.Observe(2 * kHour) == Result::Succeeded);
	CHECK(hosted.Expedition("Expedition2").phase == ExpeditionPhase::Open);
	CHECK(hosted.Links() == 2);
	CHECK(registry.get<const World::GateFare>(site).companyId == "Company2");
	const auto way = hosted.Plan("Ship2", kVinland);
	REQUIRE(way);
	REQUIRE(way->jumps.size() >= 2);
	CHECK(way->jumps.back().gate == kTargetGate);
	CHECK(way->jumps.back().arrivalGate == kRivalSite);
	const auto ada = hosted.Plan("Ship1", kVinland);
	REQUIRE(ada);
	CHECK(ada->jumps.back().gate == kOriginGate);

	// Bea goes by it, its supplies from her store at Miklagardr, her return held at her own gate, and
	// keeps to the route she was admitted on.
	hosted.Store("Company2", 10, kRivalOrigin);
	REQUIRE(hosted.Go(kBea, "Ship2", kVinland) == Result::Succeeded);
	std::vector<std::string> route;
	for (const Content::Jump &jump : way->jumps)
		route.push_back(jump.gate);
	CHECK(hosted.Journey("Ship2").route == route);
	CHECK(hosted.Stored("Company2", kRivalOrigin) == 6);
	REQUIRE(hosted.Expedition("Expedition2").returns.size() == 1);
	CHECK(hosted.Expedition("Expedition2").returns[0].gateId == kRivalSite);
	CHECK(hosted.Expedition().returns.empty());
	hosted.Fly("Ship2");
	CHECK(registry.get<const World::Ship>(hosted.Find(Kind::Ship, "Ship2")).dockedAt == kVinland);
	CHECK(hosted.Journey("Ship2").route == route);

	// And back out through the gate her carrier made, on the return she holds there: Ada's pair still
	// bars her.
	const std::int64_t bea = hosted.Balance("Company2") - hosted.Owed("Ship2");
	const auto back = hosted.Plan("Ship2", kRivalOrigin);
	REQUIRE(back);
	REQUIRE(!back->jumps.empty());
	CHECK(back->jumps[0].gate == kRivalSite);
	std::int64_t tolls = 0;
	for (std::size_t at = 1; at < back->jumps.size(); ++at)
		tolls += back->jumps[at].toll;
	REQUIRE(hosted.Go(kBea, "Ship2", kRivalOrigin) == Result::Succeeded);

	// The fare held for her gate is paid to its owner, her own company, less the regions' tax.
	const std::int64_t earned = back->jumps[0].toll - (back->jumps[0].toll * 2'000 / 10'000);
	CHECK(
	    hosted.Balance("Company2") == bea - tolls - hosted.DockingFee("Ship2", kRivalOrigin) + earned);
	CHECK(hosted.Expedition("Expedition2").returns.empty());
	hosted.Fly("Ship2");
	CHECK(registry.get<const World::Ship>(hosted.Find(Kind::Ship, "Ship2")).dockedAt == kRivalOrigin);
}


TEST_CASE("An outage begun as a cleared ship flies into the ring holds it there until it ends")
{
	Hosted hosted;
	hosted.OpenPylos();
	hosted.Store("Company1", 10);
	const entt::registry &registry = hosted.world.Registry();
	const entt::entity ship = hosted.Find(Kind::Ship, "Ship1");
	REQUIRE(hosted.Go(kAda, "Ship1", kVinland) == Result::Succeeded);
	const std::uint64_t origin = Jettison::Sim::FrameId(kOriginSystem);
	const auto here = [&](const entt::registry &of)
	{
		const auto *pIn = of.try_get<const Jettison::Sim::InFrame>(ship);
		return pIn && pIn->frame == origin;
	};
	const std::uint64_t day =
	    hosted.world.Clock().Step() +
	    Jettison::Time::StepsFor(86'400.0, hosted.world.FixedStep(), Jettison::Time::StepRounding::Up)
	        .value();
	const entt::entity gate = Space::Gates::FindGate(registry, origin, kOriginGate);
	const auto cleared = [&]
	{
		const auto *pTransit = registry.try_get<const Space::Transit>(ship);
		const auto *pFlight = registry.try_get<const Jettison::Ai::Destination>(ship);
		return pTransit && pTransit->held && pTransit->slot == gate && pFlight &&
		       pFlight->entity == gate;
	};
	while (!cleared())
	{
		REQUIRE(hosted.world.Clock().Step() < day);
		if (hosted.world.FastForward(day) == 0)
			hosted.world.Step();
		(void)hosted.world.Events().Take();
	}
	const std::int64_t ada = hosted.Balance("Company1");
	const std::uint64_t stored = hosted.Stored("Company1");
	REQUIRE(
	    hosted.Run(kAda, Company::kSetPairOutage, Company::SetPairOutage{"Expedition1", 1.0}) ==
	    Result::Succeeded);
	hosted.PassTo(hosted.world.Clock().Step() + 20'000);
	CHECK(here(registry));
	CHECK(hosted.Journey("Ship1").leg == World::Leg::Transiting);
	CHECK_FALSE(registry.all_of<Space::OnLane>(ship));

	// Held the same from a save made in the outage, and sent once, with nothing more paid, as it ends.
	Hosted loaded;
	loaded.world.Load(hosted.world.Save());
	for (Hosted *pEach : {&hosted, &loaded})
	{
		pEach->PassTo(pEach->world.Clock().Step() + 1'000);
		CHECK(here(pEach->world.Registry()));
		REQUIRE(pEach->Observe(kHour) == Result::Succeeded);
		pEach->Fly("Ship1");
		CHECK(pEach->world.Registry().get<const World::Ship>(ship).dockedAt == kVinland);
		CHECK(pEach->Stored("Company1") == stored);
	}
	CHECK(hosted.Balance("Company1") == ada);
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
}


TEST_CASE("Journeys and returns on a pair are kept as a rival is added, recovered from either side")
{
	Hosted hosted;
	hosted.OpenPylos();
	hosted.Store("Company1", 10);

	// Bea goes to Pylos by Ada's pair, holding her return through it.
	REQUIRE(hosted.Go(kBea, "Ship2", kVinland) == Result::Succeeded);
	hosted.Fly("Ship2");
	REQUIRE(hosted.Expedition().returns.size() == 1);
	const World::PairReturn held = hosted.Expedition().returns[0];
	hosted.LaunchRival();

	// Its site added as it arrives and its pair opened, each replayed from the save before it to the
	// same world, and each save after loaded as it was.
	const auto reloaded = [](const std::vector<std::byte> &save)
	{
		auto loaded = std::make_unique<Hosted>();
		loaded->world.Load(save);
		return loaded;
	};
	const auto either = [&](auto &&event)
	{
		const std::vector<std::byte> before = hosted.world.Save();
		REQUIRE(event(hosted) == Result::Succeeded);
		const std::vector<std::byte> after = hosted.world.Save();
		const auto replayed = reloaded(before);
		REQUIRE(event(*replayed) == Result::Succeeded);
		CHECK(replayed->world.StateHash() == hosted.world.StateHash());
		auto loaded = reloaded(after);
		CHECK(loaded->world.StateHash() == hosted.world.StateHash());
		CHECK(loaded->Expedition("Expedition2") == hosted.Expedition("Expedition2"));
		CHECK(loaded->Links() == hosted.Links());
		const Space::GateSites *pSites =
		    Space::SitesOf(hosted.world.Registry(), Jettison::Sim::FrameId(kPylos));
		const Space::GateSites *pLoaded =
		    Space::SitesOf(loaded->world.Registry(), Jettison::Sim::FrameId(kPylos));
		REQUIRE(pSites);
		REQUIRE(pLoaded);
		CHECK(pLoaded->sites == pSites->sites);
		return loaded;
	};
	const std::uint64_t flight = hosted.Expedition("Expedition2").flightMilliseconds;
	const auto restarted = either([&](Hosted &world) { return world.Observe(flight); });

	// Ada's ship sets out by her pair before the rival opens, and keeps to it as it opens.
	REQUIRE(hosted.Go(kAda, "Ship1", kVinland) == Result::Succeeded);
	const std::vector<std::string> route = hosted.Journey("Ship1").route;
	CHECK(route.back() == kOriginGate);
	CHECK(hosted.Stored("Company1") == 6);
	(void)either([](Hosted &world) { return world.Observe(2 * kHour); });
	CHECK(hosted.Expedition("Expedition2").phase == ExpeditionPhase::Open);
	CHECK(hosted.Links() == 2);
	hosted.Fly("Ship1");
	CHECK(
	    hosted.world.Registry().get<const World::Ship>(hosted.Find(Kind::Ship, "Ship1")).dockedAt ==
	    kVinland);
	CHECK(hosted.Journey("Ship1").route == route);

	// Bea's return is kept: barred since, she goes back by Ada's pair, at the fare she holds.
	REQUIRE(hosted.Expedition().returns.size() == 2);
	CHECK(hosted.Expedition().returns[1] == held);
	REQUIRE(
	    hosted.Run(kAda, Company::kSetPairBans, Company::SetPairBans{"Expedition1", {"Company2"}}) ==
	    Result::Succeeded);
	const std::int64_t bea = hosted.Balance("Company2") - hosted.Owed("Ship2");
	REQUIRE(hosted.Go(kBea, "Ship2", kOrigin) == Result::Succeeded);
	CHECK(hosted.Journey("Ship2").route.front() == kPylosGate);
	CHECK(hosted.Balance("Company2") == bea - hosted.DockingFee("Ship2", kOrigin));
	CHECK(hosted.Expedition().returns.size() == 1);

	// Restarted from the save after the site was added, the rival opens there as it did here.
	REQUIRE(restarted->Observe(2 * kHour) == Result::Succeeded);
	CHECK(restarted->Expedition("Expedition2").phase == ExpeditionPhase::Open);
	CHECK(restarted->Links() == 2);
	const auto out = Space::ExitThrough(
	    restarted->Contents().galaxy, restarted->world.Registry(), restarted->SystemIndex(kPylos),
	    kRivalSite);
	REQUIRE(out);
	CHECK(out->destination == restarted->SystemIndex(kTarget));
	CHECK(out->arrival == kTargetGate);
}


TEST_CASE("A save whose gate sites break their system's rules does not load")
{
	Hosted hosted;
	hosted.OpenPylos();
	hosted.LaunchRival();
	REQUIRE(hosted.Observe(hosted.Expedition("Expedition2").flightMilliseconds) == Result::Succeeded);
	entt::registry &registry = hosted.world.Registry();
	Space::GateSites &sites = registry.get<Space::GateSites>(registry.view<Space::GateSites>().front());
	const Space::GateSites kept = sites;
	const auto refused = [&]
	{
		Hosted loaded;
		CHECK_THROWS(loaded.world.Load(hosted.world.Save()));
	};
	sites.sites[0].kind = Space::BodyKind::Planet;
	refused();
	sites = kept;
	sites.sites[0].parent = "PlanetNowhere";
	refused();
	sites = kept;
	sites.sites[0].name = std::string{kPylosGate};
	refused();
	sites = kept;
	Hosted loaded;
	loaded.world.Load(hosted.world.Save());
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
}


TEST_CASE("A crowded map grows a system at its edge each interval, the same from the same seed")
{
	Hosted hosted;
	const entt::registry &registry = hosted.world.Registry();
	const Content::FrontierTuning &tuning = hosted.Contents().tuning.frontier;

	// Two ships for the world's people grow nothing.
	hosted.Interval();
	CHECK(hosted.GeneratedCount() == 0);

	// Crowded, nothing until the interval's last step, then one system, as an activity.
	hosted.Crowd();
	hosted.PassTo(hosted.IntervalEnd());
	CHECK(hosted.GeneratedCount() == 0);
	(void)hosted.world.Events().Take();
	hosted.world.Step();
	REQUIRE(hosted.GeneratedCount() == 1);
	bool told = false;
	for (const Jettison::Sim::SimEvent &event : hosted.world.Events().Take())
		if (const auto *pActivity = event.event.try_cast<const World::Activity>())
			told = told || (pActivity->what == "frontier-generated" && pActivity->placeId == kFrontier);
	CHECK(told);
	const Space::GeneratedSystem *pFirst = hosted.Generated();
	REQUIRE(pFirst);
	const Space::GeneratedSystem first = *pFirst;

	// At the edge: at least the tuning's light years from every system of the scenario's, the last of
	// the world's own being this one.
	const std::vector<Space::GalaxySystem> &galaxy = hosted.Contents().galaxy.systems;
	CHECK(galaxy.back().name == kFrontier);
	for (const Space::GalaxySystem &system : galaxy | std::views::take(galaxy.size() - 1))
		CHECK(glm::distance(first.position, system.position) >= tuning.edgeLightYears);

	// A star, then each planet with its gate site and gate, and on it an empty frontier region of no
	// one's with each of the tuning's deposits, half to all of it.
	const std::uint64_t frame = Jettison::Sim::FrameId(kFrontier);
	CHECK(hosted.services.fleet.Physics().HasFrame(frame));
	CHECK(first.system.bodies.front().kind == Space::BodyKind::Star);
	std::size_t planets = 0;
	for (const Space::Body &body : first.system.bodies)
	{
		if (body.kind != Space::BodyKind::Planet)
			continue;
		++planets;
		const std::string letter = body.name.substr(std::string_view{"PlanetFrontier1"}.size());
		CHECK(Space::Gates::FindGate(registry, frame, "GateFrontier1" + letter) != entt::null);
		const entt::entity region = hosted.Find(Kind::Region, "RegionFrontier1" + letter);
		const World::Region &held = registry.get<const World::Region>(region);
		CHECK(held.planetId == body.name);
		CHECK(held.population == 0.0);
		CHECK(held.governorId.empty());
		const World::Deposits &deposits = registry.get<const World::Deposits>(region);
		CHECK(deposits.frontier);
		CHECK(Content::FindWorld(hosted.Contents().tuning.colony, deposits.kind) != nullptr);
		REQUIRE(deposits.reserves.size() == tuning.deposits.size());
		for (const Content::ItemTotes &deposit : tuning.deposits)
		{
			const World::Lot *pLot = nullptr;
			for (const World::Lot &lot : deposits.reserves)
				if (lot.itemId == deposit.itemId)
					pLot = &lot;
			REQUIRE(pLot);
			CHECK(pLot->totes >= (deposit.totes + 1) / 2);
			CHECK(pLot->totes <= deposit.totes);
		}
	}
	CHECK(planets >= 1);
	CHECK(planets <= tuning.mostPlanets);

	// One an interval: the next is another, further out, the first as it was.
	hosted.Interval();
	REQUIRE(hosted.GeneratedCount() == 2);
	REQUIRE(hosted.Generated("SystemFrontier2"));
	CHECK(hosted.Generated("SystemFrontier2")->system.bodies != first.system.bodies);
	CHECK(*hosted.Generated() == first);

	// Another world from the same seed generates the same first system, whenever it crowds.
	Hosted other;
	other.Crowd();
	other.Interval();
	REQUIRE(other.Generated());
	CHECK(*other.Generated() == first);
	CHECK(
	    other.world.Registry().get<const World::Deposits>(
	        other.Find(Kind::Region, std::string{kFrontierRegion})) ==
	    registry.get<const World::Deposits>(hosted.Find(Kind::Region, std::string{kFrontierRegion})));
}


TEST_CASE("A generated system is published whole in its step, and recovered from a save either side")
{
	Hosted hosted;
	hosted.Crowd();
	hosted.PassTo(hosted.IntervalEnd());
	const std::vector<std::byte> before = hosted.world.Save();
	hosted.world.Step();
	REQUIRE(hosted.Generated());
	const std::vector<std::byte> after = hosted.world.Save();
	const std::uint64_t frame = Jettison::Sim::FrameId(kFrontier);

	// The save before holds none of it: no system, frame, gate or region.
	Hosted earlier;
	earlier.world.Load(before);
	CHECK(earlier.GeneratedCount() == 0);
	CHECK_FALSE(earlier.services.fleet.Physics().HasFrame(frame));
	CHECK(Space::Gates::FindGate(earlier.world.Registry(), frame, kFrontierGate) == entt::null);
	CHECK(earlier.services.identities.Find(Kind::Region, std::string{kFrontierRegion}) == entt::null);

	// Replayed from it, the step generates the same world.
	earlier.world.Step();
	CHECK(earlier.world.StateHash() == hosted.world.StateHash());
	REQUIRE(earlier.Generated());
	CHECK(*earlier.Generated() == *hosted.Generated());

	// The save after holds all of it.
	Hosted later;
	later.world.Load(after);
	CHECK(later.world.StateHash() == hosted.world.StateHash());
	REQUIRE(later.Generated());
	CHECK(*later.Generated() == *hosted.Generated());
	CHECK(later.services.fleet.Physics().HasFrame(frame));
	CHECK(Space::Gates::FindGate(later.world.Registry(), frame, kFrontierGate) != entt::null);
	CHECK(later.services.identities.Find(Kind::Region, std::string{kFrontierRegion}) != entt::null);

	// Each world's content holds what its own has generated: one that has generated nothing, in the
	// same process, has the scenario's alone.
	const Hosted fresh;
	const std::size_t scenario = fresh.Contents().systems.size();
	Space::StarSystem resolved = hosted.Generated()->system;
	Space::Resolve(resolved);
	const auto grown = [&](const Hosted &of)
	{
		const Content::ContentSet &set = of.Contents();
		return set.systems.size() == scenario + 1 && set.systems.back() == resolved &&
		       set.galaxy.systems.size() == scenario + 1 && set.galaxy.systems.back().name == kFrontier;
	};
	CHECK(fresh.Contents().galaxy.Find(kFrontier) < 0);
	CHECK(grown(hosted));
	CHECK(grown(earlier));
	CHECK(grown(later));

	// One whose system breaks a system's rules does not load, and the world it is refused by keeps its
	// own, and steps on as the one it was saved from does.
	entt::registry &registry = hosted.world.Registry();
	Space::GeneratedSystem &generated =
	    registry.get<Space::GeneratedSystem>(registry.view<Space::GeneratedSystem>().front());
	const std::string parent = std::exchange(generated.system.bodies.back().parent, "PlanetNowhere");
	const std::vector<std::byte> broken = hosted.world.Save();
	generated.system.bodies.back().parent = parent;
	CHECK_THROWS(later.world.Load(broken));
	CHECK(grown(later));
	CHECK(later.world.StateHash() == hosted.world.StateHash());

	// So does one refused by a module's check, once the content it would have is made: it bought a
	// report observed after it was saved, in a world with another system.
	Hosted two;
	two.world.Load(after);
	two.Crowd();
	two.Interval();
	REQUIRE(two.GeneratedCount() == 2);
	World::Report unobserved;
	unobserved.venueId = kOrigin;
	unobserved.source = World::Source::Bought;
	unobserved.observed = std::numeric_limits<std::uint64_t>::max();
	two.world.Registry().emplace_or_replace<World::BoughtReports>(
	    two.Find(Kind::Company, "Company1"), std::vector<World::Report>{unobserved});
	CHECK_THROWS_WITH(
	    later.world.Load(two.world.Save()), doctest::Contains("was observed after the saved step"));
	CHECK(grown(later));
	CHECK(later.world.StateHash() == hosted.world.StateHash());
	later.world.Step();
	hosted.world.Step();
	CHECK(later.world.StateHash() == hosted.world.StateHash());

	// The save before loaded into a world that has grown since takes that back, and the step that
	// generates it again grows it alike.
	later.world.Load(before);
	CHECK(later.Contents().systems == fresh.Contents().systems);
	CHECK(later.Contents().galaxy.Find(kFrontier) < 0);
	later.world.Step();
	CHECK(grown(later));
	later.world.Step();
	CHECK(later.world.StateHash() == hosted.world.StateHash());
}


TEST_CASE("Regions are generated as the share open to founding falls below its range, and none within")
{
	Hosted hosted{{"Ada", "Bea"}, {}};
	const entt::registry &registry = hosted.world.Registry();
	const Content::OpenShare range = Content::SelectedScenario(hosted.Contents()).openShare.value();
	const Content::FrontierTuning &tuning = hosted.Contents().tuning.frontier;
	REQUIRE(hosted.ShareOpen() < range.least);

	// The same world with no range, uncrowded, generates none.
	Hosted control;
	for (Hosted *pHosted : {&hosted, &control})
	{
		pHosted->PassTo(pHosted->IntervalEnd());
		CHECK(pHosted->GeneratedCount() == 0);
	}
	const std::vector<std::byte> before = hosted.world.Save();
	hosted.world.Step();
	control.world.Step();
	CHECK(control.GeneratedCount() == 0);
	const std::size_t made = hosted.GeneratedCount();
	REQUIRE(made >= 1);
	CHECK(made <= tuning.mostSystems);
	CHECK((hosted.ShareOpen() >= range.least || made == tuning.mostSystems));

	// Every region, account and stock of the world without them is as it is there, and every system is
	// where it was; what is new holds no money and no goods.
	const entt::registry &without = control.world.Registry();
	std::size_t regions = 0;
	for (const auto [entity, identity, region] :
	     without.view<const World::Identity, const World::Region>().each())
	{
		CHECK(registry.get<const World::Region>(hosted.Find(Kind::Region, identity.id)) == region);
		++regions;
	}
	CHECK(regions > 0);
	std::size_t added = 0;
	for (const auto [entity, identity, account] :
	     registry.view<const World::Identity, const World::Account>().each())
	{
		const entt::entity same = control.services.identities.Find(identity.kind, identity.id);
		added += same == entt::null ? 1 : 0;
		CHECK(
		    account.balance ==
		    (same == entt::null ? 0 : without.get<const World::Account>(same).balance));
	}
	CHECK(added > 0);
	for (const auto [entity, identity, stock] :
	     registry.view<const World::Identity, const World::Stock>().each())
	{
		const entt::entity same = control.services.identities.Find(identity.kind, identity.id);
		CHECK(
		    stock.holdings == (same == entt::null ? std::vector<World::Holding>{}
		                                          : without.get<const World::Stock>(same).holdings));
	}
	const auto &galaxy = hosted.Contents().galaxy.systems;
	const auto &old = control.Contents().galaxy.systems;
	REQUIRE(galaxy.size() == old.size() + made);
	for (std::size_t at = 0; at < old.size(); ++at)
	{
		CHECK(galaxy[at].name == old[at].name);
		CHECK(galaxy[at].position == old[at].position);
	}
	for (std::size_t at = old.size(); at < galaxy.size(); ++at)
		for (std::size_t inner = 0; inner < at; ++inner)
			CHECK(glm::distance(galaxy[at].position, galaxy[inner].position) >= tuning.edgeLightYears);

	// Replayed from the save before the step, or loaded from the one after it, it is the same world.
	Hosted replayed{{"Ada", "Bea"}, {}};
	replayed.world.Load(before);
	CHECK(replayed.GeneratedCount() == 0);
	replayed.world.Step();
	CHECK(replayed.world.StateHash() == hosted.world.StateHash());
	Hosted loaded{{"Ada", "Bea"}, {}};
	loaded.world.Load(hosted.world.Save());
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());

	// Within the range, an interval generates nothing.
	while (hosted.ShareOpen() < range.least)
		hosted.Interval();
	const std::size_t enough = hosted.GeneratedCount();
	hosted.Interval();
	CHECK(hosted.GeneratedCount() == enough);

	// Founded by those who joined, the next is made, those before it as they were.
	const Space::GeneratedSystem first = *hosted.Generated();
	hosted.GovernAll();
	hosted.Interval();
	CHECK(hosted.GeneratedCount() > enough);
	CHECK(hosted.GeneratedCount() <= enough + tuning.mostSystems);
	CHECK(*hosted.Generated() == first);
	CHECK_FALSE(
	    registry.get<const World::Region>(hosted.Find(Kind::Region, std::string{kFrontierRegion}))
	        .governorId.empty());
}


TEST_CASE("One interval generates no more systems than its bound, a crowded map's among them")
{
	Hosted hosted{{"Ada", "Bea"}, {MANIFEST_WIDE_OPEN_OVERLAY}};
	const std::uint32_t most = hosted.Contents().tuning.frontier.mostSystems;
	hosted.GovernAll();
	hosted.Interval();
	CHECK(hosted.GeneratedCount() == most);
	hosted.Crowd();
	hosted.Interval();
	CHECK(hosted.GeneratedCount() == 2 * most);

	// Past the range's most, a crowded map still grows its one system (L12), and no more.
	for (auto [entity, region] : hosted.world.Registry().view<World::Region>().each())
		region.governorId.clear();
	REQUIRE(hosted.ShareOpen() >= Content::SelectedScenario(hosted.Contents()).openShare.value().most);
	hosted.Interval();
	CHECK(hosted.GeneratedCount() == 2 * most + 1);
}


TEST_CASE("A world is launched with as many generated regions as it is asked for, once")
{
	Hosted hosted{{"Ada", "Bea"}, {}};
	const auto regions = [](const Hosted &of)
	{ return of.world.Registry().view<const World::Region>().size(); };
	const std::size_t written = regions(hosted);
	CHECK(hosted.LaunchWith(0) == Result::InvalidQuantity);
	CHECK(hosted.LaunchWith(Company::kMostLaunchRegions + 1) == Result::InvalidQuantity);
	CHECK(regions(hosted) == written);
	const std::vector<std::byte> before = hosted.world.Save();
	constexpr std::uint32_t kLaunched = 7;
	REQUIRE(hosted.LaunchWith(kLaunched) == Result::Succeeded);
	CHECK(regions(hosted) == written + kLaunched);
	CHECK(hosted.LaunchWith(kLaunched) == Result::Closed);
	CHECK(regions(hosted) == written + kLaunched);

	// From the same save and seed, the same world, which goes on alike from a save after it.
	Hosted again{{"Ada", "Bea"}, {}};
	again.world.Load(before);
	REQUIRE(again.LaunchWith(kLaunched) == Result::Succeeded);
	CHECK(again.LaunchWith(kLaunched) == Result::Closed);
	CHECK(again.world.StateHash() == hosted.world.StateHash());
	Hosted loaded{{"Ada", "Bea"}, {}};
	loaded.world.Load(hosted.world.Save());
	for (Hosted *pHosted : {&hosted, &loaded})
		pHosted->PassTo(pHosted->world.Clock().Step() + pHosted->DaySteps());
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());

	// Asked for more than its range has room for, it stops as it reaches the range's most.
	Hosted full{{"Ada", "Bea"}, {}};
	const Content::OpenShare range = Content::SelectedScenario(full.Contents()).openShare.value();
	REQUIRE(full.LaunchWith(Company::kMostLaunchRegions) == Result::Succeeded);
	CHECK(full.ShareOpen() >= range.most);
	CHECK(regions(full) < written + Company::kMostLaunchRegions);
}


TEST_CASE("A homeworld is founded on a generated world, and its founder settles it and builds its port")
{
	Hosted hosted{{"Ada", "Bea"}, {}};
	const entt::registry &registry = hosted.world.Registry();
	REQUIRE(hosted.LaunchWith(1) == Result::Succeeded);
	const std::string region{kFrontierRegion};
	const auto found = [&](const Actor &actor, const std::string &companyId)
	{
		return hosted.Run(
		    actor, Company::kFound, Company::Found{region, companyId, companyId + " Homeworld"});
	};
	const auto start = [&](const Actor &actor, const std::string &companyId)
	{
		return hosted.Run(
		    actor, Company::kStartColony, Company::StartColony{region, companyId, "New Ithaca"});
	};
	REQUIRE(found(kAda, "Company1") == Result::Succeeded);
	const World::Region &home = registry.get<const World::Region>(hosted.Find(Kind::Region, region));
	const std::string governor = home.governorId;
	REQUIRE_FALSE(governor.empty());

	// No one else's to found or settle; hers to settle, under the government it has.
	CHECK(found(kBea, "Company2") == Result::Governed);
	CHECK(start(kBea, "Company2") == Result::Governed);
	REQUIRE(start(kAda, "Company1") == Result::Succeeded);
	hosted.Settle();
	CHECK(home.population == hosted.Contents().tuning.colony.founders);
	CHECK(home.governorId == governor);
	CHECK_FALSE(registry.all_of<World::Puppet>(hosted.Find(Kind::Organisation, governor)));
	CHECK(World::GovernedBy(registry, hosted.services.identities, "Ada") == 1);
	CHECK(start(kAda, "Company1") == Result::Governed);

	// Failed, its people leave and it is her homeworld still, hers to settle again.
	Hosted failing{{"Ada", "Bea"}, {}};
	failing.world.Load(hosted.world.Save());
	const Content::ColonyTuning &colony = failing.Contents().tuning.colony;
	World::Colony &record =
	    failing.world.Registry().get<World::Colony>(failing.Find(Kind::Colony, "Colony1"));
	record.portlessDays = colony.portGraceDays;
	record.shortDays = colony.failDays - 1;
	failing.PassTo(failing.world.Clock().Step() + failing.DaySteps());
	CHECK(record.phase == World::ColonyPhase::Failed);
	const World::Region &left =
	    failing.world.Registry().get<const World::Region>(failing.Find(Kind::Region, region));
	CHECK(left.population == 0.0);
	CHECK(left.governorId == governor);
	CHECK(
	    failing.Run(
	        kAda, Company::kStartColony, Company::StartColony{region, "Company1", "Ithaca Again"}) ==
	    Result::Succeeded);

	// Its port opens its market, as any colony's does.
	hosted.OpenPort();
	CHECK_FALSE(Content::FindVenue(hosted.Contents(), kFrontierPort)->market.empty());
	CHECK(home.governorId == governor);
	Hosted loaded{{"Ada", "Bea"}, {}};
	loaded.world.Load(hosted.world.Save());
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
}


TEST_CASE(
    "An expedition opens a generated system, whose empty frontier is settled from what is carried "
    "there "
    "and grows on what its company delivers")
{
	Hosted hosted;
	const entt::registry &registry = hosted.world.Registry();
	hosted.Crowd();
	hosted.Interval();
	REQUIRE(hosted.Generated());

	// A colony started there has nowhere its goods are delivered until a pair reaches it.
	const Content::ColonyTuning &colony = hosted.Contents().tuning.colony;
	REQUIRE(
	    hosted.Run(
	        kAda, Company::kStartColony,
	        Company::StartColony{std::string{kFrontierRegion}, "Company1", "New Ithaca"}) ==
	    Result::Succeeded);
	World::Cargo &cargo = hosted.world.Registry().get<World::Cargo>(hosted.Find(Kind::Ship, "Ship1"));
	const auto deliver =
	    [&](const std::vector<Content::ItemTotes> &goods, std::string_view at = kOrigin)
	{
		World::Ship &ship = hosted.world.Registry().get<World::Ship>(hosted.Find(Kind::Ship, "Ship1"));
		const std::string was = ship.dockedAt;
		ship.dockedAt = at;
		cargo.lots.clear();
		for (const Content::ItemTotes &good : goods)
			cargo.lots.push_back({good.itemId, good.totes});
		std::ranges::sort(cargo.lots, {}, &World::Lot::itemId);
		const Result result =
		    hosted.Run(kAda, Company::kDeliverColony, Company::DeliverColony{"Colony1", "Ship1"});
		hosted.world.Registry().get<World::Ship>(hosted.Find(Kind::Ship, "Ship1")).dockedAt = was;
		return result;
	};
	const auto supply = [&] { return deliver(colony.inputs); };
	CHECK(supply() == Result::WrongVenue);

	// Ada's pair from Ariadne's gate site to its first planet's, its flight from the systems'
	// positions.
	REQUIRE(
	    hosted.Fund(kAda, "Company1", kOrigin, kOriginGate, kFrontier, kFrontierGate) ==
	    Result::Succeeded);
	REQUIRE(hosted.Deliver() == Result::Succeeded);
	hosted.Work();
	REQUIRE(hosted.Launch() == Result::Succeeded);
	const glm::dvec3 tiryns =
	    hosted.Contents().galaxy.systems[hosted.SystemIndex(kOriginSystem)].position;
	CHECK(
	    hosted.Expedition().lightYears ==
	    doctest::Approx(glm::distance(tiryns, hosted.Generated()->position)));
	REQUIRE(hosted.Observe(hosted.Expedition().flightMilliseconds) == Result::Succeeded);
	CHECK(hosted.Expedition().phase == ExpeditionPhase::Commissioning);
	CHECK(
	    registry.get<const Jettison::Sim::InFrame>(hosted.Find(Kind::Expedition, "Expedition1"))
	        .frame == Jettison::Sim::FrameId(kFrontier));
	REQUIRE(hosted.Observe(2 * kHour) == Result::Succeeded);
	CHECK(hosted.Expedition().phase == ExpeditionPhase::Open);
	CHECK(hosted.Links() == 1);
	const entt::entity gate =
	    Space::Gates::FindGate(registry, Jettison::Sim::FrameId(kFrontier), kFrontierGate);
	REQUIRE(gate != entt::null);
	CHECK(registry.get<const World::GateFare>(gate).companyId == "Company1");

	// Open, the pair's origin serves the region, where no one lives: the colony is founded from its
	// settlers, carried as passengers, and its goods, all of them consumed, its founders the only
	// people there.
	const entt::entity region = hosted.Find(Kind::Region, std::string{kFrontierRegion});
	const World::Region &founded = registry.get<const World::Region>(region);
	CHECK(founded.population == 0.0);
	REQUIRE(
	    std::ranges::find(colony.inputs, colony.settlerItem, &Content::ItemTotes::itemId) !=
	    colony.inputs.end());
	REQUIRE(supply() == Result::Succeeded);
	CHECK(cargo.lots.empty());
	CHECK(founded.population == colony.founders);
	REQUIRE_FALSE(founded.governorId.empty());
	CHECK(
	    registry.get<const World::Puppet>(hosted.Find(Kind::Organisation, founded.governorId))
	        .companyId == "Company1");

	// In no economy, its people live on what their company delivers: with nothing, they go short and
	// do not grow.
	const World::Periods periods =
	    World::PeriodsOf(hosted.world.FixedStep(), hosted.Contents().tuning.economy.intervalSeconds);
	const entt::entity household = hosted.Find(Kind::Household, std::string{kFrontierRegion});
	const World::Stock &stock = registry.get<const World::Stock>(household);
	World::Pantry &pantry = hosted.world.Registry().get<World::Pantry>(household);
	const auto day = [&] { hosted.PassTo(hosted.world.Clock().Step() + periods.daySteps); };
	day();
	CHECK(founded.population == colony.founders);
	CHECK(pantry.shortIntervals == 1);

	// Provisions, refused with no good a need names or terraforming uses aboard, or away from a venue
	// serving the region.
	CHECK(deliver({{"ItemSteel", 1}}) == Result::InsufficientStock);
	const Content::ContentSet &content = hosted.Contents();
	const double grown = 1.0 + colony.growthPerDay;
	std::vector<Content::ItemTotes> provisions;
	std::vector<double> perTote;
	for (const Content::NeedDefinition &need : content.tuning.needs)
	{
		perTote.push_back(
		    Content::UnitsPerTote(*Content::FindItem(content, need.items.front().itemId)));
		const double twoDays =
		    need.perThousandPerDay * colony.founders * (grown + (grown * grown)) / 1'000.0;
		provisions.push_back(
		    {need.items.front().itemId,
		     static_cast<std::uint64_t>(std::ceil(twoDays / perTote.back()))});
	}
	CHECK(deliver(provisions, kPublicOrigin) == Result::WrongVenue);
	CHECK(stock.holdings.empty());

	// Two days' worth of every need, at the origin: they grow each day they have it all, and consume
	// what they eat and nothing more.
	REQUIRE(deliver(provisions) == Result::Succeeded);
	CHECK(cargo.lots.empty());
	CHECK(stock.holdings.size() == provisions.size());
	for (const World::Holding &holding : stock.holdings)
		CHECK(holding.venueId == kOrigin);
	day();
	CHECK(founded.population == doctest::Approx(colony.founders * grown));
	day();
	CHECK(founded.population == doctest::Approx(colony.founders * grown * grown));
	CHECK(pantry.shortIntervals == 1);
	for (std::size_t at = 0; at < provisions.size(); ++at)
	{
		const std::string &itemId = provisions[at].itemId;
		const auto held = std::ranges::find(stock.holdings, itemId, &World::Holding::itemId);
		const auto opened = std::ranges::find(pantry.opened, itemId, &World::Opened::itemId);
		const double left =
		    (held == stock.holdings.end() ? 0.0 : static_cast<double>(held->available) * perTote[at]) +
		    (opened == pantry.opened.end() ? 0.0 : opened->quantity);
		const double eaten =
		    content.tuning.needs[at].perThousandPerDay * colony.founders * (1.0 + grown) / 1'000.0;
		CHECK(left == doctest::Approx(static_cast<double>(provisions[at].totes) * perTote[at] - eaten));
	}

	// Run out, they stop growing.
	day();
	CHECK(founded.population == doctest::Approx(colony.founders * grown * grown));
	CHECK(pantry.shortIntervals == 2);

	// Terraforming (L90): a day's goods of the first stage are a day's work, and the next day, short of
	// one of them, does none.
	REQUIRE(colony.terraforming.size() == 2);
	const Content::TerraformStage &air = colony.terraforming[0];
	const Content::TerraformStage &soil = colony.terraforming[1];
	World::Colony &record =
	    hosted.world.Registry().get<World::Colony>(hosted.Find(Kind::Colony, "Colony1"));
	REQUIRE(deliver(air.inputsPerDay) == Result::Succeeded);
	REQUIRE(deliver({air.inputsPerDay.front()}) == Result::Succeeded);
	day();
	CHECK(record.terraformedDays == 1);
	day();
	CHECK(record.terraformedDays == 1);
	REQUIRE(stock.holdings.size() == 1);
	CHECK(stock.holdings[0].available == air.inputsPerDay.front().totes);

	// Its last day ends the stage, whose goods are then refused but for what the next uses too.
	record.terraformedDays = air.days - 1;
	REQUIRE(deliver({air.inputsPerDay.back()}) == Result::Succeeded);
	(void)hosted.world.Events().Take();
	day();
	CHECK(record.terraformedDays == air.days);
	CHECK(stock.holdings.empty());
	const auto events = hosted.world.Events().Take();
	CHECK(
	    std::ranges::count_if(
	        events,
	        [](const Jettison::Sim::SimEvent &raised)
	        {
		        const auto *pActivity = raised.event.try_cast<const World::Activity>();
		        return pActivity != nullptr && pActivity->what == "terraformed" &&
		               pActivity->placeId == kFrontierRegion;
	        }) == 1);
	CHECK(deliver({air.inputsPerDay.back()}) == Result::InsufficientStock);

	// With its air made and its soil half made, a day's food and water are less, and its people grow
	// faster: those two needs' share met by the world, and no more than the rest used.
	record.terraformedDays = air.days + soil.days / 2;
	pantry.opened.clear();
	REQUIRE(deliver(provisions) == Result::Succeeded);
	const double people = founded.population;
	day();
	CHECK(
	    founded.population ==
	    doctest::Approx(people * (1.0 + colony.growthPerDay * (1.0 + air.growth + soil.growth / 2))));
	for (std::size_t at = 0; at < provisions.size(); ++at)
	{
		const Content::NeedDefinition &need = content.tuning.needs[at];
		const double given = need.needId == air.relief[0].needId    ? air.relief[0].share
		                     : need.needId == soil.relief[0].needId ? soil.relief[0].share / 2
		                                                            : 0.0;
		const auto held =
		    std::ranges::find(stock.holdings, provisions[at].itemId, &World::Holding::itemId);
		const auto opened =
		    std::ranges::find(pantry.opened, provisions[at].itemId, &World::Opened::itemId);
		const double left =
		    (held == stock.holdings.end() ? 0.0 : static_cast<double>(held->available) * perTote[at]) +
		    (opened == pantry.opened.end() ? 0.0 : opened->quantity);
		CHECK(
		    static_cast<double>(provisions[at].totes) * perTote[at] - left ==
		    doctest::Approx(need.perThousandPerDay * people / 1'000.0 * (1.0 - given)));
	}

	// Saved part done, it loads alike, and is refused on a colony not yet founded.
	Hosted loaded;
	loaded.world.Load(hosted.world.Save());
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
	record.phase = World::ColonyPhase::Gathering;
	record.unmet.clear();
	CHECK(World::Broken(record).has_value());
	record.terraformedDays = 0;
	record.shortDays = 0;
	record.portlessDays = 1;
	CHECK(World::Broken(record).has_value());
	record.portlessDays = 0;
	record.people = 0.0;
	CHECK(World::Broken(record).has_value());
	record.deadline = 1;
	CHECK_FALSE(World::Broken(record).has_value());
}


TEST_CASE("A colony's director is refused a tender and a public port, which no venue there serves")
{
	Hosted hosted;
	hosted.FoundColony();
	const std::string region{kFrontierRegion};
	const auto queue = [&](std::string_view projectId)
	{
		return hosted.Run(
		    kAda, Procurement::kQueue, Procurement::Queue{region, std::string{projectId}},
		    Procurement::kVersion);
	};
	CHECK(queue("ProjectPublicPort") == Result::UnknownTarget);

	REQUIRE(queue("ProjectSmeltersGuild") == Result::Succeeded);
	const Content::ProcurementTuning &tuning = hosted.Contents().tuning.procurement;
	for (const std::string_view venueId : {kOrigin, kFrontierPort})
		CHECK(
		    hosted.Run(
		        kAda, Procurement::kPublish,
		        Procurement::Publish{
		            region, "ProjectSmeltersGuild", "ItemCopper", std::string{venueId}, 3, 10'000,
		            tuning.minBidDays, tuning.maxDeliveryDays},
		        Procurement::kVersion) == Result::WrongVenue);
}


TEST_CASE("A port on a generated world waits for its company's colony, and holds that one's capital")
{
	Hosted hosted;
	hosted.Crowd();
	hosted.Interval();
	entt::registry &registry = hosted.world.Registry();

	// Its site is there with its system, its report published, its station unbuilt and its ring half a
	// turn from its planet's gate.
	const Content::VenueDefinition *pSite = Content::FindVenue(hosted.Contents(), kFrontierPort);
	REQUIRE(pSite != nullptr);
	CHECK(pSite->site == kFrontierRegion);
	CHECK(hosted.services.fleet.StationOf(registry, kFrontierPort) == entt::null);
	const std::vector<World::Report> &reports =
	    registry.get<const World::Reports>(*registry.view<const World::Reports>().begin()).reports;
	CHECK(std::ranges::find(reports, kFrontierPort, &World::Report::venueId) != reports.end());
	const Space::StarSystem &system = hosted.Generated()->system;
	const auto body = [&](std::string_view name) -> const Space::Body &
	{ return system.bodies[static_cast<std::size_t>(system.Find(name))]; };
	const double turn =
	    body(kFrontierPort).orbit.meanAnomalyAtEpoch - body(kFrontierGate).orbit.meanAnomalyAtEpoch;
	CHECK(std::cos(turn) == doctest::Approx(-1.0));
	CHECK(body(kFrontierPort).orbit.semiMajorAxis > body(body(kFrontierPort).parent).radius);

	// No one's colony, then one not yet founded.
	CHECK(hosted.StartPort() == Result::Closed);
	REQUIRE(
	    hosted.Run(
	        kAda, Company::kStartColony,
	        Company::StartColony{std::string{kFrontierRegion}, "Company1", "New Ithaca"}) ==
	    Result::Succeeded);
	CHECK(hosted.StartPort() == Result::Closed);
	CHECK(hosted.Port() == nullptr);

	// Founded, another player may not, nor its company short of the cost and the capital by a credit.
	Hosted founded;
	founded.FoundColony();
	CHECK(founded.StartPort(kBea, "Company2") == Result::NotAuthorised);
	const Content::PortTuning &ports = founded.Contents().tuning.ports;
	const std::int64_t whole = ports.cost + founded.Contents().tuning.colony.capital.Total();
	founded.Balance("Company1") = whole - 1;
	CHECK(founded.StartPort() == Result::InsufficientFunds);
	CHECK(founded.Balance("Company1") == whole - 1);
	founded.Balance("Company1") = whole;
	REQUIRE(founded.StartPort() == Result::Succeeded);
	CHECK(founded.Balance("Company1") == 0);
	REQUIRE(founded.Port() != nullptr);
	CHECK(founded.Port()->reserved == founded.Reserved());
	CHECK(founded.StartPort() == Result::SiteTaken);

	// Its goods are taken at the origin of the pair that reaches it and nowhere else; abandoned short
	// of some, they are the company's there, and all the credits held come back.
	const Content::ItemTotes good = ports.inputs.front();
	CHECK(founded.DeliverPort({good}, kRivalOrigin) == Result::WrongVenue);
	REQUIRE(founded.DeliverPort({good}) == Result::Succeeded);
	REQUIRE(founded.AbandonPort() == Result::Succeeded);
	CHECK(founded.Port() == nullptr);
	CHECK(founded.Balance("Company1") == founded.Reserved());
	const World::Holding *pBack = World::Find(
	    founded.world.Registry()
	        .get<const World::Stock>(founded.Find(Kind::Company, "Company1"))
	        .holdings,
	    kOrigin, good.itemId);
	REQUIRE(pBack != nullptr);
	CHECK(pBack->available == good.totes);

	// Past its deadline they do too.
	founded.Balance("Company1") = whole;
	REQUIRE(founded.StartPort() == Result::Succeeded);
	founded.PassTo(founded.Port()->deadline + 1);
	CHECK(founded.Port() == nullptr);
	CHECK(founded.Balance("Company1") == founded.Reserved());

	// Abandoned half worked, half its cost is spent and none of the capital.
	founded.Balance("Company1") = whole;
	REQUIRE(founded.StartPort() == Result::Succeeded);
	REQUIRE(founded.DeliverPort(ports.inputs) == Result::Succeeded);
	REQUIRE(founded.Port()->phase == World::PortPhase::Working);
	founded.PassTo(founded.Port()->begun + founded.DaySteps() * ports.workDays / 2);
	REQUIRE(founded.AbandonPort() == Result::Succeeded);
	const std::int64_t capital = founded.Contents().tuning.colony.capital.Total();
	CHECK(founded.Balance("Company1") == capital + ((founded.Reserved() - capital) / 2));
}


TEST_CASE("A colony's port is built and paid into once, and ships fly there and back through its pair")
{
	Hosted hosted;
	hosted.FoundColony();
	entt::registry &registry = hosted.world.Registry();
	const Content::PortTuning &ports = hosted.Contents().tuning.ports;
	const Content::CapitalTuning capital = hosted.Contents().tuning.colony.capital;
	const std::string region{kFrontierRegion};
	const std::string port{kFrontierPort};
	REQUIRE(hosted.StartPort() == Result::Succeeded);
	REQUIRE(hosted.DeliverPort(ports.inputs) == Result::Succeeded);
	CHECK(hosted.Go(kBea, "Ship2", kFrontierPort) == Result::UnknownTarget);
	const std::uint64_t built = hosted.Port()->begun + hosted.DaySteps() * ports.workDays;
	hosted.PassTo(built);

	// The step it is built in pays its capital in, and its station is there.
	const auto balance = [&](Kind kind, const std::string &id)
	{ return registry.get<const World::Account>(hosted.Find(kind, id)).balance; };
	const auto funds = [&]
	{
		double held = 0.0;
		for (const World::ClassHome &home :
		     registry.get<const World::Pantry>(hosted.Find(Kind::Household, region)).classes)
			held += home.funds;
		return held;
	};
	const std::int64_t employer = balance(Kind::EmployerAccount, region);
	const std::int64_t households = balance(Kind::HouseholdAccount, region);
	const std::int64_t broker = balance(Kind::BrokerAccount, port);
	const double held = funds();
	REQUIRE(hosted.Port()->phase == World::PortPhase::Working);
	const std::vector<std::byte> before = hosted.world.Save();
	hosted.world.Step();
	REQUIRE(hosted.Port()->phase == World::PortPhase::Built);
	CHECK(hosted.Port()->reserved == 0);
	CHECK(balance(Kind::EmployerAccount, region) == employer + capital.employer);
	CHECK(balance(Kind::HouseholdAccount, region) == households + capital.households);
	CHECK(balance(Kind::BrokerAccount, port) == broker + capital.broker);
	CHECK(funds() == doctest::Approx(held + static_cast<double>(capital.households)));
	CHECK(hosted.services.fleet.StationOf(registry, kFrontierPort) != entt::null);
	const std::vector<std::byte> after = hosted.world.Save();

	// Saved either side of that step it loads as it was, built once.
	Hosted earlier;
	earlier.world.Load(before);
	CHECK(Content::FindVenue(earlier.Contents(), kFrontierPort)->market.empty());
	earlier.world.Step();
	CHECK(earlier.world.StateHash() == hosted.world.StateHash());
	Hosted later;
	later.world.Load(after);
	CHECK(later.world.StateHash() == hosted.world.StateHash());

	// Its market opened in that step (L90), as it does in a world loaded either side of it.
	for (const Hosted *pHosted : {&hosted, &earlier, &later})
		CHECK(
		    Content::FindVenue(pHosted->Contents(), kFrontierPort)->market.size() ==
		    Content::FindWorld(hosted.Contents().tuning.colony, Content::WorldKind::Resource)
		        ->market.size());
	CHECK(later.services.fleet.StationOf(later.world.Registry(), kFrontierPort) != entt::null);

	// Bea's ship crosses Ada's pair to it, paying the toll and its docking fee, and goes back.
	hosted.Store("Company1", 10);
	const entt::entity ship = hosted.Find(Kind::Ship, "Ship2");
	const auto way = Manifest::Travel::Plan(
	    registry, hosted.Contents(), registry.get<const Jettison::Sim::InFrame>(ship).frame,
	    registry.get<const Jettison::Sim::Transform>(ship).position,
	    registry.get<const World::Ship>(ship).dockedAt, kFrontierPort, false, ship);
	REQUIRE(way);
	REQUIRE_FALSE(way->jumps.empty());
	CHECK(way->jumps.back().gate == kOriginGate);
	CHECK(way->jumps.back().arrivalGate == kFrontierGate);
	std::int64_t tolls = way->jumps.back().toll;
	for (const Content::Jump &jump : way->jumps)
		tolls += jump.toll;
	const std::int64_t fee = hosted.DockingFee("Ship2", kFrontierPort);
	const std::int64_t bea = hosted.Balance("Company2") - hosted.Owed("Ship2");
	const std::int64_t ada = hosted.Balance("Company1");
	REQUIRE(hosted.Go(kBea, "Ship2", kFrontierPort) == Result::Succeeded);
	CHECK(hosted.Balance("Company2") == bea - fee - tolls);
	CHECK(hosted.Balance("Company1") > ada);
	hosted.Fly("Ship2");
	CHECK(registry.get<const World::Ship>(ship).dockedAt == kFrontierPort);
	CHECK(registry.get<const Jettison::Sim::InFrame>(ship).frame == Jettison::Sim::FrameId(kFrontier));

	// Docked there, it loads alike and flies on alike.
	later.world.Load(hosted.world.Save());
	CHECK(later.world.StateHash() == hosted.world.StateHash());
	for (Hosted *pHosted : {&hosted, &later})
	{
		REQUIRE(pHosted->Go(kBea, "Ship2", kOrigin) == Result::Succeeded);
		pHosted->Fly("Ship2");
		CHECK(
		    pHosted->world.Registry()
		        .get<const World::Ship>(pHosted->Find(Kind::Ship, "Ship2"))
		        .dockedAt == kOrigin);
	}
	CHECK(later.world.StateHash() == hosted.world.StateHash());
}


TEST_CASE("A ship out of air where no station admits it is towed out through a pair to one that does")
{
	Hosted hosted;
	hosted.BuildPort();
	hosted.Store("Company1", 10);
	entt::registry &registry = hosted.world.Registry();
	const entt::entity ship = hosted.Find(Kind::Ship, "Ship2");
	REQUIRE(hosted.Go(kBea, "Ship2", kFrontierPort) == Result::Succeeded);
	const std::uint64_t until = hosted.world.Clock().Step() + hosted.DaySteps();
	while (registry.get<const Jettison::Sim::InFrame>(ship).frame !=
	           Jettison::Sim::FrameId(kFrontier) &&
	       hosted.world.Clock().Step() < until)
		hosted.world.Step();
	REQUIRE(
	    registry.get<const Jettison::Sim::InFrame>(ship).frame == Jettison::Sim::FrameId(kFrontier));
	REQUIRE(hosted.Expedition().returns.size() == 1);

	// The system's one port turns her away as her air runs out, and the way out is Ada's pair: the
	// return she holds on it is given back, for the tug pays its own way.
	registry.emplace_or_replace<World::Terms>(
	    hosted.Find(Kind::Market, std::string{kFrontierPort}), World::Terms{1, 0, {"Company2"}});
	std::ranges::fill(registry.get<World::LifeSupport>(ship).tanks, 0.0);
	const std::int64_t before = hosted.Balance("Company2");
	const std::int64_t held = hosted.Expedition().returns[0].fee;
	hosted.world.Step();
	const auto &journey = registry.get<const World::Journey>(ship);
	REQUIRE(journey.Towed());
	REQUIRE_FALSE(journey.route.empty());
	CHECK(journey.route.front() == kFrontierGate);
	CHECK(hosted.Expedition().returns.empty());
	CHECK(hosted.Balance("Company2") == before + held);
	hosted.Fly("Ship2");
	CHECK(registry.get<const World::Journey>(ship).leg == World::Leg::Arrived);
	CHECK(registry.get<const Jettison::Sim::InFrame>(ship).frame != Jettison::Sim::FrameId(kFrontier));
}


TEST_CASE(
    "A colony on a generated world left with no port counts short days after colony.portGraceDays, and "
    "fails at portGraceDays + failDays unless fed")
{
	constexpr std::uint64_t kPlenty = 10'000;
	const auto run = [&](bool fed)
	{
		Hosted hosted;
		hosted.FoundColony();
		entt::registry &registry = hosted.world.Registry();
		const Content::ColonyTuning &colony = hosted.Contents().tuning.colony;
		const World::Colony &record =
		    registry.get<const World::Colony>(hosted.Find(Kind::Colony, "Colony1"));
		const World::Pantry &pantry = registry.get<const World::Pantry>(
		    hosted.Find(Kind::Household, std::string{kFrontierRegion}));
		const auto day = [&]
		{
			std::vector<World::Holding> &holdings =
			    registry.get<World::Stock>(hosted.Find(Kind::Household, std::string{kFrontierRegion}))
			        .holdings;
			holdings.clear();
			if (fed)
			{
				for (const Content::NeedDefinition &need : hosted.Contents().tuning.needs)
					holdings.push_back(
					    {std::string{kFrontierPort}, need.items.front().itemId, kPlenty, 0});
				std::ranges::sort(holdings, {}, World::KeyOf);
			}
			hosted.PassTo(hosted.world.Clock().Step() + hosted.DaySteps());
		};

		// Short or not, none of the grace's days count.
		for (std::uint32_t at = 1; at <= colony.portGraceDays; ++at)
		{
			day();
			CHECK(record.shortDays == 0);
			CHECK(record.portlessDays == at);
		}
		CHECK((pantry.shortIntervals > 0) == !fed);

		// Then they do, and a fed colony has none to count.
		for (std::uint32_t at = 1; at < colony.failDays; ++at)
			day();
		CHECK(record.phase == World::ColonyPhase::Founded);
		CHECK(record.shortDays == (fed ? 0 : colony.failDays - 1));
		day();
		CHECK(record.phase == (fed ? World::ColonyPhase::Founded : World::ColonyPhase::Failed));
		return hosted.world.Save();
	};
	run(false);
	run(true);
}


TEST_CASE(
    "A colony's port opens its market: its employer works and pays its people, who buy their needs "
    "there with their own money")
{
	Hosted hosted;
	hosted.BuildPort();
	entt::registry &registry = hosted.world.Registry();
	const Content::ContentSet &content = hosted.Contents();
	const Content::ColonyTuning &colony = content.tuning.colony;
	const std::string region{kFrontierRegion};
	const std::string port{kFrontierPort};

	// Its region is in the economy, and its port's market is its kind of world's, every row its
	// region's.
	const Content::ScenarioDefinition &scenario = Content::SelectedScenario(content);
	CHECK(
	    std::ranges::find(scenario.regions, region, &Content::RegionDefinition::regionId) !=
	    scenario.regions.end());
	const Content::VenueDefinition *pPort = Content::FindVenue(content, kFrontierPort);
	REQUIRE(pPort != nullptr);
	REQUIRE(
	    pPort->market.size() ==
	    Content::FindWorld(colony, Content::WorldKind::Resource)->market.size());
	for (const Content::MarketEntry &entry : pPort->market)
		CHECK(entry.regionId == region);

	// Its company delivers no provisions now, only what its terraforming uses.
	const auto deliver = [&](const std::vector<Content::ItemTotes> &goods)
	{
		return hosted.AtPort(
		    goods, Company::kDeliverColony, Company::DeliverColony{"Colony1", "Ship1"});
	};
	CHECK(deliver({{"ItemWheat", 4}}) == Result::InsufficientStock);
	REQUIRE(deliver(colony.terraforming.front().inputsPerDay) == Result::Succeeded);

	// Little on sale there yet, its people go short a day and are the sicker for it; its employer has
	// started its work, paying them from its working capital.
	const auto balance = [&](Kind kind, const std::string &id)
	{ return registry.get<const World::Account>(hosted.Find(kind, id)).balance; };
	const World::Pantry &pantry =
	    registry.get<const World::Pantry>(hosted.Find(Kind::Household, region));
	const World::Region &people = registry.get<const World::Region>(hosted.Find(Kind::Region, region));
	const World::Colony &record =
	    registry.get<const World::Colony>(hosted.Find(Kind::Colony, "Colony1"));
	const auto day = [&] { hosted.PassTo(hosted.world.Clock().Step() + hosted.DaySteps()); };
	const std::uint64_t wasShort = pantry.shortIntervals;
	const std::int64_t households = balance(Kind::HouseholdAccount, region);
	const std::int64_t employer = balance(Kind::EmployerAccount, region);
	const double health = people.health;
	CHECK(record.shortDays == 0);
	day();
	CHECK(pantry.shortIntervals > wasShort);
	CHECK(record.shortDays == 1);
	CHECK(people.health < health);
	CHECK(employer < colony.capital.employer);
	CHECK(balance(Kind::HouseholdAccount, region) > households);
	CHECK_FALSE(
	    registry.get<const World::Production>(hosted.Find(Kind::Employer, region)).batches.empty());

	// Its terraforming goes on from what its company delivered.
	CHECK(record.terraformedDays == 1);

	// Fixture bootstrap: a ship's goods sold to the port's broker, the stock it aims to hold of each
	// good a need names.
	World::Stock &broker = registry.get<World::Stock>(hosted.Find(Kind::Broker, port));
	for (const Content::NeedDefinition &need : content.tuning.needs)
		for (const Content::ItemSelection &item : need.items)
			if (const auto entry =
			        std::ranges::find(pPort->market, item.itemId, &Content::MarketEntry::itemId);
			    entry != pPort->market.end() && entry->stock > 0)
			{
				const auto pHeld =
				    std::ranges::find(broker.holdings, item.itemId, &World::Holding::itemId);
				if (pHeld == broker.holdings.end())
					broker.holdings.push_back({port, item.itemId, entry->stock, 0});
				else
					pHeld->available = std::max(pHeld->available, entry->stock);
			}
	std::ranges::sort(broker.holdings, {}, World::KeyOf);

	// They buy them there with their own money, so they are short of staples no longer and recover.
	const auto held = [&](const std::string &itemId)
	{
		const World::Holding *pHeld = World::Find(
		    registry.get<const World::Stock>(hosted.Find(Kind::Broker, port)).holdings, kFrontierPort,
		    itemId);
		return pHeld ? pHeld->available + pHeld->reserved : 0;
	};
	const auto pressure = [&](std::string_view needId)
	{
		const auto unmet = std::ranges::find(pantry.unmet, needId, &World::Unmet::needId);
		return unmet == pantry.unmet.end() ? 0.0 : unmet->pressure;
	};
	const std::uint64_t stocked = held("ItemWheat") + held("ItemRice");
	const double hungry = pressure("NeedStapleFood");
	const double sickened = people.health;
	day();
	CHECK(held("ItemWheat") + held("ItemRice") < stocked);
	CHECK(pressure("NeedStapleFood") < hungry);
	CHECK(people.health > sickened);
}


TEST_CASE(
    "A colony on an undeveloped world grows part of its staples, and all of them once its treasury has "
    "raised its ranks")
{
	Hosted hosted;
	hosted.BuildPort(Content::WorldKind::Undeveloped);
	const auto treasury = [&]
	{
		return hosted.world.Registry()
		    .get<const World::Account>(hosted.Find(Kind::PublicAccount, std::string{kFrontierRegion}))
		    .balance;
	};
	const Content::ColonyWorld &world =
	    *Content::FindWorld(hosted.Contents().tuning.colony, Content::WorldKind::Undeveloped);

	// Its company put its treasury up with the port.
	CHECK(treasury() == world.treasury);
	hosted.LiveFor(1);
	const auto staples = [&]
	{ return hosted.MadePerDay("ItemWheat") + hosted.MadePerDay("ItemChickpeas"); };

	// It grows half to four fifths of its need.
	const double founded = staples() / hosted.StapleNeed();
	CHECK(founded >= 0.5);
	CHECK(founded <= 0.8);

	// Nothing there is ruined, so there is nothing to restore.
	CHECK(hosted.QueueWork("ProjectRemediation") == Result::UnknownTarget);
	CHECK_FALSE(hosted.services.identities.Restorable(kFrontierRegion));

	// Two ranks of agriculture and three of irrigation, bought from its treasury alone, feed its
	// people, more of them by then.
	for (const std::string projectId :
	     {"ProjectAgriculture1", "ProjectIrrigation1", "ProjectAgriculture2", "ProjectIrrigation2",
	      "ProjectIrrigation3"})
		hosted.Develop(projectId);
	CHECK(treasury() < world.treasury);
	const double grown = staples();
	const double need = hosted.StapleNeed();
	INFO("makes ", grown, " t of the ", need, " t needed, treasury ", treasury());
	CHECK(grown >= need);

	// Loaded, the world is of its kind still and goes on alike.
	Hosted loaded;
	loaded.world.Load(hosted.world.Save());
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
	for (Hosted *pHosted : {&hosted, &loaded})
		pHosted->LiveFor(1);
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
}


TEST_CASE("A colony on a ruined world stays short, and its remediation wins some of it back, once")
{
	Hosted hosted;
	hosted.FoundColony(Content::WorldKind::Ruined);

	// In no economy till its port is built, it has nothing to raise.
	CHECK(hosted.QueueWork("ProjectRemediation") == Result::UnknownTarget);
	CHECK_FALSE(hosted.services.identities.Restorable(kFrontierRegion));
	hosted.OpenPort();
	CHECK(hosted.services.identities.Restorable(kFrontierRegion));
	hosted.LiveFor(1);
	const double output = hosted.Contents().tuning.remediation.output;
	const auto made = [&]
	{
		return std::array{
		    hosted.MadePerDay("ItemRice"), hosted.MadePerDay("ItemLentils"),
		    hosted.MadePerDay("ItemDrinkingWater"), hosted.MadePerDay("ItemCopper")};
	};
	const auto before = made();
	CHECK(before[0] + before[1] < hosted.StapleNeed());
	hosted.Develop("ProjectRemediation");
	const auto after = made();
	constexpr double kConditionDrift = 0.02;
	for (std::size_t at = 0; at < before.size(); ++at)
		CHECK(
		    after[at] / before[at] ==
		    doctest::Approx(at == 3 ? 1.0 : 1.0 + output).epsilon(kConditionDrift));
	CHECK(after[0] + after[1] > before[0] + before[1]);
	CHECK(after[0] + after[1] < hosted.StapleNeed());
	CHECK(hosted.QueueWork("ProjectRemediation") == Result::AlreadyQueued);

	// Loaded, it is restored still and goes on alike.
	Hosted loaded;
	loaded.world.Load(hosted.world.Save());
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
	for (Hosted *pHosted : {&hosted, &loaded})
		pHosted->LiveFor(1);
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
}


TEST_CASE("An AI-run ruined region orders its remediation, and no other region does")
{
	Hosted hosted;
	hosted.PassTo(hosted.DaySteps());
	const Content::ScenarioDefinition &scenario = Content::SelectedScenario(hosted.Contents());
	std::size_t ordered = 0;
	for (const Content::RegionDefinition &region : scenario.regions)
		if (hosted.services.identities.Find(
		        Kind::Project, World::ProjectId(region.regionId, "ProjectRemediation")) != entt::null)
		{
			INFO(region.regionId);
			CHECK(region.kind == Content::WorldKind::Ruined);
			++ordered;
		}
	CHECK(ordered > 0);
}


TEST_CASE("A generated world is of a kind drawn by its weight, published before anyone claims it")
{
	Jettison::Test::Scratch overlay{Manifest::Test::ScratchName("expedition-worlds")};
	overlay.Put("mod.yaml", "version: 1\nname: WorldsOverlay\nrelease: 0.0.1\nrequires: [manifest]\n");
	overlay.Put(
	    "defs/tuning/balance.patch.yaml",
	    "version: 1\ncolony: {worlds: [{kind: Resource, weight: 0}, {kind: Ruined, weight: 1}]}\n");
	const Hosted shipped;
	CHECK(shipped.Contents().tuning.colony.worlds.size() == Content::kWorldKindCount - 1);
	Hosted hosted{{"Ada", "Bea"}, {overlay.Directory()}};
	hosted.Crowd();
	hosted.Interval();
	const Query::Snapshot seen = Query::Observe(hosted.world, hosted.services.identities, kBea);
	std::size_t generated = 0;
	for (const Query::DepositsView &view : seen.deposits)
		if (view.regionId.starts_with("RegionFrontier"))
		{
			CHECK(view.deposits.kind == Content::WorldKind::Ruined);
			++generated;
		}
	CHECK(generated > 0);
}


TEST_CASE("A colony's concession is extracted at its port, whose market buys the haul for its company")
{
	Hosted hosted;
	hosted.BuildPort();
	entt::registry &registry = hosted.world.Registry();
	const Content::ExtractionTuning &tuning = hosted.Contents().tuning.extraction;
	const std::string region{kFrontierRegion};
	const std::string port{kFrontierPort};

	// Built, the port gave its company the region's concession, worked from the port.
	const World::Concession *pConcession =
	    registry.try_get<const World::Concession>(hosted.Find(Kind::Region, region));
	REQUIRE(pConcession != nullptr);
	CHECK(pConcession->companyId == "Company1");
	REQUIRE(
	    hosted.Run(
	        kAda, Company::kStartExtraction, Company::StartExtraction{region, "Company1", port}) ==
	    Result::Succeeded);
	REQUIRE(
	    hosted.AtPort(
	        tuning.inputs, Company::kDeliverExtraction,
	        Company::DeliverExtraction{"Extraction1", "Ship1"}) == Result::Succeeded);
	const World::Extraction &project =
	    registry.get<const World::Extraction>(hosted.Find(Kind::Extraction, "Extraction1"));
	REQUIRE(project.phase == World::ExtractionPhase::Working);

	// Its people work it, paid by its company, and its haul comes up to the port, the company's there.
	const World::Periods periods =
	    World::PeriodsOf(hosted.world.FixedStep(), hosted.Contents().tuning.economy.intervalSeconds);
	hosted.PassTo(hosted.world.Clock().Step() + (4 * periods.hourSteps));
	REQUIRE(project.received > 0);
	const World::Deposits &deposits =
	    registry.get<const World::Deposits>(hosted.Find(Kind::Region, region));
	REQUIRE_FALSE(deposits.reserves.empty());
	const std::string &itemId = deposits.reserves.front().itemId;
	const World::Holding *pHaul = World::Find(
	    registry.get<const World::Stock>(hosted.Find(Kind::Company, "Company1")).holdings,
	    kFrontierPort, itemId);
	REQUIRE(pHaul != nullptr);
	CHECK(pHaul->available > 0);

	// Sold there at the broker's bid, it pays the company back.
	hosted.PassTo(
	    World::LastStepOf(hosted.world.Clock().Step(), periods.turnSteps) + periods.turnSteps + 1);
	const std::int64_t before = hosted.Balance("Company1");
	REQUIRE(
	    hosted.Run(
	        kAda, Trade::kPlace, Trade::Place{port, itemId, World::Side::Sell, 1, 1},
	        Trade::kVersion) == Result::Succeeded);
	CHECK(hosted.Balance("Company1") > before);
}

TEST_CASE(
    "A colony is founded from what a player buys at a populous market, whose region loses the settlers")
{
	Hosted hosted;
	hosted.Crowd();
	entt::registry &registry = hosted.world.Registry();
	const Content::ColonyTuning &colony = hosted.Contents().tuning.colony;

	// Bifrost's people, a thousand over what it keeps, are the ones its employer makes settlers of.
	World::Region &home =
	    registry.get<World::Region>(hosted.Find(Kind::Region, std::string{kOriginRegion}));
	const double crowded = colony.emigrationFloor + 1'000.0;
	home.population = crowded;
	hosted.Interval();
	REQUIRE(hosted.Generated());
	CHECK(home.population < crowded);
	CHECK(home.population >= colony.emigrationFloor);
	REQUIRE(
	    hosted.Run(
	        kAda, Company::kStartColony,
	        Company::StartColony{std::string{kFrontierRegion}, "Company1", "New Ithaca"}) ==
	    Result::Succeeded);
	hosted.OpenPair(kFrontier, kFrontierGate);
	REQUIRE(hosted.Go(kAda, "Ship1", kOrigin) == Result::Succeeded);
	hosted.Fly("Ship1");
	REQUIRE(registry.get<const World::Ship>(hosted.Find(Kind::Ship, "Ship1")).dockedAt == kOrigin);

	// Ada buys each of the colony's goods at Bifrost's market, at up to three times its base price,
	// loads what the hold takes and delivers it, no cargo put aboard by hand.
	const World::Stock &warehouse =
	    registry.get<const World::Stock>(hosted.Find(Kind::Company, "Company1"));
	const auto deliver = [&]
	{ return hosted.Run(kAda, Company::kDeliverColony, Company::DeliverColony{"Colony1", "Ship1"}); };
	const entt::entity shipEntity = hosted.Find(Kind::Ship, "Ship1");
	const auto room = [&]
	{
		return hosted.services.identities.FreeLitres(registry, shipEntity) /
		       Manifest::Core::kLitresPerTote;
	};

	// Loaded as the hold has room and delivered when it has none: a colony's settlers fill a hold many
	// times.
	const auto haul = [&](const Content::ItemTotes &good)
	{
		for (std::uint64_t left = good.totes; left > 0;)
		{
			const std::uint64_t totes = std::min(left, room());
			if (totes == 0)
			{
				REQUIRE(deliver() == Result::Succeeded);
				continue;
			}
			REQUIRE_MESSAGE(
			    hosted.Run(
			        kAda, Company::kLoad,
			        Company::Move{"Ship1", std::string{kOrigin}, good.itemId, totes}) ==
			        Result::Succeeded,
			    good.itemId);
			left -= totes;
		}
	};
	const std::int64_t wealth = hosted.Balance("Company1");
	for (const Content::ItemTotes &good : colony.inputs)
	{
		const Manifest::Core::ItemNode &item = *Content::FindItem(hosted.Contents(), good.itemId);
		REQUIRE(
		    hosted.Run(
		        kAda, Trade::kPlace,
		        Trade::Place{
		            std::string{kOrigin}, good.itemId, World::Side::Buy, good.totes,
		            3 * Manifest::Core::BasePrice(item.basePrice).value().Raw()},
		        Trade::kVersion) == Result::Succeeded);
		const World::Holding *pBought = World::Find(warehouse.holdings, kOrigin, good.itemId);
		REQUIRE_MESSAGE(pBought != nullptr, good.itemId);
		REQUIRE_MESSAGE(pBought->available == good.totes, good.itemId);
		haul(good);
	}
	CHECK(hosted.Balance("Company1") < wealth);
	CHECK(warehouse.holdings.empty());
	const World::Region &founded =
	    registry.get<const World::Region>(hosted.Find(Kind::Region, std::string{kFrontierRegion}));
	CHECK(founded.population == 0.0);
	REQUIRE(deliver() == Result::Succeeded);
	CHECK(registry.get<const World::Cargo>(hosted.Find(Kind::Ship, "Ship1")).lots.empty());
	CHECK(founded.population == colony.founders);
	REQUIRE_FALSE(founded.governorId.empty());
}

TEST_CASE(
    "A government funds an expedition from its treasury, tenders its equipment and owns it in public")
{
	// The shipped tuning holds its equipment's tenders at funding, and no tender's budget then
	// exceeds what funding holds; this world starts over an overlay that holds none, so the raise
	// path runs, and the budgets are checked against the shipped tuning's holding below.
	Jettison::Test::Scratch overlay{Manifest::Test::ScratchName("expedition-overlay")};
	overlay.Put(
	    "mod.yaml", "version: 1\nname: ExpeditionOverlay\nrelease: 0.0.1\nrequires: [manifest]\n");
	overlay.Put("defs/tuning/balance.patch.yaml", "version: 1\nexpeditions:\n  publicEquipment: 0\n");
	Hosted hosted{{"Ada", "Bea"}, {overlay.Directory()}};
	const Content::ExpeditionTuning &tuning = hosted.Contents().tuning.expeditions;
	const Content::ProcurementTuning &procurement = hosted.Contents().tuning.procurement;
	entt::registry &registry = hosted.world.Registry();
	const std::int64_t held =
	    tuning.services * (10'000 + tuning.contingencyBps) / 10'000 + tuning.publicEquipment;
	const std::int64_t mobilisation = tuning.services * tuning.mobilisationBps / 10'000;
	const std::int64_t services = tuning.services - mobilisation;

	// Only the principal directing a region's government sponsors for it, and one sponsor at a time.
	CHECK(hosted.FundPublic() == Result::NotAuthorised);
	CHECK(
	    hosted.Run(
	        kAda, Company::kFundExpedition,
	        Company::FundExpedition{
	            "Company1", std::string{kOrigin}, std::string{kOriginGate}, std::string{kPylos},
	            std::string{kPylosGate}, std::string{kRegion}}) == Result::UnknownTarget);
	CHECK(hosted.FundPublic(kAda, "RegionNowhere") == Result::UnknownTarget);
	hosted.Govern();
	CHECK(hosted.FundPublic(kBea) == Result::NotAuthorised);

	// From a venue serving its region, from its treasury alone, never its director's company's.
	CHECK(hosted.FundPublic(kAda, kRegion, kRivalOrigin, kTargetGate) == Result::WrongVenue);
	hosted.Treasury() = held - 1;
	CHECK(hosted.FundPublic() == Result::InsufficientFunds);
	constexpr std::int64_t kTreasury = 100'000'000;
	hosted.Treasury() = kTreasury;
	Either(hosted, [](Hosted &world) { return world.FundPublic(); });
	const World::Expedition &expedition = hosted.Expedition();
	CHECK(hosted.Treasury() == kTreasury - held);
	CHECK(hosted.Balance("Company1") == kWealth);
	CHECK(expedition.regionId == kRegion);
	CHECK(expedition.companyId.empty());
	CHECK(expedition.reserved == held - mobilisation);
	CHECK(
	    expedition.deadline ==
	    hosted.world.Clock().Step() - 1 + (hosted.DaySteps() * tuning.deadlineDays));

	// Its equipment comes by tender alone, delivered at its venue, each budget held from what it holds.
	CHECK(hosted.Deliver() == Result::Closed);
	CHECK(
	    hosted.Run(
	        kAda, Procurement::kPublish,
	        Procurement::Publish{
	            std::string{kRegion}, "Expedition1", tuning.inputs.front().itemId, std::string{kOrigin},
	            1, 1, procurement.minBidDays, procurement.maxDeliveryDays},
	        Procurement::kVersion) == Result::WrongVenue);

	// The goods cost more than it holds: a tender's budget it cannot cover waits for its cap raised by
	// its sponsor's explicit command, by as much as it lacks.
	std::int64_t budgets = 0;
	std::int64_t raised = 0;
	for (const Content::ItemTotes &good : tuning.inputs)
	{
		const std::int64_t budget = hosted.Offer(good);
		if (budget > expedition.reserved)
		{
			CHECK(hosted.Publish(good, budget) == Result::InsufficientFunds);
			const std::int64_t lacking = budget - expedition.reserved;
			CHECK(hosted.Raise(lacking, kBea) == Result::NotAuthorised);
			REQUIRE(hosted.Raise(lacking) == Result::Succeeded);
			raised += lacking;
		}
		REQUIRE(hosted.Publish(good, budget) == Result::Succeeded);
		budgets += budget;
	}
	MESSAGE("the equipment was tendered for ", budgets, " credits, ", raised, " of them raised");
	REQUIRE(raised > 0);
	// With the shipped tuning, whose publicEquipment this overlay holds at 0, the whole equipment's
	// budgets and the launch's services fit in what a government's funding holds, so it need not
	// raise its cap.
	const Content::ExpeditionTuning &shipped = Manifest::Test::Scenario("stargates").tuning.expeditions;
	CHECK(
	    budgets + services <= shipped.services * (10'000 + shipped.contingencyBps) / 10'000 +
	                              shipped.publicEquipment - mobilisation);
	CHECK(expedition.reserved == held - mobilisation + raised - budgets);
	CHECK(hosted.Treasury() == kTreasury - held - raised);

	// Bea's company wins each and supplies it; the last tote starts its origin gate.
	hosted.Award();
	CHECK(expedition.phase == ExpeditionPhase::Preparing);
	hosted.SupplyAll();
	CHECK(expedition.phase == ExpeditionPhase::Building);
	CHECK_FALSE(registry.all_of<World::Stock>(hosted.Find(Kind::Expedition, "Expedition1")));

	// What it holds short of its services waits for its cap raised again.
	hosted.Work();
	REQUIRE(expedition.reserved < services);
	CHECK(hosted.Launch() == Result::InsufficientFunds);
	const std::int64_t shortfall = services - expedition.reserved;
	CHECK(hosted.Raise(0) == Result::InvalidQuantity);
	CHECK(hosted.Raise(hosted.Treasury() + 1) == Result::InsufficientFunds);
	Either(hosted, [&](Hosted &world) { return world.Raise(shortfall); });
	CHECK(expedition.reserved == services);
	Either(hosted, [](Hosted &world) { return world.Launch(); });
	CHECK(expedition.reserved == 0);
	CHECK(hosted.Raise(1) == Result::Closed);

	// Open, its gates are public assets, run by the region's government, which Ada directs.
	REQUIRE(hosted.Observe(expedition.flightMilliseconds) == Result::Succeeded);
	REQUIRE(hosted.Observe(2 * kHour) == Result::Succeeded);
	REQUIRE(expedition.phase == ExpeditionPhase::Open);
	const std::string &governor =
	    registry.get<const World::Region>(hosted.Find(Kind::Region, std::string{kRegion})).governorId;
	for (const auto &[systemId, gate] :
	     {std::pair{kOriginSystem, kOriginGate}, std::pair{kPylos, kPylosGate}})
	{
		const auto &fare = registry.get<const World::GateFare>(
		    Space::Gates::FindGate(registry, Jettison::Sim::FrameId(systemId), gate));
		CHECK(fare.operatorId == governor);
		CHECK(fare.companyId.empty());
	}
	const auto scale = [&](const Actor &actor)
	{
		return hosted.Run(
		    actor, Manifest::Travel::kSetFareScale,
		    Manifest::Travel::SetFareScale{std::string{kOriginGate}, 20'000},
		    Manifest::Travel::kVersion);
	};
	CHECK(scale(kBea) == Result::NotAuthorised);
	CHECK(scale(kAda) == Result::Succeeded);

	// No more equipment is tendered; its crossing supplies are its own store, and a crossing takes
	// them, no fare reaching Ada's company.
	CHECK(
	    hosted.Run(
	        kAda, Procurement::kPublish,
	        Procurement::Publish{
	            std::string{kRegion}, "Expedition1", tuning.inputs.front().itemId,
	            std::string{kPublicOrigin}, 1, 1, procurement.minBidDays, procurement.maxDeliveryDays},
	        Procurement::kVersion) == Result::InvalidQuantity);
	World::Stock &store = registry.get<World::Stock>(hosted.Find(Kind::Expedition, "Expedition1"));
	store.holdings = {{std::string{kPublicOrigin}, tuning.crossing.itemId, 10}};
	const std::int64_t ada = hosted.Balance("Company1");
	REQUIRE(hosted.Go(kBea, "Ship2", kVinland) == Result::Succeeded);
	CHECK(store.holdings.front().available < 10);
	CHECK(hosted.Balance("Company1") == ada);
}


TEST_CASE("Cancelled before launch, an expedition gives back what it holds and frees its sites")
{
	Hosted hosted;
	const Content::ExpeditionTuning &tuning = hosted.Contents().tuning.expeditions;
	entt::registry &registry = hosted.world.Registry();
	const std::int64_t mobilisation = tuning.services * tuning.mobilisationBps / 10'000;
	REQUIRE(hosted.Fund() == Result::Succeeded);

	// Fixture bootstrap: part of its steel aboard Ada's ship, docked at its venue as it delivers.
	const entt::entity ship = hosted.Find(Kind::Ship, "Ship1");
	const std::string was = registry.get<World::Ship>(ship).dockedAt;
	registry.get<World::Ship>(ship).dockedAt = kOrigin;
	registry.get<World::Cargo>(ship).lots = {{"ItemSteel", 600}};
	REQUIRE(
	    hosted.Run(
	        kAda, Company::kDeliverExpedition, Company::DeliverExpedition{"Expedition1", "Ship1"}) ==
	    Result::Succeeded);
	registry.get<World::Ship>(ship).dockedAt = was;
	const auto steel = [&]
	{
		const auto *pStock = registry.try_get<World::Stock>(hosted.Find(Kind::Company, "Company1"));
		const World::Holding *pHeld =
		    pStock ? World::Find(pStock->holdings, kOrigin, "ItemSteel") : nullptr;
		return pHeld ? pHeld->available : 0;
	};
	const std::uint64_t stocked = steel();

	// Its sponsor's alone: what it holds back to its company, the mobilisation and the steel's handling
	// (L49) spent, its steel back in its company's stock at the venue.
	CHECK(hosted.Cancel(kBea) == Result::NotAuthorised);
	Either(hosted, [](Hosted &world) { return world.Cancel(); });
	const World::Expedition &expedition = hosted.Expedition();
	CHECK(expedition.phase == ExpeditionPhase::Cancelled);
	CHECK(expedition.reserved == 0);
	const std::int64_t handled = World::ChargeOf(
	    World::BaseWorth(hosted.Contents(), "ItemSteel", 600),
	    hosted.Contents().tuning.haulage.handlingBps);
	CHECK(hosted.Balance("Company1") == kWealth - mobilisation - handled);
	CHECK(steel() == stocked + 600);
	CHECK_FALSE(registry.all_of<World::Stock>(hosted.Find(Kind::Expedition, "Expedition1")));

	// Nothing more of it: no delivery, launch, cap, extension or second cancellation.
	CHECK(hosted.Deliver() == Result::Closed);
	CHECK(hosted.Launch() == Result::Closed);
	CHECK(hosted.Raise(1) == Result::Closed);
	CHECK(hosted.Extend() == Result::Closed);
	CHECK(hosted.Cancel() == Result::Closed);

	// Its sites are free for another's, which once launched is cancelled no more.
	REQUIRE(hosted.Fund(kBea, "Company2") == Result::Succeeded);
	REQUIRE(hosted.Deliver("Expedition2", kBea, "Ship2") == Result::Succeeded);
	hosted.Work("Expedition2");
	REQUIRE(hosted.Launch(kBea, "Expedition2") == Result::Succeeded);
	CHECK(hosted.Cancel(kBea, "Expedition2") == Result::Closed);
}


TEST_CASE("A government's cancelled expedition drops its open tenders, its awarded ones delivering on")
{
	Hosted hosted;
	const Content::ExpeditionTuning &tuning = hosted.Contents().tuning.expeditions;
	const Content::ProcurementTuning &procurement = hosted.Contents().tuning.procurement;
	entt::registry &registry = hosted.world.Registry();
	hosted.Govern();
	// The funding holds the services, the contingency and the equipment's public tenders (D-168),
	// more than Govern leaves the treasury.
	hosted.Treasury() = 100'000'000;
	REQUIRE(hosted.FundPublic() == Result::Succeeded);
	const World::Expedition &expedition = hosted.Expedition();
	const auto tender = [&](const std::string &id) -> const World::Tender &
	{ return registry.get<const World::Tender>(hosted.Find(Kind::Tender, id)); };

	// Its first good awarded to Bea's company, then its second tendered and bid on, still open.
	const Content::ItemTotes &first = tuning.inputs[0];
	const Content::ItemTotes &second = tuning.inputs[1];
	(void)hosted.Tender({first});
	const std::string awarded = hosted.OpenTender(first.itemId);
	hosted.Award();
	REQUIRE(tender(awarded).state == World::TenderState::Awarded);
	const std::int64_t budget = hosted.Tender({second});
	const std::string open = hosted.OpenTender(second.itemId);

	// What it holds back in the treasury, and the open tender's budget as the step's tenders cancel it.
	const std::int64_t treasury = hosted.Treasury();
	const std::int64_t holding = expedition.reserved;
	Either(hosted, [](Hosted &world) { return world.Cancel(); });
	CHECK(hosted.Treasury() == treasury + holding + budget);
	CHECK(tender(open).state == World::TenderState::Cancelled);
	CHECK(expedition.reserved == 0);

	// The awarded tender keeps its obligation, delivered into the expedition, which holds it for its
	// region, and paid from the tender's account.
	REQUIRE(hosted.Supply(awarded) == Result::Succeeded);
	CHECK(tender(awarded).state == World::TenderState::Fulfilled);
	const World::Holding *pHeld = World::Find(
	    registry.get<World::Stock>(hosted.Find(Kind::Expedition, "Expedition1")).holdings,
	    kPublicOrigin, first.itemId);
	REQUIRE(pHeld);
	CHECK(pHeld->available == first.totes);
	CHECK(expedition.phase == ExpeditionPhase::Cancelled);
	CHECK(hosted.Treasury() == treasury + holding + budget);

	// Nothing more is tendered for it.
	CHECK(
	    hosted.Run(
	        kAda, Procurement::kPublish,
	        Procurement::Publish{
	            std::string{kRegion}, "Expedition1", second.itemId, std::string{kPublicOrigin}, 1, 1,
	            procurement.minBidDays, procurement.maxDeliveryDays},
	        Procurement::kVersion) == Result::InvalidQuantity);
}


TEST_CASE("A preparation not launched by its deadline pauses until its sponsor extends it, at no cost")
{
	Hosted hosted;
	const Content::ExpeditionTuning &tuning = hosted.Contents().tuning.expeditions;
	const std::uint64_t day = hosted.DaySteps();
	REQUIRE(hosted.Fund() == Result::Succeeded);
	World::Expedition &expedition = hosted.Expedition();
	const std::int64_t funded = expedition.reserved;
	CHECK(expedition.deadline == hosted.world.Clock().Step() - 1 + (day * tuning.deadlineDays));
	CHECK(hosted.Extend() == Result::Closed);

	// Fixture bootstrap: its deadline three days into its origin gate's work, not 45 days on.
	REQUIRE(hosted.Deliver() == Result::Succeeded);
	const std::uint64_t begun = expedition.begun;
	expedition.deadline = begun + (3 * day);
	const std::uint64_t deadline = expedition.deadline;

	// Paused there: its work's days passed, but not launched until extended, by its sponsor alone.
	hosted.PassTo(begun + (tuning.workDays * day) + day);
	CHECK(hosted.Launch() == Result::Closed);
	CHECK(hosted.Extend(kBea) == Result::NotAuthorised);

	// Extended, its work goes on from where it paused, its deadline as far again.
	Either(hosted, [](Hosted &world) { return world.Extend(); });
	const std::uint64_t extended = hosted.world.Clock().Step() - 1;
	CHECK(expedition.deadline == extended + (day * tuning.deadlineDays));
	CHECK(expedition.begun == begun + (extended - deadline));
	hosted.PassTo(expedition.begun + (tuning.workDays * day) - 1);
	CHECK(hosted.Launch() == Result::Closed);

	// No penalty beyond the time: nothing charged to pause or extend it, the services paid and the
	// contingency back as on time.
	CHECK(expedition.reserved == funded);
	const std::int64_t before = hosted.Balance("Company1");
	REQUIRE(hosted.Launch() == Result::Succeeded);
	CHECK(hosted.Balance("Company1") == before + (tuning.services * tuning.contingencyBps / 10'000));
}


// Iphis, the planet of Tiryns with no moongate, hauled one from Ariadne's (L35), and where each gate
// stands.
constexpr std::string_view kIphis = "PlanetIphis";
constexpr std::string_view kAriadne = "PlanetAriadne";
constexpr std::string_view kIphisGate = "MoongateIphisAriadne";
constexpr std::string_view kAriadneGate = "MoongateAriadneIphis";
constexpr std::string_view kKeleos = "VenueMiklagardr";


TEST_CASE(
    "A hauled moongate joins a planet that had none, its fare set by its owner, and a ship crosses it")
{
	Hosted hosted;
	const Content::ContentSet &content = hosted.Contents();
	entt::registry &registry = hosted.world.Registry();
	const Content::MoongateTuning &tuning = content.tuning.moongates;
	const entt::entity ship = hosted.Find(Kind::Ship, "Ship1");

	// Ada's ship flown from Phestos to Bifrost, on Ariadne in Tiryns, where it hauls.
	REQUIRE(hosted.Go(kAda, "Ship1", kOrigin) == Result::Succeeded);
	hosted.Fly("Ship1");
	const auto haul = [&](const Actor &actor, std::string_view shipId, std::string_view planet,
	                      std::string_view partner)
	{
		return hosted.Run(
		    actor, Company::kHaulMoongate,
		    Company::HaulMoongate{std::string{shipId}, std::string{planet}, std::string{partner}});
	};
	const auto lots = [&](std::uint64_t spare)
	{
		World::Cargo &cargo = registry.get<World::Cargo>(ship);
		cargo.lots.clear();
		for (const Content::ItemTotes &good : tuning.inputs)
			cargo.lots.push_back({good.itemId, good.totes + spare});
		std::ranges::sort(cargo.lots, {}, &World::Lot::itemId);
	};

	// Refused, writing nothing: for what the haul needs and what it cannot be.
	const std::size_t links = hosted.Links();
	const std::int64_t wealth = hosted.Balance("Company1");
	CHECK(haul(kAda, "Ship9", kIphis, kAriadne) == Result::UnknownTarget);
	CHECK(haul(kBea, "Ship1", kIphis, kAriadne) == Result::NotAuthorised);
	CHECK(haul(kAda, "Ship1", kIphis, kAriadne) == Result::InsufficientStock);
	lots(0);
	CHECK(haul(kAda, "Ship1", kIphis, kIphis) == Result::InvalidQuantity);
	CHECK(haul(kAda, "Ship1", "PlanetNowhere", kAriadne) == Result::UnknownTarget);
	CHECK(haul(kAda, "Ship1", "PlanetKeleos", kAriadne) == Result::UnknownTarget);
	CHECK(haul(kAda, "Ship1", kIphis, "PlanetKeleos") == Result::UnknownTarget);
	CHECK(haul(kAda, "Ship1", kAriadne, kIphis) == Result::UnknownTarget);
	CHECK(haul(kAda, "Ship1", kAriadne, "PlanetBrontes") == Result::SiteTaken);
	hosted.Balance("Company1") = tuning.services - 1;
	CHECK(haul(kAda, "Ship1", kIphis, kAriadne) == Result::InsufficientFunds);
	hosted.Balance("Company1") = wealth;
	World::Ship &record = registry.get<World::Ship>(ship);
	const std::string docked = record.dockedAt;
	record.dockedAt.clear();
	CHECK(haul(kAda, "Ship1", kIphis, kAriadne) == Result::NotDocked);
	record.dockedAt = docked;
	CHECK(hosted.Links() == links);
	CHECK(
	    Space::Gates::FindGate(registry, Jettison::Sim::FrameId(kOriginSystem), kIphisGate) ==
	    entt::null);

	// Hauled with a spare tote of each aboard: the kit consumed and the services paid, the spare kept.
	lots(1);
	const std::vector<std::byte> saved = hosted.world.Save();
	REQUIRE(haul(kAda, "Ship1", kIphis, kAriadne) == Result::Succeeded);
	CHECK(hosted.Balance("Company1") == wealth - tuning.services);
	World::Cargo &cargo = registry.get<World::Cargo>(ship);
	REQUIRE(cargo.lots.size() == tuning.inputs.size());
	for (const World::Lot &lot : cargo.lots)
		CHECK(lot.totes == 1);
	CHECK(hosted.Links() == links + 1);
	const std::uint64_t tiryns = Jettison::Sim::FrameId(kOriginSystem);
	const entt::entity there = Space::Gates::FindGate(registry, tiryns, kIphisGate);
	const entt::entity hub = Space::Gates::FindGate(registry, tiryns, kAriadneGate);
	REQUIRE(there != entt::null);
	REQUIRE(hub != entt::null);
	for (const entt::entity gate : {there, hub})
	{
		const World::GateFare &fare = registry.get<const World::GateFare>(gate);
		CHECK(fare.moongate);
		CHECK(fare.companyId == "Company1");
		CHECK(fare.operatorId.empty());
		CHECK(fare.scaleBps == 10'000);
	}

	// Its link's usual passage is a moongates': the farther planet's distance from the star.
	const Space::StarSystem &tirynsSystem = content.systems[hosted.SystemIndex(kOriginSystem)];
	const double metres = std::max(
	    tirynsSystem.bodies[static_cast<std::size_t>(tirynsSystem.Find(kIphis))].orbit.semiMajorAxis,
	    tirynsSystem.bodies[static_cast<std::size_t>(tirynsSystem.Find(kAriadne))].orbit.semiMajorAxis);
	const auto link = Jettison::Transit::Through(registry, {tiryns, std::string{kIphisGate}});
	REQUIRE(link);
	CHECK(
	    registry.get<const Jettison::Transit::Link>(link->link).seconds ==
	    doctest::Approx(Space::PassageWithin(content.galaxy, metres).seconds));

	// Planned from Ariadne to Keleos by its stargate, Iphis's moongate is a moongate's toll for the two
	// gates' distance now, scaled by its owner: Ada sets it from a tenth to ten, Bea cannot. (Iphis is
	// the farthest planet, so its passage the longest: an ordinary journey still goes by Brontes or
	// Elektra, and the plan is held to this route.)
	const std::vector<std::string> route{std::string{kAriadneGate}, "GateIphisKeleos"};
	const auto planned = [&]
	{
		const auto way = Manifest::Travel::Plan(
		    registry, content, registry.get<const Jettison::Sim::InFrame>(ship).frame,
		    registry.get<const Jettison::Sim::Transform>(ship).position,
		    registry.get<const World::Ship>(ship).dockedAt, kKeleos, false, ship, route);
		REQUIRE(way);
		REQUIRE(way->jumps.size() == 2);
		CHECK(way->jumps[0].gate == kAriadneGate);
		CHECK(way->jumps[0].arrivalGate == kIphisGate);
		CHECK(way->jumps[1].gate == "GateIphisKeleos");
		return way->jumps[0].toll;
	};
	const auto scale = [&](const Actor &actor, int scaleBps)
	{
		return hosted.Run(
		    actor, Manifest::Travel::kSetFareScale,
		    Manifest::Travel::SetFareScale{std::string{kAriadneGate}, scaleBps},
		    Manifest::Travel::kVersion);
	};
	CHECK(scale(kBea, 20'000) == Result::NotAuthorised);
	CHECK(scale(kAda, 999) == Result::InvalidQuantity);
	CHECK(scale(kAda, 100'001) == Result::RateTooHigh);
	const auto tollNow = [&](int scaleBps)
	{
		const double au = glm::distance(
		                      registry.get<const Jettison::Sim::Transform>(there).position,
		                      registry.get<const Jettison::Sim::Transform>(hub).position) /
		                  Space::kMetresPerAu;
		return std::llround(au * 125.0) * scaleBps / 10'000;
	};
	CHECK(planned() == tollNow(10'000));
	for (const int scaleBps : {1000, 100'000})
	{
		REQUIRE(scale(kAda, scaleBps) == Result::Succeeded);
		CHECK(planned() == tollNow(scaleBps));
		CHECK(tollNow(scaleBps) > 0);
	}

	// A ship enters it at Ariadne's gate and comes out at Iphis's, in the seconds the distance then
	// takes, and the same loaded from a save made on the lane.
	hosted.world.Commands().Push(Space::EnterLane{{}, ship, std::string{kAriadneGate}});
	const double apart = glm::distance(
	    registry.get<const Jettison::Sim::Transform>(there).position,
	    registry.get<const Jettison::Sim::Transform>(hub).position);
	hosted.world.Step();
	REQUIRE(registry.all_of<Space::OnLane>(ship));
	CHECK(registry.get<const Space::OnLane>(ship).arrival == kIphisGate);
	const double seconds = Space::PassageWithin(content.galaxy, apart).seconds;
	const std::uint64_t arrives = registry.get<const Space::OnLane>(ship).arrivalStep;
	CHECK(
	    arrives == hosted.world.Clock().Step() - 1 +
	                   Jettison::Time::StepsFor(
	                       seconds, hosted.world.FixedStep(), Jettison::Time::StepRounding::Up, 1)
	                       .value());
	Hosted loaded;
	loaded.world.Load(hosted.world.Save());
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
	hosted.PassTo(arrives + 1);
	loaded.PassTo(arrives + 1);
	CHECK_FALSE(registry.all_of<Space::OnLane>(ship));
	CHECK(
	    glm::distance(
	        registry.get<const Jettison::Sim::Transform>(ship).position,
	        registry.get<const Jettison::Sim::Transform>(there).position) < 1000.0);
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());

	// The haul replayed from the save before it is the same world.
	Hosted replayed;
	replayed.world.Load(saved);
	REQUIRE(
	    replayed.Run(
	        kAda, Company::kHaulMoongate,
	        Company::HaulMoongate{"Ship1", std::string{kIphis}, std::string{kAriadne}}) ==
	    Result::Succeeded);
	CHECK(Space::Gates::FindGate(replayed.world.Registry(), tiryns, kIphisGate) != entt::null);
	CHECK(replayed.Links() == links + 1);
}


TEST_CASE(
    "A planet with a moongate, or a gate of the name its hauled one would take, is no site for a haul")
{
	Hosted hosted;
	entt::registry &registry = hosted.world.Registry();
	REQUIRE(hosted.Go(kAda, "Ship1", kOrigin) == Result::Succeeded);
	hosted.Fly("Ship1");
	World::Cargo &cargo = registry.get<World::Cargo>(hosted.Find(Kind::Ship, "Ship1"));
	for (const Content::ItemTotes &good : hosted.Contents().tuning.moongates.inputs)
		cargo.lots.push_back({good.itemId, good.totes});
	std::ranges::sort(cargo.lots, {}, &World::Lot::itemId);
	const auto haul = [&](std::string_view planet, std::string_view partner)
	{
		return hosted.Run(
		    kAda, Company::kHaulMoongate,
		    Company::HaulMoongate{"Ship1", std::string{planet}, std::string{partner}});
	};

	// A gate that leads nowhere, standing in the name Iphis's moongate would take (L11's gate sites).
	Space::Body site;
	site.name = std::string{kIphisGate};
	site.kind = Space::BodyKind::JumpPoint;
	site.parent = std::string{kIphis};
	site.radius = 500.0;
	site.orbit.semiMajorAxis = 1.4e7;
	site.orbit.meanAnomalyAtEpoch = 1.0;
	(void)hosted.services.fleet.Gates().AddSite(
	    hosted.world, Jettison::Sim::FrameId(kOriginSystem), site);
	CHECK(haul(kIphis, kAriadne) == Result::SiteTaken);
	CHECK(hosted.Links() == 0);

	// A planet with a moongate already.
	CHECK(haul("PlanetBrontes", kAriadne) == Result::SiteTaken);
	CHECK(hosted.Links() == 0);
}
