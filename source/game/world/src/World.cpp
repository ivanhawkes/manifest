#include <manifest/world/World.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <functional>
#include <limits>
#include <memory>
#include <numeric>
#include <stdexcept>
#include <tuple>
#include <utility>
#include <vector>

#include <jettison/core/Assert.h>

#include <manifest/world/Customs.h>
#include <manifest/world/Haulage.h>
#include <manifest/world/Passengers.h>

namespace Manifest::World
{
namespace
{
entt::entity CreateOrRefuse(
    Jettison::Sim::SimWorld &world, Identities &identities, Kind kind, const std::string &id)
{
	const entt::entity created = identities.Create(world.Registry(), kind, id);
	if (created == entt::null)
		throw std::invalid_argument{std::format("the world already holds '{}'", id)};
	return created;
}


void CreateAccount(
    Jettison::Sim::SimWorld &world, Identities &identities, Kind kind, const std::string &ownerId,
    std::int64_t balance)
{
	world.Registry().emplace<Account>(CreateOrRefuse(world, identities, kind, ownerId), balance);
}


// What a region's people start with on the ground, as the brokers start with their stock: the
// haulage.pantryHours of each need, of the first of its goods the scenario trades, in whole totes, of
// the first venue serving them. None where no one lives or no venue serves.
std::vector<Hauled> FirstStore(
    const Content::ContentSet &content, const Content::RegionDefinition &region)
{
	constexpr double kPerThousand = 1'000.0;
	constexpr double kHoursPerDay = 24.0;
	const Content::ScenarioDefinition &scenario = Content::SelectedScenario(content);
	const auto venue = std::ranges::find_if(
	    scenario.venues,
	    [&](const Content::VenueDefinition &each)
	    {
		    return std::ranges::find(
		               each.regions, region.regionId, &Content::RegionSelection::regionId) !=
		           each.regions.end();
	    });
	std::vector<Hauled> store;
	if (venue == scenario.venues.end())
		return store;
	for (const Content::NeedDefinition &need : content.tuning.needs)
	{
		const auto item = std::ranges::find_if(
		    need.items,
		    [&](const Content::ItemSelection &each)
		    {
			    return std::ranges::find(
			               scenario.items, each.itemId, &Content::ItemSelection::itemId) !=
			           scenario.items.end();
		    });
		if (item == need.items.end())
			continue;
		const double units = need.perThousandPerDay * region.population / kPerThousand *
		                     content.tuning.haulage.pantryHours / kHoursPerDay;
		if (const auto totes = static_cast<std::uint64_t>(
		        std::ceil(units / Content::UnitsPerTote(*Content::FindItem(content, item->itemId))));
		    totes > 0)
			HauledAt(store, venue->venueId, item->itemId).ground += totes;
	}
	return store;
}
} // namespace


Identities &RegisterWorld(Jettison::Sim::SimWorld &world)
{
	world.RegisterComponent<Identity>();
	world.RegisterComponent<Principal>();
	world.RegisterComponent<Company>();
	world.RegisterComponent<Organisation>();
	world.RegisterComponent<Region>();
	world.RegisterComponent<Account>();
	world.RegisterComponent<Ship>();
	world.RegisterComponent<Journey>();
	world.RegisterComponent<Licences>();
	world.RegisterComponent<Claims>();
	world.RegisterComponent<Debts>();
	world.RegisterComponent<Fines>();
	world.RegisterComponent<Stock>();
	world.RegisterComponent<Cargo>();
	world.RegisterComponent<LifeSupport>();
	world.RegisterComponent<Fuel>();
	world.RegisterComponent<Refuel>();
	world.RegisterComponent<Insurance>();
	world.RegisterComponent<Systems>();
	world.RegisterComponent<Broker>();
	world.RegisterComponent<Order>();
	world.RegisterComponent<Production>();
	world.RegisterComponent<Pantry>();
	world.RegisterComponent<Sales>();
	world.RegisterComponent<Reports>();
	world.RegisterComponent<BoughtReports>();
	world.RegisterComponent<Fees>();
	world.RegisterComponent<Arrears>();
	world.RegisterComponent<Policy>();
	world.RegisterComponent<Development>();
	world.RegisterComponent<Job>();
	world.RegisterComponent<Pricing>();
	world.RegisterComponent<Paid>();
	world.RegisterComponent<Knowledge>();
	world.RegisterComponent<Facilities>();
	world.RegisterComponent<Grid>();
	world.RegisterComponent<Compute>();
	world.RegisterComponent<Project>();
	world.RegisterComponent<Tender>();
	world.RegisterComponent<Bid>();
	world.RegisterComponent<GateFare>();
	world.RegisterComponent<HelmLease>();
	world.RegisterComponent<Damage>();
	world.RegisterComponent<Booking>();
	world.RegisterComponent<Terms>();
	world.RegisterComponent<Construction>();
	world.RegisterComponent<RunningClock>();
	world.RegisterComponent<Deposits>();
	world.RegisterComponent<Concession>();
	world.RegisterComponent<Extraction>();
	world.RegisterComponent<Colony>();
	world.RegisterComponent<Puppet>();
	world.RegisterComponent<Acquired>();
	world.RegisterComponent<Lobbied>();
	world.RegisterComponent<Expedition>();
	world.RegisterComponent<Operation>();
	world.RegisterComponent<Freight>();
	world.RegisterComponent<Warrant>();
	world.RegisterComponent<Forward>();
	world.RegisterComponent<Auction>();
	world.RegisterComponent<Loan>();
	world.RegisterComponent<Borrowing>();
	world.RegisterComponent<SocialScore>();
	world.RegisterComponent<Bans>();
	world.RegisterComponent<StandingRoute>();
	world.RegisterComponent<Scouted>();
	world.RegisterComponent<Parties>();
	world.RegisterComponent<Haulage>();
	auto identities = std::make_unique<Identities>();
	Identities &added = *identities;
	world.AddService("Manifest.Identities", std::move(identities));
	return added;
}


entt::entity CreateRegion(
    Jettison::Sim::SimWorld &world, Identities &identities, const Content::ContentSet &content,
    const Content::RegionDefinition &region)
{
	entt::registry &registry = world.Registry();
	const entt::entity created = CreateOrRefuse(world, identities, Kind::Region, region.regionId);
	registry
	    .emplace<Region>(
	        created, region.planetId, region.civilisationId, region.governorId, region.population,
	        region.health, region.happiness, content.tuning.economy.wageTax.initialBps)
	    .corruption = region.corruption.value_or(content.tuning.procurement.corruption);
	Knowledge &knowledge = registry.emplace<Knowledge>(created);
	for (const Content::SkillRank &skill : region.skills)
		knowledge.skills.push_back({skill.skillId, skill.rank});
	std::ranges::sort(knowledge.skills, {}, &SkillRank::skillId);
	Facilities &facilities = registry.emplace<Facilities>(created);
	for (const Content::FacilityDefinition &facility : region.facilities)
		// The content set holds every facility to having a kind.
		facilities.facilities.push_back(
		    {facility.facilityId, facility.kind.value(), facility.operational});
	std::ranges::sort(facilities.facilities, {}, &Facility::facilityId);
	if (region.frontier || !region.deposits.empty())
	{
		// The content set holds the term above 0 and within a century.
		constexpr double kMillisecondsPerHour = 3'600'000.0;
		Deposits &deposits = registry.emplace<Deposits>(
		    created, region.frontier,
		    region.frontier ? static_cast<std::uint64_t>(std::llround(
		                          content.tuning.concessions.termHours * kMillisecondsPerHour))
		                    : 0);
		for (const Content::ItemTotes &reserve : region.deposits)
			deposits.reserves.push_back({reserve.itemId, reserve.totes});
		std::ranges::sort(deposits.reserves, {}, &Lot::itemId);
		deposits.kind = region.kind;
	}
	CreateAccount(world, identities, Kind::PublicAccount, region.regionId, region.publicFunds);
	CreateAccount(world, identities, Kind::HouseholdAccount, region.regionId, region.householdFunds);
	const entt::entity household = CreateOrRefuse(world, identities, Kind::Household, region.regionId);
	registry.emplace<Stock>(household);
	Pantry &pantry = registry.emplace<Pantry>(household);
	// Each class starts with its full savings for optional goods, so the first dear tote need not wait.
	const Content::HappinessTuning &happiness = content.tuning.happiness;
	for (const Content::PopulationClass &people : content.tuning.classes)
	{
		const double funds = people.wealth * static_cast<double>(region.householdFunds);
		pantry.classes.push_back(
		    {.funds = funds,
		     .saved = std::min(funds, happiness.saveDays * happiness.spendPerDay * funds)});
	}
	pantry.store = FirstStore(content, region);
	const entt::entity employer = CreateOrRefuse(world, identities, Kind::Employer, region.regionId);
	registry.emplace<Stock>(employer);
	registry.emplace<Production>(employer);
	CreateAccount(world, identities, Kind::EmployerAccount, region.regionId, region.employerFunds);

	// Queued in the scenario's order, the first its head (D-110).
	std::uint64_t queued = 0;
	for (const Content::ProjectSelection &project : region.projects)
	{
		const entt::entity entity = CreateOrRefuse(
		    world, identities, Kind::Project, ProjectId(region.regionId, project.projectId));
		registry.emplace<Project>(
		    entity, region.regionId, project.projectId,
		    queued == 0 ? ProjectPhase::Tendering : ProjectPhase::Queued, 0, queued);
		registry.emplace<Stock>(entity);
		++queued;
	}
	return created;
}


void CreateVenue(
    Jettison::Sim::SimWorld &world, Identities &identities, const Content::ContentSet &content,
    const Content::VenueDefinition &venue)
{
	entt::registry &registry = world.Registry();
	const entt::entity broker = CreateOrRefuse(world, identities, Kind::Broker, venue.venueId);
	registry.emplace<Broker>(broker, venue.operatorId);
	Stock &stock = registry.emplace<Stock>(broker);
	for (const Content::MarketEntry &entry : venue.market)
		if (entry.stock > 0 && !Banned(registry, identities, venue, entry.itemId, 0))
			stock.holdings.push_back({venue.venueId, entry.itemId, entry.stock, 0});
	std::ranges::sort(stock.holdings, {}, &Holding::itemId);
	// A port site's broker has nothing to make a market in (L05).
	CreateAccount(
	    world, identities, Kind::BrokerAccount, venue.venueId,
	    venue.site.empty() ? Content::SelectedScenario(content).brokerTreasury.value_or(
	                             content.tuning.brokers.treasury)
	                       : 0);
	CreateAccount(world, identities, Kind::VenueAccount, venue.venueId, 0);
	const entt::entity market = CreateOrRefuse(world, identities, Kind::Market, venue.venueId);
	registry.emplace<Sales>(market);
	Fees &fees = registry.emplace<Fees>(
	    market, std::vector<ClassFees>{}, content.tuning.charges.berthFeePerOccupantHour,
	    content.tuning.charges.arrearsRateBps, content.tuning.stations.operatorShareBps,
	    content.tuning.stations.operatorShareBps, content.tuning.haulage.handlingBps,
	    content.tuning.haulage.haulBps);
	registry.emplace<Haulage>(market);
	for (const Content::ClassChargesTuning &charged : content.tuning.charges.padClasses)
		fees.classes.push_back({charged.padClass, charged.dockingFee, charged.berthFeePerHour});
	std::ranges::sort(fees.classes, {}, &ClassFees::padClass);
	registry.emplace<Pricing>(market, kDefaultLevelBps);
	if (venue.upgrades.empty())
		return;
	Systems &systems = registry.emplace<Systems>(market);
	for (const Content::SkillRank &upgrade : venue.upgrades)
		systems.fitted.push_back({upgrade.skillId, upgrade.rank});
	std::ranges::sort(systems.fitted, {}, &Fitting::skillId);
}


void CreateInitialState(
    Jettison::Sim::SimWorld &world, Identities &identities, const Content::ContentSet &content)
{
	const Content::ScenarioDefinition &scenario = Content::SelectedScenario(content);
	entt::registry &registry = world.Registry();
	for (const Content::OrganisationDefinition &organisation : scenario.organisations)
	{
		const entt::entity created =
		    CreateOrRefuse(world, identities, Kind::Organisation, organisation.organisationId);

		// The content set holds every organisation to having a kind.
		registry.emplace<Organisation>(
		    created, organisation.kind.value(), organisation.displayName, "");
		if (organisation.bans.empty())
			continue;
		Bans &bans = registry.emplace<Bans>(created);
		for (const Content::ItemSelection &ban : organisation.bans)
			bans.goods.push_back({ban.itemId, 0});
		std::ranges::sort(bans.goods, {}, &Ban::itemId);
	}
	for (const Content::RegionDefinition &region : scenario.regions)
		(void)CreateRegion(world, identities, content, region);
	for (const Content::VenueDefinition &venue : scenario.venues)
		CreateVenue(world, identities, content, venue);
	if (scenario.raids)
		CreateAccount(
		    world, identities, Kind::InsurerAccount, std::string{kInsurerId},
		    content.tuning.insurance.reserve);
}


std::optional<std::string_view> DirectorOf(
    const entt::registry &registry, const Identities &identities, const Region &region)
{
	if (region.governorId.empty())
		return std::nullopt;
	const entt::entity governor = identities.Find(Kind::Organisation, region.governorId);
	if (governor == entt::null)
		return std::nullopt;
	return registry.get<const Organisation>(governor).principalId;
}


bool Owns(
    const entt::registry &registry, const Identities &identities, std::string_view principalId,
    entt::entity ship)
{
	const entt::entity company =
	    identities.Require(Kind::Company, registry.get<const Ship>(ship).companyId);
	return registry.get<const Company>(company).principalId == principalId;
}


bool SettingOut(const entt::registry &registry, entt::entity ship)
{
	const auto *pJourney = registry.try_get<const Journey>(ship);
	return pJourney && pJourney->leg == Leg::Departing;
}


std::size_t GovernedBy(
    const entt::registry &registry, const Identities &identities, std::string_view principalId)
{
	std::size_t governed = 0;
	for (const auto [entity, region] : registry.view<const Region>().each())
		if (DirectorOf(registry, identities, region) == principalId &&
		    !registry.all_of<Puppet>(identities.Find(Kind::Organisation, region.governorId)))
			++governed;
	return governed;
}


std::optional<std::int64_t> RegionPrice(
    const entt::registry &registry, const Identities &identities, entt::entity region,
    std::size_t governed)
{
	constexpr double kFullHappiness = 100.0;
	const std::optional<Content::RegionPriceTuning> &tuning = identities.RegionPrice();
	const Region &state = registry.get<const Region>(region);
	const std::optional<std::string_view> director = DirectorOf(registry, identities, state);
	if (!tuning || !director || !director->empty() ||
	    registry.all_of<Puppet>(identities.Find(Kind::Organisation, state.governorId)))
		return std::nullopt;
	// Its best ranks alone, as many as the skills every region develops, so that learning an industry's
	// (L31f) never makes it cheaper.
	constexpr std::size_t kPricedSkills = 6;
	std::vector<int> ranks;
	for (const SkillRank &skill : registry.get<const Knowledge>(region).skills)
		ranks.push_back(skill.rank);
	std::ranges::sort(ranks, std::greater{});
	ranks.resize(std::min(ranks.size(), kPricedSkills));
	double rank = 1.0;
	if (!ranks.empty())
		rank = std::accumulate(ranks.begin(), ranks.end(), 0.0) / static_cast<double>(ranks.size());
	const double unhappy = 1.0 - std::clamp(state.happiness, 0.0, kFullHappiness) / kFullHappiness;
	const double price = tuning->creditsPerPersonRank * state.population * rank *
	                     (1.0 - tuning->mostUnhappyDiscount * unhappy) *
	                     std::pow(tuning->portfolioGrowth, static_cast<double>(governed));
	// Half the ledger's most, so the conversion back cannot overflow.
	constexpr double kMost = static_cast<double>(std::numeric_limits<std::int64_t>::max()) / 2.0;
	return std::llround(std::min(price, kMost));
}


std::int64_t DebtCounted(
    const entt::registry &registry, entt::entity region, std::string_view companyId, std::int64_t price)
{
	if (const auto *pBorrowing = registry.try_get<const Borrowing>(region))
		for (const CreditLine &line : pBorrowing->lines)
			if (line.companyId == companyId && line.defaulted)
				return std::min(line.owed, price);
	return 0;
}


const CreditLine *Claimant(
    const entt::registry &registry, const Identities &identities, entt::entity region, double perPerson)
{
	const auto *pBorrowing = registry.try_get<const Borrowing>(region);
	const Region &state = registry.get<const Region>(region);
	const std::int64_t owed = pBorrowing ? Owed(*pBorrowing) : 0;
	if (owed == 0 || static_cast<double>(owed) < perPerson * state.population)
		return nullptr;
	const CreditLine &largest = *std::ranges::min_element(
	    pBorrowing->lines, {},
	    [](const CreditLine &line) { return std::tuple{-line.owed, line.since, line.companyId}; });
	const std::string &principalId =
	    registry.get<const Company>(identities.Require(Kind::Company, largest.companyId)).principalId;
	return DirectorOf(registry, identities, state) == principalId ? nullptr : &largest;
}


CorruptionBand CorruptionBandOf(const Identities &identities, double corruption)
{
	const std::optional<Content::CorruptionBandTuning> &bands = identities.CorruptionBands();
	if (!bands || corruption < bands->cleanBelow)
		return CorruptionBand::Clean;
	if (corruption < bands->lowBelow)
		return CorruptionBand::Low;
	if (corruption < bands->moderateBelow)
		return CorruptionBand::Moderate;
	return corruption < bands->highBelow ? CorruptionBand::High : CorruptionBand::Rampant;
}

Terms TermsOf(
    const entt::registry &registry, const Identities &identities, std::string_view venueId,
    int defaultPriorityBps)
{
	const entt::entity market = identities.Find(Kind::Market, std::string{venueId});
	if (const auto *pTerms = market == entt::null ? nullptr : registry.try_get<const Terms>(market))
		return *pTerms;
	return Terms{0, defaultPriorityBps, {}};
}


bool Admits(
    const entt::registry &registry, const Identities &identities, const Content::ContentSet &content,
    std::string_view venueId, entt::entity ship)
{
	const auto *pBooking = registry.try_get<const Booking>(ship);
	return (pBooking && pBooking->Open() && pBooking->venueId == venueId) ||
	       AdmitsCompany(
	           registry, identities, content, venueId, registry.get<const Ship>(ship).companyId);
}


bool AdmitsCompany(
    const entt::registry &registry, const Identities &identities, const Content::ContentSet &content,
    std::string_view venueId, std::string_view companyId)
{
	const Content::VenueDefinition *pVenue = Content::FindVenue(content, venueId);
	if (pVenue == nullptr)
		return false;
	if (pVenue->isPublic)
		return true;

	// A port site no company has built has no operator, and admits no one (L05).
	if (registry.get<const Broker>(identities.Require(Kind::Broker, std::string{venueId}))
	        .operatorId.empty())
		return false;
	const entt::entity market = identities.Find(Kind::Market, std::string{venueId});
	const auto *pTerms = market == entt::null ? nullptr : registry.try_get<const Terms>(market);
	return !pTerms || !std::ranges::binary_search(pTerms->denied, companyId);
}


bool Equip(
    Jettison::Sim::SimWorld &world, entt::entity expedition,
    const std::vector<Content::ItemTotes> &inputs)
{
	entt::registry &registry = world.Registry();
	Expedition &record = registry.get<Expedition>(expedition);
	const auto *pStock = registry.try_get<const Stock>(expedition);
	if (record.phase != ExpeditionPhase::Preparing || !pStock ||
	    !std::ranges::all_of(
	        inputs,
	        [&](const Content::ItemTotes &input)
	        {
		        const Holding *pHeld = Find(pStock->holdings, record.venueId, input.itemId);
		        return pHeld && pHeld->available >= input.totes;
	        }))
		return false;
	registry.remove<Stock>(expedition);
	record.phase = ExpeditionPhase::Building;
	record.begun = world.Clock().Step();
	world.Events().Emit(
	    Activity{
	        .what = "expedition-building", .companyId = record.companyId, .placeId = record.venueId});
	return true;
}


void Close(
    Jettison::Sim::SimWorld &world, const Identities &identities, entt::entity ship,
    BookingOutcome outcome)
{
	entt::registry &registry = world.Registry();
	Booking &booking = registry.get<Booking>(ship);
	JETTISON_VERIFY(booking.Open() && outcome != BookingOutcome::None);
	std::int64_t back = booking.Held();
	if (outcome == BookingOutcome::Breached)
	{
		Account &venue = registry.get<Account>(identities.Require(Kind::VenueAccount, booking.venueId));
		const std::int64_t refund = std::min(booking.taken, venue.balance);
		venue.balance -= refund;
		booking.taken -= refund;
		back += refund;
	}
	Account &account =
	    registry.get<Account>(identities.Require(Kind::CompanyAccount, booking.companyId));
	back = std::min(back, Core::kMaxCredits - account.balance);
	account.balance += back;
	booking.state = BookingState::Closed;
	booking.outcome = outcome;
	std::string_view what;
	switch (outcome)
	{
		case BookingOutcome::Served: what = "booking-served"; break;
		case BookingOutcome::Cancelled: what = "booking-cancelled"; break;
		case BookingOutcome::Missed: what = "booking-missed"; break;
		case BookingOutcome::Refused: what = "booking-refused"; break;
		case BookingOutcome::TimedOut: what = "booking-timed-out"; break;
		case BookingOutcome::Breached: what = "booking-breached"; break;
		case BookingOutcome::None: break;
	}
	world.Events().Emit(
	    Activity{
	        .what = what,
	        .companyId = booking.companyId,
	        .shipId = registry.get<const Identity>(ship).id,
	        .placeId = booking.venueId,
	        .credits = back});
}
} // namespace Manifest::World
