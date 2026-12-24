#include <manifest/query/Query.h>

#include <manifest/space/Cruise.h>
#include <manifest/space/Lanes.h>
#include <manifest/world/Customs.h>
#include <manifest/world/Markets.h>
#include <manifest/world/Social.h>
#include <manifest/world/World.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <set>
#include <string_view>
#include <tuple>

#include <jettison/core/Assert.h>
#include <jettison/core/Sorted.h>

namespace Manifest::Query
{
namespace
{
template <typename T> std::optional<T> Copied(const T *pValue)
{
	return pValue ? std::optional<T>{*pValue} : std::nullopt;
}


// A view of each of the kind's projects, in the order they were issued, with the goods delivered to it
// so far.
template <typename Project, typename View>
void AppendProjects(const entt::registry &registry, World::Kind kind, std::vector<View> &views)
{
	const auto idOf =
	    [&registry](entt::entity entity, const Project & /*project*/) -> const std::string &
	{ return registry.get<const World::Identity>(entity).id; };
	for (const entt::entity entity : World::InIssuedOrder<Project>(registry, kind, idOf))
	{
		const Project &project = registry.get<const Project>(entity);
		View &view = views.emplace_back(idOf(entity, project), project);
		if (const auto *pStock = registry.try_get<const World::Stock>(entity))
			view.delivered = pStock->holdings;
	}
}
} // namespace


Snapshot Observe(
    const Jettison::Sim::SimWorld &world, const World::Identities &identities,
    const Command::Actor &actor, std::string_view watched)
{
	const entt::registry &registry = world.Registry();
	Snapshot snapshot{world.Clock().Step(), {}};

	// Each player's company's score, by its principal, for the organisations they direct.
	std::map<std::string_view, std::optional<int>, std::less<>> scores;
	for (const auto &[entity, identity, company] :
	     registry.view<const World::Identity, const World::Company>().each())
	{
		const std::optional<int> score =
		    World::ScoreOf(registry, identities, entity, world.Clock().Step());
		snapshot.names.push_back({identity.id, company.displayName, score});
		scores.emplace(company.principalId, score);
		if (actor.kind != Command::ActorKind::Administrator && company.principalId != actor.id)
			continue;
		const entt::entity account = identities.Require(World::Kind::CompanyAccount, identity.id);
		snapshot.companies.push_back(
		    {identity.id,
		     company.displayName,
		     registry.get<World::Account>(account).balance,
		     registry.get<World::Stock>(entity).holdings,
		     {},
		     {},
		     {},
		     Copied(registry.try_get<World::Licences>(entity)).value_or(World::Licences{}).polities,
		     Copied(registry.try_get<World::Claims>(entity)).value_or(World::Claims{}).grants,
		     registry.get<World::Stock>(entity).loose,
		     Copied(registry.try_get<World::SocialScore>(entity))
		         .value_or(World::SocialScore{})
		         .marks});
	}
	std::ranges::sort(snapshot.companies, {}, &CompanyView::companyId);

	for (const auto &[entity, identity, ship] :
	     registry.view<const World::Identity, const World::Ship>().each())
	{
		if (CompanyView *owner =
		        Jettison::Core::FindSorted(snapshot.companies, ship.companyId, &CompanyView::companyId))
		{
			const auto *pJourney = registry.try_get<World::Journey>(entity);
			const auto *pSystems = registry.try_get<World::Systems>(entity);
			const auto *pFuel = registry.try_get<World::Fuel>(entity);
			const auto *pDamage = registry.try_get<World::Damage>(entity);
			const auto *pArrears = registry.try_get<World::Arrears>(entity);
			const auto *pCruising = registry.try_get<Space::Cruising>(entity);
			const auto *pLane = registry.try_get<Space::OnLane>(entity);
			const auto *pAboard = registry.try_get<World::Parties>(entity);
			const World::Cargo &cargo = registry.get<World::Cargo>(entity);
			owner->ships.push_back(
			    {identity.id,
			     ship.displayName,
			     ship.hullId,
			     ship.dockedAt,
			     cargo.lots,
			     pJourney ? std::optional{*pJourney} : std::nullopt,
			     cargo.opened,
			     registry.get<World::LifeSupport>(entity),
			     identities.Hold(ship, pSystems).value_or(0),
			     pSystems ? pSystems->fitted : std::vector<World::Fitting>{},
			     Copied(registry.try_get<World::Policy>(entity)),
			     Copied(registry.try_get<World::Job>(entity)),
			     pFuel ? *pFuel : World::Fuel{},
			     identities.FuelTanks(ship, pSystems).value_or(World::Fuel{}),
			     Copied(registry.try_get<World::Booking>(entity)),
			     pDamage ? pDamage->bill : 0,
			     pArrears ? pArrears->owed : 0,
			     Copied(registry.try_get<World::HardContact>(entity)),
			     Copied(registry.try_get<World::Insurance>(entity)),
			     ship.nameLocked,
			     pCruising ? pCruising->arrivalStep
			     : pLane   ? pLane->arrivalStep
			               : 0,
			     Copied(registry.try_get<World::StandingRoute>(entity)),
			     pAboard ? pAboard->parties : std::vector<World::Party>{}});
		}
	}
	for (const auto &[entity, identity, order] :
	     registry.view<const World::Identity, const World::Order>().each())
	{
		if (order.ownerKind != World::Kind::Company)
			continue;
		if (CompanyView *owner =
		        Jettison::Core::FindSorted(snapshot.companies, order.ownerId, &CompanyView::companyId))
			owner->orders.push_back({identity.id, order});
	}
	for (const auto &[entity, identity, bid] :
	     registry.view<const World::Identity, const World::Bid>().each())
	{
		if (CompanyView *owner =
		        Jettison::Core::FindSorted(snapshot.companies, bid.companyId, &CompanyView::companyId))
			owner->bids.push_back({identity.id, bid});
	}
	for (CompanyView &company : snapshot.companies)
	{
		std::ranges::sort(
		    company.ships, {}, [](const ShipView &view)
		    { return World::IssuedNumber(World::Kind::Ship, view.shipId).value_or(0); });
		std::ranges::sort(company.bids, {}, &BidView::bidId);
		std::ranges::sort(
		    company.orders, {}, [](const OrderView &view) { return view.order.sequence; });
	}

	if (actor.kind == Command::ActorKind::Principal)
	{
		const World::Markets markets = World::MarketsFor(registry, identities, actor.id, snapshot.step);
		if (markets.pPublished)
			for (const World::Report &published : markets.pPublished->reports)
			{
				const World::Report &report = *markets.Find(published.venueId);
				const entt::entity market = identities.Require(World::Kind::Market, report.venueId);
				snapshot.markets.push_back(
				    {report, report.source == World::Source::Docked, registry.get<World::Fees>(market),
				     Copied(registry.try_get<World::Terms>(market)),
				     registry.get<World::Haulage>(market)});
			}
	}
	const std::size_t governed = World::GovernedBy(registry, identities, actor.id);
	for (const auto &[entity, identity, region] :
	     registry.view<const World::Identity, const World::Region>().each())
	{
		RegionView &view = snapshot.regions.emplace_back();
		view.regionId = identity.id;
		view.planetId = region.planetId;
		view.governorId = region.governorId;
		view.population = region.population;
		view.health = region.health;
		view.happiness = region.happiness;
		view.wageTaxBps = region.wageTaxBps;
		view.minimumWageBps = region.minimumWageBps;
		const auto &production = registry.get<const World::Production>(
		    identities.Require(World::Kind::Employer, view.regionId));
		view.wageBps = World::PaidBps(region, production);
		if (snapshot.step < production.strikeEndsStep)
			view.strikeEndsStep = production.strikeEndsStep;
		view.quotaBps = region.quotaBps;
		view.fatigue = region.fatigue;
		view.grid = Copied(registry.try_get<const World::Grid>(entity));
		view.compute = Copied(registry.try_get<const World::Compute>(entity));
		view.corruption = World::CorruptionBandOf(identities, region.corruption);
		view.basicIncomeOn = region.basicIncomeOn;
		view.basicIncome = region.basicIncome;
		if (const auto *pFines = registry.try_get<const World::Fines>(entity))
		{
			view.overrideFineBps = pFines->overrideBps;
			view.pardons = pFines->pardons;
		}
		if (const auto *pBorrowing = registry.try_get<const World::Borrowing>(entity))
			view.credit = pBorrowing->lines;
		view.restorable = identities.Restorable(identity.id);
		std::string_view director;
		if (!region.governorId.empty())
		{
			const entt::entity governor =
			    identities.Require(World::Kind::Organisation, region.governorId);
			const World::Organisation &organisation = registry.get<World::Organisation>(governor);
			if (const auto *pBans = registry.try_get<const World::Bans>(governor))
				for (const World::Ban &ban : pBans->goods)
					view.bans.push_back(ban.itemId);
			view.governorName = organisation.displayName;
			view.playerGoverned = !organisation.principalId.empty();
			director = organisation.principalId;
		}
		view.price = World::RegionPrice(registry, identities, entity, governed);
		if (view.price && actor.kind == Command::ActorKind::Principal && !snapshot.companies.empty())
			*view.price -=
			    World::DebtCounted(registry, entity, snapshot.companies.front().companyId, *view.price);
		if (actor.kind != Command::ActorKind::Administrator &&
		    (director.empty() || director != actor.id))
			continue;
		const entt::entity treasury = identities.Require(World::Kind::PublicAccount, identity.id);
		view.treasury = registry.get<World::Account>(treasury).balance;
		view.knowledge = registry.get<const World::Knowledge>(entity);
		view.facilities = registry.get<const World::Facilities>(entity);
		view.development = Copied(registry.try_get<World::Development>(entity));
		for (const auto &[company, owner, debts] :
		     registry.view<const World::Identity, const World::Debts>().each())
			for (const World::Debt &debt : debts.debts)
				if (debt.kind == World::Kind::PublicAccount && debt.id == identity.id)
					view.owed.push_back({owner.id, debt.owed});
		std::ranges::sort(view.owed, {}, &FineOwed::companyId);
	}
	std::ranges::sort(snapshot.regions, {}, &RegionView::regionId);
	for (const auto &[entity, fare] : registry.view<const World::GateFare>().each())
		snapshot.gates.push_back(fare);
	std::ranges::sort(snapshot.gates, {}, &World::GateFare::gateId);
	if (actor.kind == Command::ActorKind::Principal)
	{
		std::set<std::string_view> directed;
		for (const auto &[entity, identity, organisation] :
		     registry.view<const World::Identity, const World::Organisation>().each())
			if (organisation.principalId == actor.id)
				directed.insert(identity.id);
		for (const auto &[entity, identity, broker] :
		     registry.view<const World::Identity, const World::Broker>().each())
			if (directed.contains(broker.operatorId))
				snapshot.operated.push_back(identity.id);
		for (const World::GateFare &fare : snapshot.gates)
			if (directed.contains(fare.operatorId) ||
			    (fare.operatorId.empty() &&
			     std::ranges::binary_search(
			         snapshot.companies, fare.companyId, {}, &CompanyView::companyId)))
				snapshot.operated.push_back(fare.gateId);
		std::ranges::sort(snapshot.operated);
	}
	for (const auto &[entity, identity, construction] :
	     registry.view<const World::Identity, const World::Construction>().each())
	{
		PortView &view = snapshot.ports.emplace_back(identity.id, construction);
		if (const auto *pStock = registry.try_get<const World::Stock>(entity))
			view.delivered = pStock->holdings;
		if (actor.kind != Command::ActorKind::Administrator &&
		    registry.get<const World::Company>(
		                identities.Require(World::Kind::Company, construction.companyId))
		            .principalId != actor.id)
			view.construction.reserved = 0;
	}
	std::ranges::sort(snapshot.ports, {}, &PortView::venueId);
	for (const auto &[entity, identity, operation] :
	     registry.view<const World::Identity, const World::Operation>().each())
	{
		OperationView &view = snapshot.operations.emplace_back(identity.id, operation);
		if (actor.kind != Command::ActorKind::Administrator)
			std::erase_if(
			    view.operation.bids,
			    [&snapshot](const World::OperatingBid &bid)
			    {
				    return !std::ranges::binary_search(
				        snapshot.companies, bid.companyId, {}, &CompanyView::companyId);
			    });
	}
	std::ranges::sort(snapshot.operations, {}, &OperationView::venueId);
	for (const auto &[entity, identity, upgrades] :
	     registry.view<const World::Identity, const World::Systems>().each())
		if (identity.kind == World::Kind::Market)
			snapshot.stations.push_back({identity.id, upgrades.fitted});
	std::ranges::sort(snapshot.stations, {}, &StationView::venueId);
	for (const auto &[entity, identity, booking] :
	     registry.view<const World::Identity, const World::Booking>().each())
		if (booking.Open() && std::ranges::binary_search(snapshot.operated, booking.venueId))
			snapshot.bookings.push_back({identity.id, booking});
	std::ranges::sort(
	    snapshot.bookings, {},
	    [](const BookingView &view) { return std::tie(view.booking.venueId, view.shipId); });
	for (const auto &[entity, clock] : registry.view<const World::RunningClock>().each())
		snapshot.running = clock.milliseconds;
	for (const auto &[entity, identity, deposits] :
	     registry.view<const World::Identity, const World::Deposits>().each())
	{
		const auto *pConcession = registry.try_get<const World::Concession>(entity);
		snapshot.deposits.push_back(
		    {identity.id, deposits, pConcession ? *pConcession : World::Concession{}});
	}
	std::ranges::sort(snapshot.deposits, {}, &DepositsView::regionId);
	AppendProjects<World::Extraction>(registry, World::Kind::Extraction, snapshot.extractions);
	AppendProjects<World::Colony>(registry, World::Kind::Colony, snapshot.colonies);
	AppendProjects<World::Expedition>(registry, World::Kind::Expedition, snapshot.expeditions);

	std::set<std::string_view> bidOn;
	for (const CompanyView &company : snapshot.companies)
		for (const BidView &view : company.bids)
			bidOn.insert(view.bid.tenderId);
	snapshot.tendersAt = watched;
	if (const entt::entity market = identities.Find(World::Kind::Market, watched); market != entt::null)
		if (const auto *pWaiting = registry.try_get<const World::Parties>(market))
			snapshot.passengers = pWaiting->parties;
	for (const auto &[entity, identity, tender] :
	     registry.view<const World::Identity, const World::Tender>().each())
	{
		const RegionView *region =
		    Jettison::Core::FindSorted(snapshot.regions, tender.regionId, &RegionView::regionId);
		const bool governs = region && region->treasury.has_value();
		if (governs || tender.venueId == watched || bidOn.contains(identity.id) ||
		    std::ranges::binary_search(
		        snapshot.companies, tender.companyId, {}, &CompanyView::companyId))
			snapshot.tenders.push_back({identity.id, tender});
	}
	std::ranges::sort(snapshot.tenders, {}, &TenderView::tenderId);

	const auto actors = [&snapshot](const std::string &companyId)
	{ return std::ranges::binary_search(snapshot.companies, companyId, {}, &CompanyView::companyId); };
	for (const auto &[entity, identity, freight] :
	     registry.view<const World::Identity, const World::Freight>().each())
		if ((freight.state == World::TenderState::Open && freight.originId == watched) ||
		    bidOn.contains(identity.id) || actors(freight.companyId) || actors(freight.carrierId))
			snapshot.freight.push_back({identity.id, freight});
	std::ranges::sort(
	    snapshot.freight, {}, [](const FreightView &view)
	    { return World::IssuedNumber(World::Kind::Freight, view.freightId).value_or(0); });
	for (const auto &[entity, identity, warrant] :
	     registry.view<const World::Identity, const World::Warrant>().each())
		if ((warrant.price > 0 && warrant.venueId == watched) || actors(warrant.holderId))
			snapshot.warrants.push_back({identity.id, warrant});
	std::ranges::sort(
	    snapshot.warrants, {}, [](const WarrantView &view)
	    { return World::IssuedNumber(World::Kind::Warrant, view.warrantId).value_or(0); });
	for (const auto &[entity, identity, forward] :
	     registry.view<const World::Identity, const World::Forward>().each())
	{
		const bool offered = forward.sellerId.empty() || forward.buyerId.empty();
		if ((offered && forward.venueId == watched) || actors(forward.sellerId) ||
		    actors(forward.buyerId))
			snapshot.forwards.push_back({identity.id, forward});
	}
	std::ranges::sort(
	    snapshot.forwards, {}, [](const ForwardView &view)
	    { return World::IssuedNumber(World::Kind::Forward, view.forwardId).value_or(0); });
	for (const auto &[entity, identity, auction] :
	     registry.view<const World::Identity, const World::Auction>().each())
		if (auction.venueId == watched || actors(auction.debtorId) || actors(auction.bidderId))
			snapshot.auctions.push_back({identity.id, auction});
	std::ranges::sort(
	    snapshot.auctions, {}, [](const AuctionView &view)
	    { return World::IssuedNumber(World::Kind::Auction, view.auctionId).value_or(0); });
	for (const auto &[entity, identity, loan] :
	     registry.view<const World::Identity, const World::Loan>().each())
	{
		const World::Warrant &warrant = registry.get<const World::Warrant>(
		    identities.Require(World::Kind::Warrant, loan.warrantId));
		if ((loan.lenderId.empty() && warrant.venueId == watched) || actors(loan.borrowerId) ||
		    actors(loan.lenderId))
			snapshot.loans.push_back({identity.id, loan, warrant});
	}
	std::ranges::sort(
	    snapshot.loans, {}, [](const LoanView &view)
	    { return World::IssuedNumber(World::Kind::Loan, view.loanId).value_or(0); });

	for (const auto &[entity, project, stock] :
	     registry.view<const World::Project, const World::Stock>().each())
	{
		if (RegionView *region =
		        Jettison::Core::FindSorted(snapshot.regions, project.regionId, &RegionView::regionId);
		    region && region->treasury.has_value())
			region->queue.push_back({project, stock.holdings});
	}
	for (RegionView &region : snapshot.regions)
		std::ranges::sort(
		    region.queue, {}, [](const ProjectView &view) { return view.project.queued; });

	for (const auto &[entity, identity, organisation] :
	     registry.view<const World::Identity, const World::Organisation>().each())
		if (!organisation.principalId.empty())
		{
			const auto score = scores.find(organisation.principalId);
			snapshot.names.push_back(
			    {identity.id, organisation.displayName,
			     score != scores.end() ? score->second : std::nullopt});
		}
	const auto nameShip = [&](const std::string &shipId)
	{
		if (const entt::entity ship = identities.Find(World::Kind::Ship, shipId); ship != entt::null)
			snapshot.names.push_back({shipId, registry.get<const World::Ship>(ship).displayName});
	};
	for (const FreightView &view : snapshot.freight)
		nameShip(view.freight.shipId);
	for (const BookingView &view : snapshot.bookings)
		nameShip(view.shipId);
	std::ranges::sort(snapshot.names, {}, &NameView::id);
	const auto repeated = std::ranges::unique(snapshot.names);
	snapshot.names.erase(repeated.begin(), repeated.end());
	return snapshot;
}


void TripQuotes::Add(
    Snapshot &snapshot, const Jettison::Sim::SimWorld &world, const World::Identities &identities,
    const Travel::Fleet &fleet, const Command::Actor &actor, const std::optional<Burn> &burn)
{
	const ShipView *pShip = nullptr;
	if (burn && !snapshot.companies.empty())
	{
		const std::vector<ShipView> &ships = snapshot.companies.front().ships;
		const auto named = burn->shipId.empty()
		                       ? ships.begin()
		                       : std::ranges::find(ships, burn->shipId, &ShipView::shipId);
		pShip = named != ships.end() ? &*named : nullptr;
	}
	if (pShip == nullptr)
	{
		m_key.reset();
		return;
	}
	const CompanyView &company = snapshot.companies.front();
	const ShipView &ship = *pShip;
	Key key{*burn,          ship.shipId,     ship.dockedAt, ship.journey && !ship.journey->Ended(),
	        ship.fuel,      company.credits, ship.cargo,    ship.insurance,
	        ship.passengers};

	// A step before the last quote's is another world's, one loaded.
	const std::uint64_t step = world.Clock().Step();
	const auto second = static_cast<std::uint64_t>(std::llround(1.0 / world.FixedStep()));
	if (m_key != key || step < m_quotedAt || step >= m_quotedAt + second)
	{
		m_trips = Travel::Trips(
		    world, identities, fleet, actor,
		    Travel::Travel{ship.shipId, {}, burn->thrustBps, burn->accelerationMilliG});
		m_key = std::move(key);
		m_quotedAt = step;
	}
	snapshot.trips = m_trips;
	snapshot.tripsOf = ship.shipId;
}


std::uint64_t Held(const CompanyView &company, std::string_view venueId, std::string_view itemId)
{
	const World::Holding *pHolding = World::Find(company.holdings, venueId, itemId);
	return pHolding == nullptr ? 0 : pHolding->available;
}


std::uint64_t Aboard(const ShipView &ship, std::string_view itemId)
{
	for (const World::Lot &lot : ship.cargo)
		if (lot.itemId == itemId)
			return lot.totes;
	return 0;
}
} // namespace Manifest::Query
