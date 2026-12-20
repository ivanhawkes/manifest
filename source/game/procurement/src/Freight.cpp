#include <manifest/procurement/Freight.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <jettison/core/Assert.h>
#include <jettison/math/Integer.h>
#include <jettison/profile/Profile.h>
#include <jettison/reflect/Reflect.h>

#include <manifest/config/SimulationConfig.h>
#include <manifest/procurement/Procurement.h>
#include <manifest/trade/Economy.h>
#include <manifest/world/Periods.h>
#include <manifest/world/World.h>

namespace Manifest::Freight
{
namespace
{
using Command::Actor;
using Command::Result;
using Jettison::Sim::SimWorld;
using World::Kind;
using World::TenderState;

struct Rules
{
	World::Identities *pIdentities{nullptr};
	const Command::Requests *pRequests{nullptr};
	Content::ProcurementTuning tuning;
	std::int64_t bondBps{0};
	std::uint64_t stepsPerDay{0};
};


// Open or awarded: still to be carried.
bool Live(const World::Freight &freight)
{
	return freight.state == TenderState::Open || freight.state == TenderState::Awarded;
}


// Credits the account. What a contract returns or pays out was the world's already, so only a balance
// near the limit overflows, an invariant breach that stops the step rather than wrap.
void Credit(std::int64_t &balance, std::int64_t amount)
{
	if (amount > Core::kMaxCredits - balance)
		throw std::overflow_error{"a freight payment exceeds its account"};
	balance += amount;
}


std::int64_t &BalanceOf(entt::registry &registry, const Rules &rules, Kind kind, const std::string &id)
{
	return registry.get<World::Account>(rules.pIdentities->Require(kind, id)).balance;
}


// The bond on a winning fee: the rate's share of it, rounded up.
std::int64_t BondOf(std::int64_t fee, std::int64_t bps)
{
	return Jettison::Math::MulDiv(fee, bps, Core::kWholeBps, Jettison::Math::Round::Up).value();
}


// The company the actor is principal of: UnknownTarget for none, NotAuthorised for another's.
Result Acts(
    const entt::registry &registry, const Rules &rules, const Actor &actor,
    const std::string &companyId)
{
	const entt::entity company = rules.pIdentities->Find(Kind::Company, companyId);
	if (company == entt::null)
		return Result::UnknownTarget;
	return registry.get<const World::Company>(company).principalId == actor.id ? Result::Succeeded
	                                                                           : Result::NotAuthorised;
}


// The totes of the warehouse's room at the venue for the item: what it holds, resting buys' room apart.
std::uint64_t Room(const World::Stock &stock, std::string_view venueId, std::string_view itemId)
{
	const World::Holding *pHeld = World::Find(stock.holdings, venueId, itemId);
	const std::uint64_t warehoused = pHeld != nullptr ? pHeld->available + pHeld->reserved : 0;
	return Core::kMaxWarehouseTotes > warehoused ? Core::kMaxWarehouseTotes - warehoused : 0;
}


// Adds totes to the company's holding at the venue, which the caller has checked has room.
void Stow(World::Stock &stock, std::string_view venueId, std::string_view itemId, std::uint64_t totes)
{
	if (totes == 0)
		return;
	const World::HoldingKey key{venueId, itemId};
	const auto holding = std::ranges::lower_bound(stock.holdings, key, {}, World::KeyOf);
	if (holding != stock.holdings.end() && World::KeyOf(*holding) == key)
		holding->available += totes;
	else
		stock.holdings.insert(holding, {std::string{venueId}, std::string{itemId}, totes, 0});
}


// The goods of a contract still to come back to its shipper, at the origin: those not delivered. A
// warehouse with no room for them loses the rest.
void TakeBack(SimWorld &world, const Rules &rules, const World::Freight &freight)
{
	World::Stock &stock = world.Registry().get<World::Stock>(
	    rules.pIdentities->Require(Kind::Company, freight.companyId));
	Stow(
	    stock, freight.originId, freight.itemId,
	    std::min(freight.totes - freight.delivered, Room(stock, freight.originId, freight.itemId)));
}


// Closes a contract: its account's rest returned to the shipper and its undelivered goods back at the
// origin.
void Close(SimWorld &world, const Rules &rules, entt::entity entity, TenderState state)
{
	entt::registry &registry = world.Registry();
	World::Freight &freight = registry.get<World::Freight>(entity);
	const std::string &id = registry.get<const World::Identity>(entity).id;
	const entt::entity account = rules.pIdentities->Require(Kind::TenderAccount, id);
	const std::int64_t returned = registry.get<const World::Account>(account).balance;
	Credit(BalanceOf(registry, rules, Kind::CompanyAccount, freight.companyId), returned);
	if (returned > 0)
		world.Events().Emit(
		    World::Activity{
		        .what = "freight",
		        .companyId = freight.companyId,
		        .placeId = freight.originId,
		        .itemId = freight.itemId,
		        .credits = returned});
	rules.pIdentities->Destroy(registry, account);
	TakeBack(world, rules, freight);
	freight.state = state;
	freight.closed = world.Clock().Step();
}


// The shipper's closed contracts beyond procurement.keptClosed, oldest closed first, dropped.
void Prune(SimWorld &world, const Rules &rules, const std::string &companyId)
{
	entt::registry &registry = world.Registry();
	std::vector<std::tuple<std::uint64_t, std::string, entt::entity>> closed;
	for (const auto [entity, identity, freight] :
	     registry.view<const World::Identity, const World::Freight>().each())
		if (!Live(freight) && freight.companyId == companyId)
			closed.emplace_back(freight.closed, identity.id, entity);
	if (closed.size() <= rules.tuning.keptClosed)
		return;
	std::ranges::sort(closed);
	closed.resize(closed.size() - rules.tuning.keptClosed);
	for (const auto &[step, id, entity] : closed)
		rules.pIdentities->Destroy(registry, entity);
}


// Drops a contract's bids.
void DropBids(SimWorld &world, const Rules &rules, const std::string &id)
{
	entt::registry &registry = world.Registry();
	std::vector<entt::entity> bids;
	for (const auto [bid, placed] : registry.view<const World::Bid>().each())
		if (placed.tenderId == id)
			bids.push_back(bid);
	for (const entt::entity bid : bids)
		rules.pIdentities->Destroy(registry, bid);
}


// Ends an awarded contract: the bond's share of the totes undelivered, rounded down, forfeit to the
// shipper as its compensation and the rest returned to the carrier, all of it once every tote is
// delivered. Fulfilled then, in default otherwise.
void Settle(SimWorld &world, const Rules &rules, entt::entity entity)
{
	entt::registry &registry = world.Registry();
	const World::Freight &freight = registry.get<const World::Freight>(entity);
	const entt::entity bond =
	    rules.pIdentities->Require(Kind::BondAccount, registry.get<const World::Identity>(entity).id);
	const std::int64_t held = registry.get<const World::Account>(bond).balance;
	const auto missing = static_cast<std::int64_t>(freight.totes - freight.delivered);
	const std::int64_t forfeit =
	    Jettison::Math::MulDiv(
	        held, missing, static_cast<std::int64_t>(freight.totes), Jettison::Math::Round::Down)
	        .value();
	Credit(BalanceOf(registry, rules, Kind::CompanyAccount, freight.companyId), forfeit);
	Credit(BalanceOf(registry, rules, Kind::CompanyAccount, freight.carrierId), held - forfeit);
	if (forfeit > 0)
		world.Events().Emit(
		    World::Activity{
		        .what = "bond-forfeit",
		        .companyId = freight.companyId,
		        .placeId = freight.destinationId,
		        .credits = forfeit});
	world.Events().Emit(
	    World::Activity{
	        .what = "bond-returned",
	        .companyId = freight.carrierId,
	        .placeId = freight.destinationId,
	        .credits = held - forfeit});
	rules.pIdentities->Destroy(registry, bond);
	const std::string shipper = freight.companyId;
	Close(world, rules, entity, missing == 0 ? TenderState::Fulfilled : TenderState::Defaulted);
	Prune(world, rules, shipper);
}


// An open contract's bidding closed: to its lowest bid, then its earliest accepted, then its company's
// ID, whose company can fund the bond, moved into the contract's BondAccount, the fee beyond its price
// returned; unawarded with none. Its bids are dropped either way.
void AwardAt(SimWorld &world, const Rules &rules, entt::entity entity)
{
	entt::registry &registry = world.Registry();
	const std::string id = registry.get<const World::Identity>(entity).id;
	std::vector<std::tuple<std::int64_t, std::uint64_t, std::uint64_t, std::string>> bids;
	for (const auto [bid, placed] : registry.view<const World::Bid>().each())
		if (placed.tenderId == id)
			bids.emplace_back(placed.total, placed.step, placed.order, placed.companyId);
	std::ranges::sort(bids);
	World::Award award = bids.empty() ? World::Award::NoBids : World::Award::Unbonded;
	std::optional<std::size_t> won;
	for (std::size_t at = 0; at < bids.size() && !won; ++at)
		if (BalanceOf(registry, rules, Kind::CompanyAccount, std::get<3>(bids[at])) >=
		    BondOf(std::get<0>(bids[at]), rules.bondBps))
		{
			won = at;
			award = at == 0 ? World::Award::Lowest : World::Award::PastUnbonded;
		}
	DropBids(world, rules, id);
	World::Freight &freight = registry.get<World::Freight>(entity);
	freight.award = award;
	if (!won)
	{
		const std::string shipper = freight.companyId;
		Close(world, rules, entity, TenderState::Unawarded);
		Prune(world, rules, shipper);
		return;
	}
	const std::int64_t price = std::get<0>(bids[*won]);
	const std::string &carrier = std::get<3>(bids[*won]);
	const std::int64_t bond = BondOf(price, rules.bondBps);
	BalanceOf(registry, rules, Kind::CompanyAccount, carrier) -= bond;
	world.Events().Emit(
	    World::Activity{
	        .what = "bond", .companyId = carrier, .placeId = freight.originId, .credits = -bond});
	registry.emplace<World::Account>(
	    rules.pIdentities->MustCreate(registry, Kind::BondAccount, id), bond);
	std::int64_t &reserved = BalanceOf(registry, rules, Kind::TenderAccount, id);
	Credit(BalanceOf(registry, rules, Kind::CompanyAccount, freight.companyId), reserved - price);
	if (reserved > price)
		world.Events().Emit(
		    World::Activity{
		        .what = "freight",
		        .companyId = freight.companyId,
		        .placeId = freight.originId,
		        .itemId = freight.itemId,
		        .credits = reserved - price});
	reserved = price;
	freight.state = TenderState::Awarded;
	freight.carrierId = carrier;
	freight.price = price;
	freight.bond = bond;
	freight.deliveryClose = world.Clock().Step() + freight.deliveryDays * rules.stepsPerDay;
}


bool VenueOpen(const entt::registry &registry, const Rules &rules, const std::string &venueId)
{
	const entt::entity broker = rules.pIdentities->Find(Kind::Broker, venueId);
	return broker != entt::null && !registry.get<const World::Broker>(broker).operatorId.empty();
}


Result Posts(SimWorld &world, const Rules &rules, const Actor &actor, const Post &post)
{
	entt::registry &registry = world.Registry();
	if (const Result acts = Acts(registry, rules, actor, post.companyId); acts != Result::Succeeded)
		return acts;
	const entt::entity broker = rules.pIdentities->Find(Kind::Broker, post.originId);
	if (broker == entt::null || rules.pIdentities->Find(Kind::Broker, post.destinationId) == entt::null)
		return Result::UnknownTarget;
	// A port site no company has built takes and sends no goods (L05).
	if (post.originId == post.destinationId || !VenueOpen(registry, rules, post.originId) ||
	    !VenueOpen(registry, rules, post.destinationId))
		return Result::WrongVenue;
	const Content::ProcurementTuning &tuning = rules.tuning;
	if (post.totes == 0 || post.totes > Core::kMaxWarehouseTotes || post.bidDays < tuning.minBidDays ||
	    post.bidDays > tuning.maxBidDays || post.deliveryDays < tuning.minDeliveryDays ||
	    post.deliveryDays > tuning.maxDeliveryDays)
		return Result::InvalidQuantity;
	if (post.fee < 1)
		return Result::InvalidPrice;
	std::uint32_t open = 0;
	for (const auto [entity, freight] : registry.view<const World::Freight>().each())
		open += Live(freight) && freight.companyId == post.companyId ? 1 : 0;
	if (open >= tuning.maxOpenTenders)
		return Result::LimitReached;
	World::Stock &stock =
	    registry.get<World::Stock>(rules.pIdentities->Require(Kind::Company, post.companyId));
	const World::HoldingKey key{post.originId, post.itemId};
	const auto holding = std::ranges::lower_bound(stock.holdings, key, {}, World::KeyOf);
	if (holding == stock.holdings.end() || World::KeyOf(*holding) != key ||
	    holding->available < post.totes)
		return Result::InsufficientStock;
	World::Account &account =
	    registry.get<World::Account>(rules.pIdentities->Require(Kind::CompanyAccount, post.companyId));
	if (account.balance < post.fee)
		return Result::InsufficientFunds;

	holding->available -= post.totes;
	if (holding->available == 0 && holding->reserved == 0)
		stock.holdings.erase(holding);
	account.balance -= post.fee;
	world.Events().Emit(
	    World::Activity{
	        .what = "freight",
	        .companyId = post.companyId,
	        .placeId = post.originId,
	        .toId = post.destinationId,
	        .itemId = post.itemId,
	        .totes = post.totes,
	        .credits = -post.fee});
	const std::string id = rules.pIdentities->MustIssue(Kind::Freight);
	const std::uint64_t now = world.Clock().Step();
	registry.emplace<World::Freight>(
	    rules.pIdentities->MustCreate(registry, Kind::Freight, id), post.companyId, post.itemId,
	    post.originId, post.destinationId, post.totes, post.fee, now,
	    now + post.bidDays * rules.stepsPerDay, post.deliveryDays, TenderState::Open, std::uint64_t{0});
	registry.emplace<World::Account>(
	    rules.pIdentities->MustCreate(registry, Kind::TenderAccount, id), post.fee);
	return Result::Succeeded;
}


Result Cancels(SimWorld &world, const Rules &rules, const Actor &actor, const Cancel &cancel)
{
	entt::registry &registry = world.Registry();
	const entt::entity entity = rules.pIdentities->Find(Kind::Freight, cancel.freightId);
	if (entity == entt::null)
		return Result::UnknownTarget;
	const World::Freight &freight = registry.get<const World::Freight>(entity);
	if (const Result acts = Acts(registry, rules, actor, freight.companyId); acts != Result::Succeeded)
		return acts;
	if (freight.state != TenderState::Open || world.Clock().Step() >= freight.bidClose)
		return Result::Closed;
	if (Room(
	        registry.get<const World::Stock>(
	            rules.pIdentities->Require(Kind::Company, freight.companyId)),
	        freight.originId, freight.itemId) < freight.totes)
		return Result::CapacityExceeded;
	const std::string shipper = freight.companyId;
	DropBids(world, rules, cancel.freightId);
	Close(world, rules, entity, TenderState::Cancelled);
	Prune(world, rules, shipper);
	return Result::Succeeded;
}


Result Bids(SimWorld &world, const Rules &rules, const Actor &actor, const Bid &bid)
{
	entt::registry &registry = world.Registry();
	const entt::entity entity = rules.pIdentities->Find(Kind::Freight, bid.freightId);
	if (entity == entt::null)
		return Result::UnknownTarget;
	if (const Result acts = Acts(registry, rules, actor, bid.companyId); acts != Result::Succeeded)
		return acts;
	const World::Freight &freight = registry.get<const World::Freight>(entity);
	const std::uint64_t now = world.Clock().Step();
	if (freight.state != TenderState::Open || now >= freight.bidClose)
		return Result::Closed;
	if (bid.fee < 1 || bid.fee > freight.budget)
		return Result::InvalidPrice;
	const std::string id = World::BidId(bid.freightId, bid.companyId);
	const entt::entity placed = rules.pIdentities->Find(Kind::Bid, id);
	World::Bid *pHeld = placed != entt::null ? &registry.get<World::Bid>(placed) : nullptr;
	if (bid.revision != (pHeld != nullptr ? pHeld->revision : 0))
		return Result::StaleRevision;
	if (pHeld == nullptr)
	{
		std::uint32_t bids = 0;
		for (const auto [other, each] : registry.view<const World::Bid>().each())
			bids += each.tenderId == bid.freightId ? 1 : 0;
		if (bids >= rules.tuning.maxBids)
			return Result::LimitReached;
	}
	const World::Bid accepted{
	    bid.freightId,
	    bid.companyId,
	    bid.fee,
	    pHeld != nullptr ? pHeld->revision + 1 : 1,
	    now,
	    rules.pRequests->RunningOrder(),
	    0};
	if (pHeld != nullptr)
		*pHeld = accepted;
	else
		registry.emplace<World::Bid>(rules.pIdentities->MustCreate(registry, Kind::Bid, id), accepted);
	return Result::Succeeded;
}


Result Withdraws(SimWorld &world, const Rules &rules, const Actor &actor, const Withdraw &withdraw)
{
	entt::registry &registry = world.Registry();
	const entt::entity entity = rules.pIdentities->Find(Kind::Freight, withdraw.freightId);
	if (entity == entt::null)
		return Result::UnknownTarget;
	if (const Result acts = Acts(registry, rules, actor, withdraw.companyId); acts != Result::Succeeded)
		return acts;
	const World::Freight &freight = registry.get<const World::Freight>(entity);
	if (freight.state != TenderState::Open || world.Clock().Step() >= freight.bidClose)
		return Result::Closed;
	const entt::entity placed =
	    rules.pIdentities->Find(Kind::Bid, World::BidId(withdraw.freightId, withdraw.companyId));
	if (placed == entt::null)
		return Result::UnknownTarget;
	rules.pIdentities->Destroy(registry, placed);
	return Result::Succeeded;
}


// What Collect and Deliver check alike: the contract, awarded and not past its delivery close, and
// the carrier's ship, docked at its origin or destination. Succeeded with both set, else the refusal.
Result Docked(
    SimWorld &world, const Rules &rules, const Actor &actor, const std::string &freightId,
    const std::string &shipId, bool atOrigin, entt::entity &freightEntity, entt::entity &shipEntity)
{
	entt::registry &registry = world.Registry();
	freightEntity = rules.pIdentities->Find(Kind::Freight, freightId);
	shipEntity = rules.pIdentities->Find(Kind::Ship, shipId);
	if (freightEntity == entt::null || shipEntity == entt::null)
		return Result::UnknownTarget;
	const World::Ship &ship = registry.get<const World::Ship>(shipEntity);
	if (const Result acts = Acts(registry, rules, actor, ship.companyId); acts != Result::Succeeded)
		return acts;
	const World::Freight &freight = registry.get<const World::Freight>(freightEntity);
	if (freight.state != TenderState::Awarded || world.Clock().Step() >= freight.deliveryClose)
		return Result::Closed;
	if (ship.companyId != freight.carrierId || (!freight.shipId.empty() && freight.shipId != shipId))
		return Result::NotAuthorised;
	if (ship.dockedAt.empty())
		return Result::NotDocked;
	if (World::SettingOut(registry, shipEntity))
		return Result::Travelling;
	return ship.dockedAt == (atOrigin ? freight.originId : freight.destinationId) ? Result::Succeeded
	                                                                              : Result::WrongVenue;
}


Result Collects(SimWorld &world, const Rules &rules, const Actor &actor, const Collect &collect)
{
	entt::registry &registry = world.Registry();
	entt::entity freightEntity = entt::null;
	entt::entity shipEntity = entt::null;
	if (const Result checked = Docked(
	        world, rules, actor, collect.freightId, collect.shipId, true, freightEntity, shipEntity);
	    checked != Result::Succeeded)
		return checked;
	World::Freight &freight = registry.get<World::Freight>(freightEntity);
	if (freight.collected == freight.totes)
		return Result::Closed;
	const World::Ship &ship = registry.get<const World::Ship>(shipEntity);
	const std::uint64_t hold =
	    rules.pIdentities->Hold(ship, registry.try_get<const World::Systems>(shipEntity)).value_or(0);
	const std::uint64_t taken = World::Carried(registry.get<const World::Cargo>(shipEntity)) +
	                            World::Chartered(registry, collect.shipId);
	const std::uint64_t free = hold - std::min(hold, taken);
	if (free == 0)
		return Result::CapacityExceeded;
	freight.collected += std::min(free, freight.totes - freight.collected);
	freight.shipId = collect.shipId;
	return Result::Succeeded;
}


Result Delivers(SimWorld &world, const Rules &rules, const Actor &actor, const Deliver &deliver)
{
	entt::registry &registry = world.Registry();
	entt::entity freightEntity = entt::null;
	entt::entity shipEntity = entt::null;
	if (const Result checked = Docked(
	        world, rules, actor, deliver.freightId, deliver.shipId, false, freightEntity, shipEntity);
	    checked != Result::Succeeded)
		return checked;
	World::Freight &freight = registry.get<World::Freight>(freightEntity);
	const std::uint64_t aboard = freight.collected - freight.delivered;
	if (aboard == 0)
		return Result::InsufficientStock;
	World::Stock &stock =
	    registry.get<World::Stock>(rules.pIdentities->Require(Kind::Company, freight.companyId));
	const std::uint64_t accepted = std::min(aboard, Room(stock, freight.destinationId, freight.itemId));
	if (accepted == 0)
		return Result::CapacityExceeded;

	// Its payment, and the bond back with the last tote, planned before anything is written.
	World::Freight after = freight;
	after.delivered += accepted;
	const std::int64_t paid = World::Owed(after) - World::Owed(freight);
	World::Account &carrier = registry.get<World::Account>(
	    rules.pIdentities->Require(Kind::CompanyAccount, freight.carrierId));
	const std::int64_t bond = after.delivered == after.totes
	                              ? BalanceOf(registry, rules, Kind::BondAccount, deliver.freightId)
	                              : 0;
	if (paid > Core::kMaxCredits - carrier.balance || bond > Core::kMaxCredits - carrier.balance - paid)
		return Result::CapacityExceeded;

	Stow(stock, freight.destinationId, freight.itemId, accepted);
	freight.delivered = after.delivered;
	BalanceOf(registry, rules, Kind::TenderAccount, deliver.freightId) -= paid;
	carrier.balance += paid;
	world.Events().Emit(
	    World::Activity{
	        .what = "freight",
	        .companyId = freight.carrierId,
	        .shipId = deliver.shipId,
	        .placeId = freight.destinationId,
	        .itemId = freight.itemId,
	        .totes = accepted,
	        .credits = paid});
	if (freight.delivered == freight.totes)
		Settle(world, rules, freightEntity);
	return Result::Succeeded;
}


Result Abandons(SimWorld &world, const Rules &rules, const Actor &actor, const Abandon &abandon)
{
	entt::registry &registry = world.Registry();
	const entt::entity entity = rules.pIdentities->Find(Kind::Freight, abandon.freightId);
	if (entity == entt::null)
		return Result::UnknownTarget;
	const World::Freight &freight = registry.get<const World::Freight>(entity);
	if (freight.carrierId.empty())
		return Result::Closed;
	if (const Result acts = Acts(registry, rules, actor, freight.carrierId); acts != Result::Succeeded)
		return acts;
	if (freight.state != TenderState::Awarded || world.Clock().Step() >= freight.deliveryClose)
		return Result::Closed;
	Settle(world, rules, entity);
	return Result::Succeeded;
}


void Run(SimWorld &world, const Rules &rules)
{
	ZoneScopedN("Manifest.Freight.Run");
	entt::registry &registry = world.Registry();
	const std::uint64_t now = world.Clock().Step();
	std::vector<std::pair<std::string, entt::entity>> lapsing;
	std::vector<std::pair<std::string, entt::entity>> closing;
	for (const auto [entity, identity, freight] :
	     registry.view<const World::Identity, const World::Freight>().each())
	{
		if (freight.state == TenderState::Awarded && freight.deliveryClose <= now)
			lapsing.emplace_back(identity.id, entity);
		if (freight.state == TenderState::Open && freight.bidClose <= now)
			closing.emplace_back(identity.id, entity);
	}
	std::ranges::sort(lapsing);
	std::ranges::sort(closing);

	// Defaults first, so a bond returned can fund an award closing in the same step.
	for (const auto &[id, entity] : lapsing)
		Settle(world, rules, entity);
	for (const auto &[id, entity] : closing)
		AwardAt(world, rules, entity);
}


// Registers a command by its handler, which runs on the world with the rules.
template <typename T>
void Add(
    Command::Requests &requests, const std::shared_ptr<const Rules> &rules, std::string_view name,
    Result (*run)(SimWorld &, const Rules &, const Actor &, const T &))
{
	requests.Register<T>(
	    std::string{name}, kVersion, Command::ActorKind::Principal,
	    [rules, run](SimWorld &on, const Actor &actor, const T &command)
	    { return run(on, *rules, actor, command); });
}


// The next bid or delivery close, never with none.
std::uint64_t RunNext(const SimWorld &world)
{
	const std::uint64_t now = world.Clock().Step();
	std::uint64_t next = std::numeric_limits<std::uint64_t>::max();
	for (const auto [entity, freight] : world.Registry().view<const World::Freight>().each())
	{
		if (freight.state == TenderState::Open)
			next = std::min(next, std::max(now, freight.bidClose));
		if (freight.state == TenderState::Awarded)
			next = std::min(next, std::max(now, freight.deliveryClose));
	}
	return next;
}
} // namespace


void RegisterTypes()
{
	static const bool registered = []
	{
		Command::RegisterTypes();
		using namespace Jettison::Reflect;
		constexpr Attribute kSaved = Attribute::Saved;
		RegisterType<Post>("Manifest.Freight.Post")
		    .Field<&Post::companyId>("companyId", kSaved)
		    .Field<&Post::itemId>("itemId", kSaved)
		    .Field<&Post::originId>("originId", kSaved)
		    .Field<&Post::destinationId>("destinationId", kSaved)
		    .Field<&Post::totes>("totes", kSaved)
		    .Field<&Post::fee>("fee", kSaved)
		    .Field<&Post::bidDays>("bidDays", kSaved)
		    .Field<&Post::deliveryDays>("deliveryDays", kSaved);
		RegisterType<Cancel>("Manifest.Freight.Cancel").Field<&Cancel::freightId>("freightId", kSaved);
		RegisterType<Bid>("Manifest.Freight.Bid")
		    .Field<&Bid::freightId>("freightId", kSaved)
		    .Field<&Bid::companyId>("companyId", kSaved)
		    .Field<&Bid::fee>("fee", kSaved)
		    .Field<&Bid::revision>("revision", kSaved);
		RegisterType<Withdraw>("Manifest.Freight.Withdraw")
		    .Field<&Withdraw::freightId>("freightId", kSaved)
		    .Field<&Withdraw::companyId>("companyId", kSaved);
		RegisterType<Collect>("Manifest.Freight.Collect")
		    .Field<&Collect::freightId>("freightId", kSaved)
		    .Field<&Collect::shipId>("shipId", kSaved);
		RegisterType<Deliver>("Manifest.Freight.Deliver")
		    .Field<&Deliver::freightId>("freightId", kSaved)
		    .Field<&Deliver::shipId>("shipId", kSaved);
		RegisterType<Abandon>("Manifest.Freight.Abandon")
		    .Field<&Abandon::freightId>("freightId", kSaved);
		return true;
	}();
	(void)registered;
}


void Register(
    SimWorld &world, Command::Requests &requests, World::Identities &identities,
    const Content::ContentSet &content)
{
	auto rules = std::make_shared<Rules>();
	rules->pIdentities = &identities;
	rules->pRequests = &requests;
	rules->tuning = content.tuning.procurement;
	rules->bondBps = std::llround(content.tuning.procurement.performanceSecurityRate * Core::kWholeBps);
	rules->stepsPerDay =
	    World::PeriodsOf(world.FixedStep(), content.tuning.economy.intervalSeconds).daySteps;

	Add<Post>(requests, rules, kPost, Posts);
	Add<Cancel>(requests, rules, kCancel, Cancels);
	Add<Bid>(requests, rules, kBid, Bids);
	Add<Withdraw>(requests, rules, kWithdraw, Withdraws);
	Add<Collect>(requests, rules, kCollect, Collects);
	Add<Deliver>(requests, rules, kDeliver, Delivers);
	Add<Abandon>(requests, rules, kAbandon, Abandons);

	using Jettison::Ecs::Access;
	world.RegisterSystem(
	    {.name = std::string{kFreight},
	     .phase = Jettison::Ecs::TickPhase::Simulation,
	     .access =
	         Access::Of<World::Company, World::Broker>()
	             .Writing<World::Freight, World::Account, World::Identity, World::Bid, World::Stock>(),
	     .after = {std::string{Procurement::kProjects}},
	     .run = [rules, &world](entt::registry &, double) { Run(world, *rules); },
	     .before = {std::string{Trade::kEconomy}}},
	    {.next = [](const SimWorld &target) { return RunNext(target); }});
}
} // namespace Manifest::Freight
