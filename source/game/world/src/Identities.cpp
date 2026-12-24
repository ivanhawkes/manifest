#include <manifest/world/Identities.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include <jettison/core/Assert.h>
#include <jettison/core/Text.h>
#include <jettison/reflect/Reflect.h>

#include <manifest/space/StarSystem.h>
#include <manifest/world/Customs.h>
#include <manifest/world/Passengers.h>

namespace Manifest::World
{
namespace
{
// The kinds an ID is issued for; other kinds are named by their owners.
constexpr std::array kIssuedKinds{
    Kind::Principal, Kind::Company,    Kind::Organisation, Kind::Ship,
    Kind::Order,     Kind::Tender,     Kind::Concession,   Kind::Extraction,
    Kind::Colony,    Kind::Expedition, Kind::Freight,      Kind::Warrant,
    Kind::Forward,   Kind::Auction,    Kind::Loan,         Kind::Party};


// An issued ID is its kind's registered name and a number. The names are read from the reflection once:
// finding one there walks the enum's registered values, and every resting order is issued an ID.
std::string_view IssuedPrefix(Kind kind)
{
	static const std::array<std::string_view, kIssuedKinds.size()> kPrefixes = []
	{
		std::array<std::string_view, kIssuedKinds.size()> prefixes;
		std::ranges::transform(
		    kIssuedKinds, prefixes.begin(),
		    [](Kind issued) { return Jettison::Reflect::EnumName(issued); });
		return prefixes;
	}();
	const auto at = std::ranges::find(kIssuedKinds, kind);
	return at == kIssuedKinds.end() ? std::string_view{}
	                                : kPrefixes[static_cast<std::size_t>(at - kIssuedKinds.begin())];
}


// The base's lists grown by the systems the registry holds and the ports built on their sites, each
// region's kind of world as its deposits say (L33).
Content::Growth GrownOver(const Content::ContentSet &base, const entt::registry &registry)
{
	std::vector<Space::GeneratedSystem> generated;
	for (const auto [holder, system] : registry.view<const Space::GeneratedSystem>().each())
		generated.push_back(system);
	std::vector<std::string> opened;
	for (const auto [market, construction, identity] :
	     registry.view<const Construction, const Identity>().each())
		if (construction.phase == PortPhase::Built)
			opened.push_back(identity.id);
	std::map<std::string, Content::WorldKind, std::less<>> kinds;
	for (const auto [region, deposits, identity] :
	     registry.view<const Deposits, const Identity>().each())
		kinds.emplace(identity.id, deposits.kind);
	return Content::GrownBy(base, std::move(generated), opened, kinds);
}
} // namespace


const Content::ContentSet &Identities::SetContent(const Content::ContentSet &base)
{
	m_pBase = &base;
	m_content = base;
	return m_content;
}


void Identities::Grow(const entt::registry &registry)
{
	JETTISON_VERIFY(m_pBase != nullptr);
	Content::Grow(m_content, GrownOver(*m_pBase, registry));
	++m_contentVersion;
}


bool Identities::Restorable(std::string_view regionId) const
{
	if (m_pBase == nullptr)
		return false;
	const std::vector<Content::RegionDefinition> &regions =
	    Content::SelectedScenario(m_content).regions;
	const auto region = std::ranges::find(regions, regionId, &Content::RegionDefinition::regionId);
	return region != regions.end() && region->kind == Content::WorldKind::Ruined;
}


std::size_t Identities::NameHash::operator()(Name name) const
{
	// The ID's hash, its kind mixed in by the 64-bit golden ratio so two kinds' alike IDs part.
	constexpr std::size_t kKindMix = 0x9E37'79B9'7F4A'7C15;
	return TextHash{}(name.second) ^ (static_cast<std::size_t>(name.first) * kKindMix);
}


entt::entity Identities::Create(entt::registry &registry, Kind kind, std::string id)
{
	if (id.empty() || m_index.contains(Name{kind, id}))
		return entt::null;
	const entt::entity created = registry.create();
	registry.emplace<Identity>(created, kind, id);
	m_index.emplace(std::pair{kind, std::move(id)}, created);
	return created;
}


std::uint64_t Identities::Filled(const Cargo &cargo) const
{
	// Broken bounds the lots, so the sum cannot wrap.
	std::uint64_t litres = 0;
	for (const Lot &lot : cargo.lots)
		litres += lot.totes * LitresPerTote(lot.itemId);
	for (const Opened &opened : cargo.opened)
		litres += LitresPerTote(opened.itemId);
	return litres;
}


std::uint64_t Identities::Laden(const entt::registry &registry, entt::entity ship) const
{
	return Filled(registry.get<const Cargo>(ship)) +
	       Filled({FreightAboard(registry, registry.get<const Identity>(ship).id), {}}) +
	       PassengersAboard(registry, ship) * kPassengerTotes * Core::kLitresPerTote;
}


std::uint64_t Identities::FreeLitres(const entt::registry &registry, entt::entity ship) const
{
	const std::uint64_t hold =
	    Hold(registry.get<const Ship>(ship), registry.try_get<const Systems>(ship)).value_or(0) *
	    Core::kLitresPerTote;
	return hold - std::min(hold, Laden(registry, ship));
}


std::uint64_t Identities::Room(
    const entt::registry &registry, entt::entity ship, std::string_view itemId) const
{
	return FreeLitres(registry, ship) / LitresPerTote(itemId);
}


void Identities::Destroy(entt::registry &registry, entt::entity entity)
{
	const Identity &identity = registry.get<const Identity>(entity);
	const auto found = m_index.find(Name{identity.kind, identity.id});
	JETTISON_VERIFY(found != m_index.end());
	m_index.erase(found);
	registry.destroy(entity);
}


entt::entity Identities::Find(Kind kind, std::string_view id) const
{
	const auto found = m_index.find(Name{kind, id});
	return found == m_index.end() ? entt::null : found->second;
}


entt::entity Identities::Require(Kind kind, std::string_view id) const
{
	const entt::entity entity = Find(kind, id);
	JETTISON_VERIFY(entity != entt::null);
	return entity;
}


entt::entity Identities::MustCreate(entt::registry &registry, Kind kind, std::string id)
{
	const entt::entity created = Create(registry, kind, std::move(id));
	JETTISON_VERIFY(created != entt::null);
	return created;
}


std::string Identities::MustIssue(Kind kind)
{
	std::optional<std::string> issued = Issue(kind);
	if (!issued)
		throw std::overflow_error{"an ID counter is exhausted"};
	return *std::move(issued);
}


std::optional<std::uint64_t> IssuedNumber(Kind kind, std::string_view id)
{
	const std::string_view prefix = IssuedPrefix(kind);
	JETTISON_VERIFY(!prefix.empty());
	if (!id.starts_with(prefix))
		return std::nullopt;
	return Jettison::Core::ParseNumber<std::uint64_t>(id.substr(prefix.size()));
}


std::optional<std::string> Identities::Issue(Kind kind)
{
	const std::string_view prefix = IssuedPrefix(kind);
	JETTISON_VERIFY(!prefix.empty());
	std::uint64_t &issued = m_counters.issued[kind];
	while (issued < std::numeric_limits<std::uint64_t>::max())
	{
		std::string id = std::format("{}{}", prefix, ++issued);
		if (!m_index.contains(Name{kind, id}))
			return id;
	}
	return std::nullopt;
}


void Identities::Save(Jettison::Serialise::BinaryWriter &writer) const
{
	writer.Write(m_counters);
}


std::any Identities::Prepare(
    Jettison::Serialise::BinaryReader &reader, const entt::registry &loaded,
    std::span<const entt::meta_any> /*queued*/, double /*simSeconds*/) const
{
	IdentityCounters counters;
	reader.Read(counters);
	std::map<std::pair<Kind, std::string>, entt::entity> index;
	for (const auto [entity, identity] : loaded.view<const Identity>().each())
	{
		if (identity.id.empty())
			reader.Fail("an entity's identity has no ID");
		if (!index.emplace(std::pair{identity.kind, identity.id}, entity).second)
			reader.Fail(std::format("two entities are named '{}'", identity.id));
	}
	for (const auto [entity, stock] : loaded.view<const Stock>().each())
		if (const std::optional<std::string> problem = Broken(stock))
			reader.Fail(*problem);

	for (const auto [entity, cargo] : loaded.view<const Cargo>().each())
		if (const std::optional<std::string> problem = Broken(cargo))
			reader.Fail(*problem);
	for (const auto [entity, systems] : loaded.view<const Systems>().each())
		if (const std::optional<std::string> problem = Broken(systems))
			reader.Fail(*problem);
	for (const auto [entity, region] : loaded.view<const Region>().each())
		if (const std::optional<std::string> problem = Broken(region))
			reader.Fail(*problem);
	for (const auto [entity, fare] : loaded.view<const GateFare>().each())
		if (const std::optional<std::string> problem = Broken(fare))
			reader.Fail(*problem);
	for (const auto [entity, damage] : loaded.view<const Damage>().each())
		if (const std::optional<std::string> problem = Broken(damage))
			reader.Fail(*problem);
	for (const auto [entity, production] : loaded.view<const Production>().each())
		if (const std::optional<std::string> problem = Broken(production))
			reader.Fail(*problem);
	for (const auto [entity, pantry] : loaded.view<const Pantry>().each())
		if (const std::optional<std::string> problem = Broken(pantry))
			reader.Fail(*problem);
	for (const auto [entity, sales] : loaded.view<const Sales>().each())
		if (const std::optional<std::string> problem = Broken(sales))
			reader.Fail(*problem);
	for (const auto [entity, fees] : loaded.view<const Fees>().each())
	{
		if (const std::optional<std::string> problem = Broken(fees))
			reader.Fail(*problem);
		if (!loaded.all_of<Pricing>(entity))
			reader.Fail("a venue's fees have no pricing level");
	}
	for (const auto [entity, arrears] : loaded.view<const Arrears>().each())
	{
		if (const std::optional<std::string> problem = Broken(arrears))
			reader.Fail(*problem);
		if (const auto *pShip = loaded.try_get<const Ship>(entity); !pShip || pShip->dockedAt.empty())
			reader.Fail("arrears are owed by no docked ship");
	}
	for (const auto [entity, booking] : loaded.view<const Booking>().each())
	{
		if (const std::optional<std::string> problem = Broken(booking))
			reader.Fail(*problem);
		if (const auto *pShip = loaded.try_get<const Ship>(entity);
		    !pShip || pShip->companyId != booking.companyId ||
		    !index.contains({Kind::Market, booking.venueId}))
			reader.Fail("a booking is no ship's of its company, or at a venue the world does not hold");
	}
	std::set<std::uint64_t> rides;
	for (const auto [entity, parties] : loaded.view<const Parties>().each())
	{
		if (const std::optional<std::string> problem = Broken(parties))
			reader.Fail(*problem);
		const auto *pIdentity = loaded.try_get<const Identity>(entity);
		const bool waiting = pIdentity != nullptr && pIdentity->kind == Kind::Market;
		if (!waiting && !loaded.all_of<Ship>(entity))
			reader.Fail("passengers are at no venue's market and aboard no ship");
		for (const Party &party : parties.parties)
		{
			const std::uint64_t number = IssuedNumber(Kind::Party, party.partyId).value_or(0);
			if (number == 0 || number > counters.issued[Kind::Party] || !rides.insert(number).second)
				reader.Fail(std::format("the party '{}' was never issued, or is twice", party.partyId));
			if (!index.contains({Kind::HouseholdAccount, party.regionId}) ||
			    !index.contains({Kind::Market, party.originId}) ||
			    !index.contains({Kind::Market, party.destinationId}) ||
			    (waiting && party.originId != pIdentity->id))
				reader.Fail(
				    std::format(
				        "the party '{}' is of a region or for a venue the world does not hold, or "
				        "waits "
				        "elsewhere than where it leaves",
				        party.partyId));
		}
	}
	for (const auto [entity, terms] : loaded.view<const Terms>().each())
	{
		if (const std::optional<std::string> problem = Broken(terms))
			reader.Fail(*problem);
		if (!loaded.all_of<Fees>(entity))
			reader.Fail("booking terms are set on no venue's market");
		for (const std::string &companyId : terms.denied)
			if (!index.contains({Kind::Company, companyId}))
				reader.Fail(
				    std::format("a venue denies '{}', a company the world does not hold", companyId));
	}
	const auto corporation = [&](const std::string &id)
	{
		const auto at = index.find({Kind::Organisation, id});
		const auto *pOrganisation =
		    at == index.end() ? nullptr : loaded.try_get<const Organisation>(at->second);
		return pOrganisation && pOrganisation->kind == Content::OrganisationKind::Corporation;
	};
	for (const auto [entity, construction] : loaded.view<const Construction>().each())
	{
		if (const std::optional<std::string> problem = Broken(construction))
			reader.Fail(*problem);
		if (!loaded.all_of<Fees>(entity) || !index.contains({Kind::Company, construction.companyId}) ||
		    !corporation(construction.operatorId) ||
		    loaded.all_of<Stock>(entity) != (construction.phase == PortPhase::Gathering))
			reader.Fail(
			    std::format(
			        "a port is built on no venue's market, by '{}', a company the world does not hold, "
			        "for no corporation, or holds goods other than while they are delivered",
			        construction.companyId));
	}
	for (const auto [entity, operation] : loaded.view<const Operation>().each())
	{
		if (const std::optional<std::string> problem = Broken(operation))
			reader.Fail(*problem);
		const bool known = std::ranges::all_of(
		    operation.bids, [&](const OperatingBid &bid)
		    { return index.contains({Kind::Company, bid.companyId}) && corporation(bid.operatorId); });
		if (!loaded.all_of<Fees>(entity) || loaded.all_of<Construction>(entity) || !known ||
		    (!operation.companyId.empty() && !index.contains({Kind::Company, operation.companyId})))
			reader.Fail(
			    std::format(
			        "a public port is on no venue's market or on a company's, or its operator '{}' or "
			        "a "
			        "bidder is a company the world does not hold or bids for no corporation",
			        operation.companyId));
	}
	std::uint64_t running = 0;
	for (const auto [entity, clock] : loaded.view<const RunningClock>().each())
	{
		const auto *pIdentity = loaded.try_get<const Identity>(entity);
		if (!pIdentity || pIdentity->kind != Kind::Clock || pIdentity->id != kRunningClockId)
			reader.Fail("a running clock is not the world's one");
		running = clock.milliseconds;
	}
	for (const auto [entity, deposits] : loaded.view<const Deposits>().each())
	{
		if (const std::optional<std::string> problem = Broken(deposits))
			reader.Fail(*problem);
		if (!loaded.all_of<Region>(entity))
			reader.Fail("deposits lie in no region");
	}
	std::set<std::string_view> conceded;
	for (const auto [entity, identity, concession] :
	     loaded.view<const Identity, const Concession>().each())
	{
		if (const std::optional<std::string> problem = Broken(concession))
			reader.Fail(*problem);
		const auto *pDeposits = loaded.try_get<const Deposits>(entity);
		if (identity.kind != Kind::Region || identity.id != concession.regionId || !pDeposits ||
		    !pDeposits->frontier || !index.contains({Kind::Company, concession.companyId}) ||
		    !conceded.insert(concession.id).second ||
		    concession.termMilliseconds - concession.remainingMilliseconds >
		        running - std::min(running, concession.grantedAt) ||
		    concession.grantedAt > running)
			reader.Fail(
			    std::format(
			        "concession '{}' is on no frontier region's entity or not its own, to a company "
			        "the "
			        "world does not hold, an ID given twice, or has run longer than the running clock",
			        concession.id));
	}
	for (const auto [entity, identity, extraction] :
	     loaded.view<const Identity, const Extraction>().each())
	{
		if (const std::optional<std::string> problem = Broken(extraction))
			reader.Fail(*problem);
		const auto region = index.find({Kind::Region, extraction.regionId});
		if (identity.kind != Kind::Extraction || region == index.end() ||
		    !loaded.all_of<Deposits>(region->second) ||
		    !index.contains({Kind::Company, extraction.companyId}) ||
		    loaded.all_of<Stock>(entity) != (extraction.phase == ExtractionPhase::Gathering))
			reader.Fail(
			    std::format(
			        "extraction '{}' is in a region with no deposits, of a company the world does not "
			        "hold, or holds equipment other than while it is delivered",
			        identity.id));
	}
	for (const auto [entity, identity, colony] : loaded.view<const Identity, const Colony>().each())
	{
		if (const std::optional<std::string> problem = Broken(colony))
			reader.Fail(*problem);
		const auto region = index.find({Kind::Region, colony.regionId});
		const auto *pDeposits =
		    region == index.end() ? nullptr : loaded.try_get<const Deposits>(region->second);
		if (identity.kind != Kind::Colony || !pDeposits || !pDeposits->frontier ||
		    !index.contains({Kind::Company, colony.companyId}) ||
		    loaded.all_of<Stock>(entity) != (colony.phase == ColonyPhase::Gathering))
			reader.Fail(
			    std::format(
			        "colony '{}' is on no frontier region, of a company the world does not hold, or "
			        "holds goods other than while they are delivered",
			        identity.id));
	}
	for (const auto [entity, identity, expedition] :
	     loaded.view<const Identity, const Expedition>().each())
	{
		if (const std::optional<std::string> problem = Broken(expedition))
			reader.Fail(*problem);
		// Goods held while delivered, then once cancelled what its sponsor has no store for, and a
		// government's open pair its crossing supplies (L88).
		const bool holds = expedition.phase == ExpeditionPhase::Preparing ||
		                   expedition.phase == ExpeditionPhase::Cancelled ||
		                   (expedition.phase == ExpeditionPhase::Open && !expedition.regionId.empty());
		if (identity.kind != Kind::Expedition ||
		    !(expedition.regionId.empty() ? index.contains({Kind::Company, expedition.companyId})
		                                  : index.contains({Kind::Region, expedition.regionId})) ||
		    (loaded.all_of<Stock>(entity) ? !holds : expedition.phase == ExpeditionPhase::Preparing))
			reader.Fail(
			    std::format(
			        "expedition '{}' is of a company or region the world does not hold, or holds goods "
			        "other than while it is delivered, cancelled or a government's open pair",
			        identity.id));
		if (!std::ranges::all_of(
		        expedition.banned,
		        [&](const std::string &id) { return index.contains({Kind::Company, id}); }) ||
		    !std::ranges::all_of(
		        expedition.returns,
		        [&](const PairReturn &right) { return index.contains({Kind::Ship, right.shipId}); }))
			reader.Fail(
			    std::format(
			        "expedition '{}' bans a company or holds a ship's return the world does not hold",
			        identity.id));
	}
	for (const auto [entity, puppet] : loaded.view<const Puppet>().each())
	{
		const auto *pOrganisation = loaded.try_get<const Organisation>(entity);
		if (!pOrganisation || pOrganisation->kind != Content::OrganisationKind::Polity ||
		    !index.contains({Kind::Company, puppet.companyId}))
			reader.Fail("a puppet government is no polity, or of a company the world does not hold");
	}
	for (const auto [entity, acquired] : loaded.view<const Acquired>().each())
		if (!loaded.all_of<Region>(entity) || !index.contains({Kind::Company, acquired.companyId}))
			reader.Fail(
			    "a region's acquisition is no region's, or of a company the world does not hold");
	for (const auto [entity, lobbied] : loaded.view<const Lobbied>().each())
		if (!loaded.all_of<Region>(entity) || !index.contains({Kind::Company, lobbied.companyId}) ||
		    lobbied.quotaBps <= Core::kWholeBps)
			reader.Fail(
			    "a lobby is on no region, of a company the world does not hold, or for no quota above "
			    "the normal rate");
	for (const auto [entity, debts] : loaded.view<const Debts>().each())
	{
		if (const std::optional<std::string> problem = Broken(debts))
			reader.Fail(*problem);
		if (!loaded.all_of<Company>(entity))
			reader.Fail("fines are owed by no company");
		for (const Debt &debt : debts.debts)
			if (!index.contains({debt.kind, debt.id}) ||
			    (!debt.organisationId.empty() &&
			     !index.contains({Kind::Organisation, debt.organisationId})))
				reader.Fail(
				    std::format(
				        "a fine is owed to '{}' of '{}', which the world does not hold", debt.id,
				        debt.organisationId));
	}
	for (const auto [entity, bans] : loaded.view<const Bans>().each())
	{
		if (const std::optional<std::string> problem = Broken(bans))
			reader.Fail(*problem);
		const auto *pOrganisation = loaded.try_get<const Organisation>(entity);
		if (pOrganisation == nullptr || pOrganisation->kind != Content::OrganisationKind::Polity)
			reader.Fail("goods are banned by no polity");
	}
	for (const auto [entity, social] : loaded.view<const SocialScore>().each())
	{
		if (const std::optional<std::string> problem = Broken(social, m_social))
			reader.Fail(*problem);
		if (!loaded.all_of<Company>(entity))
			reader.Fail("a social score is no company's");
	}
	for (const auto [entity, fines] : loaded.view<const Fines>().each())
	{
		if (const std::optional<std::string> problem = Broken(fines))
			reader.Fail(*problem);
		if (!loaded.all_of<Region>(entity))
			reader.Fail("fines are set by no region");
		for (const Pardon &pardon : fines.pardons)
			if (!index.contains({Kind::Company, pardon.companyId}))
				reader.Fail(
				    std::format(
				        "a fine was forgiven '{}', a company the world does not hold",
				        pardon.companyId));
	}
	for (const auto [entity, borrowing] : loaded.view<const Borrowing>().each())
	{
		if (const std::optional<std::string> problem = Broken(borrowing))
			reader.Fail(*problem);
		if (!loaded.all_of<Region>(entity))
			reader.Fail("credit is lent to no region");
		for (const CreditLine &line : borrowing.lines)
			if (!index.contains({Kind::Company, line.companyId}))
				reader.Fail(
				    std::format(
				        "a region borrows from '{}', a company the world does not hold",
				        line.companyId));
	}
	for (const auto [entity, policy] : loaded.view<const Policy>().each())
		if (const std::optional<std::string> problem = Broken(policy))
			reader.Fail(*problem);
	for (const auto [entity, route] : loaded.view<const StandingRoute>().each())
	{
		if (const std::optional<std::string> problem = Broken(route))
			reader.Fail(*problem);
		if (!loaded.all_of<Ship>(entity))
			reader.Fail("a standing route is no ship's");
	}
	for (const auto [entity, scouted] : loaded.view<const Scouted>().each())
	{
		if (const std::optional<std::string> problem = Broken(scouted))
			reader.Fail(*problem);
		if (!loaded.all_of<Company>(entity))
			reader.Fail("markets are scouted by no company");
	}
	for (const auto [entity, development] : loaded.view<const Development>().each())
	{
		if (const std::optional<std::string> problem = Broken(development))
			reader.Fail(*problem);
		if (!loaded.all_of<Region>(entity))
			reader.Fail("a development policy is no region's");
	}
	for (const auto [entity, job] : loaded.view<const Job>().each())
		if (const std::optional<std::string> problem = Broken(job))
			reader.Fail(*problem);
	for (const auto [entity, knowledge] : loaded.view<const Knowledge>().each())
		if (const std::optional<std::string> problem = Broken(knowledge))
			reader.Fail(*problem);
	for (const auto [entity, facilities] : loaded.view<const Facilities>().each())
		if (const std::optional<std::string> problem = Broken(facilities))
			reader.Fail(*problem);
	for (const auto [entity, grid] : loaded.view<const Grid>().each())
		if (const std::optional<std::string> problem = Broken(grid))
			reader.Fail(*problem);
	for (const auto [entity, compute] : loaded.view<const Compute>().each())
		if (const std::optional<std::string> problem = Broken(compute))
			reader.Fail(*problem);

	// A region works one project at a time, its queue's head (D-110).
	std::set<std::string, std::less<>> underWay;
	for (const auto [entity, project] : loaded.view<const Project>().each())
	{
		if (const std::optional<std::string> problem = Broken(project))
			reader.Fail(*problem);
		if ((project.phase == ProjectPhase::Tendering || project.phase == ProjectPhase::Working ||
		     project.phase == ProjectPhase::Paused) &&
		    !underWay.insert(project.regionId).second)
			reader.Fail(std::format("the region '{}' has two projects under way", project.regionId));
		const auto *pStock = loaded.try_get<const Stock>(entity);
		if (pStock == nullptr)
			reader.Fail(std::format("the project '{}' holds no stock", project.projectId));
		const auto region = index.find({Kind::Region, project.regionId});
		if (region == index.end() || !loaded.all_of<Knowledge, Facilities>(region->second))
			reader.Fail(
			    std::format(
			        "the project '{}' is of '{}', a region the world does not hold", project.projectId,
			        project.regionId));
	}

	// A contract's money: open, its account holds its budget; awarded, its winner's price less what it
	// was paid, and its bond account the bond; closed, it has neither.
	const auto escrowed = [&](const std::string &id, const auto &contract, std::string_view kind)
	{
		const auto holds = [&](Kind account, std::optional<std::int64_t> balance)
		{
			const auto found = index.find({account, id});
			if (!balance)
				return found == index.end();
			const auto *pAccount =
			    found == index.end() ? nullptr : loaded.try_get<const Account>(found->second);
			return pAccount != nullptr && pAccount->balance == *balance;
		};
		std::optional<std::int64_t> reserved;
		std::optional<std::int64_t> bond;
		if (contract.state == TenderState::Open)
			reserved = contract.budget;
		else if (contract.state == TenderState::Awarded)
		{
			reserved = contract.price - Owed(contract);
			bond = contract.bond;
		}
		if (!holds(Kind::TenderAccount, reserved))
			reader.Fail(
			    std::format(
			        "the {} '{}' reserves other than its budget while open, or its price less what it "
			        "paid once awarded",
			        kind, id));
		if (!holds(Kind::BondAccount, bond))
			reader.Fail(std::format("the {} '{}' holds other than its bond", kind, id));
	};
	for (const auto [entity, identity, tender] : loaded.view<const Identity, const Tender>().each())
	{
		if (const std::optional<std::string> problem = Broken(tender))
			reader.Fail(*problem);
		if (!index.contains({Kind::Region, tender.regionId}) ||
		    (!tender.projectId.empty() &&
		     !index.contains({Kind::Project, ProjectId(tender.regionId, tender.projectId)}) &&
		     !index.contains({Kind::Expedition, tender.projectId})))
			reader.Fail(
			    std::format(
			        "the tender '{}' is of a region, project or expedition the world does not hold",
			        identity.id));
		escrowed(identity.id, tender, "tender");
		if (tender.state == TenderState::Awarded && !index.contains({Kind::Company, tender.companyId}))
			reader.Fail(std::format("the tender '{}' is awarded to no company", identity.id));
	}
	for (const auto [entity, identity, freight] : loaded.view<const Identity, const Freight>().each())
	{
		if (const std::optional<std::string> problem = Broken(freight))
			reader.Fail(*problem);
		const auto ship = index.find({Kind::Ship, freight.shipId});
		if (!index.contains({Kind::Company, freight.companyId}) ||
		    !index.contains({Kind::Market, freight.originId}) ||
		    !index.contains({Kind::Market, freight.destinationId}) ||
		    (freight.carrierId.empty() ? !freight.shipId.empty()
		                               : !index.contains({Kind::Company, freight.carrierId})) ||
		    (!freight.shipId.empty() &&
		     (ship == index.end()
		          ? freight.state == TenderState::Awarded
		          : loaded.get<const Ship>(ship->second).companyId != freight.carrierId)))
			reader.Fail(
			    std::format(
			        "the freight '{}' is of a company, venue, carrier or ship the world does not hold",
			        identity.id));
		escrowed(identity.id, freight, "freight");
	}
	for (const auto [entity, identity, warrant] : loaded.view<const Identity, const Warrant>().each())
	{
		if (const std::optional<std::string> problem = Broken(warrant))
			reader.Fail(*problem);
		if (identity.kind != Kind::Warrant || !index.contains({Kind::Company, warrant.holderId}) ||
		    !index.contains({Kind::Market, warrant.venueId}))
			reader.Fail(
			    std::format(
			        "the warehouse receipt '{}' is held by a company, or at a venue, the world does "
			        "not "
			        "hold",
			        identity.id));
	}
	const auto pledged = [&](const std::string &loanId, const std::string &warrantId)
	{
		const auto loan = index.find({Kind::Loan, loanId});
		const auto warrant = index.find({Kind::Warrant, warrantId});
		const auto *pLoan = loan == index.end() ? nullptr : loaded.try_get<const Loan>(loan->second);
		const auto *pWarrant =
		    warrant == index.end() ? nullptr : loaded.try_get<const Warrant>(warrant->second);
		return pLoan != nullptr && pWarrant != nullptr && pLoan->warrantId == warrantId &&
		       pWarrant->loanId == loanId && pWarrant->holderId == pLoan->borrowerId &&
		       pWarrant->price == 0;
	};
	for (const auto [entity, identity, warrant] : loaded.view<const Identity, const Warrant>().each())
		if (!warrant.loanId.empty() && !pledged(warrant.loanId, identity.id))
			reader.Fail(
			    std::format(
			        "the warehouse receipt '{}' is not pledged as its loan has it", identity.id));
	for (const auto [entity, identity, loan] : loaded.view<const Identity, const Loan>().each())
	{
		if (const std::optional<std::string> problem = Broken(loan))
			reader.Fail(*problem);
		if (identity.kind != Kind::Loan || !index.contains({Kind::Company, loan.borrowerId}) ||
		    (!loan.lenderId.empty() && !index.contains({Kind::Company, loan.lenderId})) ||
		    !pledged(identity.id, loan.warrantId))
			reader.Fail(
			    std::format(
			        "the loan '{}' is between companies the world does not hold, or against no receipt "
			        "its borrower pledged",
			        identity.id));
	}
	for (const auto [entity, identity, forward] : loaded.view<const Identity, const Forward>().each())
	{
		if (const std::optional<std::string> problem = Broken(forward))
			reader.Fail(*problem);
		const auto party = [&](const std::string &companyId)
		{ return companyId.empty() || index.contains({Kind::Company, companyId}); };
		if (identity.kind != Kind::Forward || !party(forward.sellerId) || !party(forward.buyerId) ||
		    !index.contains({Kind::Market, forward.venueId}))
			reader.Fail(
			    std::format(
			        "the forward contract '{}' is between companies, or at a venue, the world does not "
			        "hold",
			        identity.id));
		const auto bond = index.find({Kind::BondAccount, identity.id});
		const auto *pBond = bond == index.end() ? nullptr : loaded.try_get<const Account>(bond->second);
		const bool accepted = !forward.sellerId.empty() && !forward.buyerId.empty();
		if (pBond == nullptr || pBond->balance != forward.margin * (accepted ? 2 : 1))
			reader.Fail(
			    std::format("the forward contract '{}' holds other than its margins", identity.id));
	}
	for (const auto [entity, identity, auction] : loaded.view<const Identity, const Auction>().each())
	{
		if (const std::optional<std::string> problem = Broken(auction))
			reader.Fail(*problem);
		if (identity.kind != Kind::Auction || !index.contains({Kind::Company, auction.debtorId}) ||
		    (!auction.bidderId.empty() && !index.contains({Kind::Company, auction.bidderId})) ||
		    !index.contains({Kind::Market, auction.venueId}))
			reader.Fail(
			    std::format(
			        "the auction '{}' names a company, or is at a venue, the world does not hold",
			        identity.id));
		const auto bond = index.find({Kind::BondAccount, identity.id});
		const auto *pBond = bond == index.end() ? nullptr : loaded.try_get<const Account>(bond->second);
		if (pBond == nullptr || pBond->balance != auction.bid)
			reader.Fail(std::format("the auction '{}' holds other than its leading bid", identity.id));
	}
	for (const auto [entity, identity, account] : loaded.view<const Identity, const Account>().each())
		if ((identity.kind == Kind::TenderAccount || identity.kind == Kind::BondAccount) &&
		    !index.contains({Kind::Tender, identity.id}) &&
		    !index.contains({Kind::Freight, identity.id}) &&
		    (identity.kind == Kind::TenderAccount || (!index.contains({Kind::Forward, identity.id}) &&
		                                              !index.contains({Kind::Auction, identity.id}))))
			reader.Fail(
			    std::format(
			        "'{}' reserves money for no tender, freight, forward contract or auction",
			        identity.id));
	for (const auto [entity, bid] : loaded.view<const Bid>().each())
	{
		if (const std::optional<std::string> problem = Broken(bid))
			reader.Fail(*problem);
		const auto tender = index.find({Kind::Tender, bid.tenderId});
		const auto *pTender =
		    tender == index.end() ? nullptr : loaded.try_get<const Tender>(tender->second);
		const auto freight = index.find({Kind::Freight, bid.tenderId});
		const auto *pFreight =
		    freight == index.end() ? nullptr : loaded.try_get<const Freight>(freight->second);
		const bool unbiddable = pTender != nullptr
		                            ? pTender->state != TenderState::Open || bid.total > pTender->budget
		                            : pFreight == nullptr || pFreight->state != TenderState::Open ||
		                                  bid.total > pFreight->budget;
		if (unbiddable || !index.contains({Kind::Company, bid.companyId}) ||
		    !index.contains({Kind::Bid, BidId(bid.tenderId, bid.companyId)}))
			reader.Fail(
			    std::format(
			        "a bid of '{}' on '{}' is of no company, no open tender or freight or past its "
			        "budget",
			        bid.companyId, bid.tenderId));
	}
	for (const auto [entity, paid] : loaded.view<const Paid>().each())
	{
		if (const std::optional<std::string> problem = Broken(paid))
			reader.Fail(*problem);
		if (!loaded.all_of<Company>(entity))
			reader.Fail("last prices are paid by no company");
	}
	for (const auto [entity, reports] : loaded.view<const Reports>().each())
	{
		if (const std::optional<std::string> problem = Broken(reports))
			reader.Fail(*problem);
		for (const std::vector<Report> *pEach : {&reports.reports, &reports.older})
			for (const Report &report : *pEach)
				if (!index.contains({Kind::Market, report.venueId}))
					reader.Fail(
					    std::format(
					        "a market report is of '{}', a venue the world does not hold",
					        report.venueId));
	}

	for (const auto [entity, bought] : loaded.view<const BoughtReports>().each())
	{
		if (const std::optional<std::string> problem = Broken(bought))
			reader.Fail(*problem);
		if (!loaded.all_of<Company>(entity))
			reader.Fail("bought reports are held by no company");
		for (const Report &report : bought.reports)
			if (!index.contains({Kind::Market, report.venueId}))
				reader.Fail(
				    std::format(
				        "a bought report is of '{}', a venue the world does not hold", report.venueId));
	}

	// Every reserved tote backs the sell orders of its owner there, and the reverse.
	std::map<std::tuple<Kind, std::string, std::string, std::string>, std::uint64_t> reserved;
	for (const auto [entity, order] : loaded.view<const Order>().each())
	{
		if (const std::optional<std::string> problem = Broken(order))
			reader.Fail(*problem);
		const Kind account = AccountOf(order.ownerKind);
		if (!index.contains({order.ownerKind, order.ownerId}) ||
		    !index.contains({account, order.ownerId}) ||
		    !index.contains({Kind::VenueAccount, order.venueId}))
			reader.Fail(
			    std::format(
			        "order {} names an owner or venue the world does not hold", order.sequence));
		if (order.side == Side::Sell)
			reserved[{order.ownerKind, order.ownerId, order.venueId, order.itemId}] += order.remaining;
	}
	for (const auto [entity, identity, stock] : loaded.view<const Identity, const Stock>().each())
		for (const Holding &holding : stock.holdings)
		{
			const auto backed =
			    reserved.find({identity.kind, identity.id, holding.venueId, holding.itemId});
			const std::uint64_t ordered = backed == reserved.end() ? 0 : backed->second;
			if (holding.reserved != ordered)
				reader.Fail(
				    std::format(
				        "'{}' reserves {} totes of '{}' at '{}' for sell orders of {}", identity.id,
				        holding.reserved, holding.itemId, holding.venueId, ordered));
			if (backed != reserved.end())
				reserved.erase(backed);
		}
	if (!reserved.empty())
		reader.Fail("a sell order's totes are reserved in no holding of its owner");
	if (m_holds)
		for (const auto [entity, ship, cargo] : loaded.view<const Ship, const Cargo>().each())
		{
			const std::uint64_t litres = Filled(cargo);
			const std::optional<std::uint64_t> hold = m_holds(ship, loaded.try_get<Systems>(entity));
			if (!hold)
				reader.Fail(
				    std::format(
				        "a ship of hull '{}' has systems it cannot carry, or no hold", ship.hullId));
			else if (litres > *hold * Core::kLitresPerTote)
				reader.Fail(
				    std::format(
				        "a ship of hull '{}' carries {} litres, more than its hold", ship.hullId,
				        litres));
		}
	for (const auto [entity, ship, lifeSupport] : loaded.view<const Ship, const LifeSupport>().each())
	{
		if (const std::optional<std::string> problem = Broken(lifeSupport))
			reader.Fail(*problem);
		if (!lifeSupport.connectedTo.empty() &&
		    !index.contains({Kind::Broker, lifeSupport.connectedTo}))
			reader.Fail(
			    std::format(
			        "a ship is connected to '{}', a venue the world does not hold",
			        lifeSupport.connectedTo));
	}
	for (const auto [entity, licences] : loaded.view<const Licences>().each())
		for (const std::string &polity : licences.polities)
		{
			const Organisation *pOrganisation = nullptr;
			for (const auto [held, identity, organisation] :
			     loaded.view<const Identity, const Organisation>().each())
				if (identity.kind == Kind::Organisation && identity.id == polity)
					pOrganisation = &organisation;
			if (!pOrganisation || pOrganisation->kind != Content::OrganisationKind::Polity ||
			    std::ranges::count(licences.polities, polity) != 1)
				reader.Fail(
				    std::format("a company holds a licence of '{}', no polity, or twice", polity));
		}
	for (const auto [entity, claims] : loaded.view<const Claims>().each())
		for (const std::string &grant : claims.grants)
			if (std::ranges::count(claims.grants, grant) != 1)
				reader.Fail(std::format("a company claims '{}' twice", grant));
	for (const auto [entity, insurance] : loaded.view<const Insurance>().each())
		if (const std::optional<std::string> problem = Broken(insurance))
			reader.Fail(*problem);
	for (const auto [entity, journey] : loaded.view<const Journey>().each())
		if (const std::optional<std::string> problem = Broken(journey))
			reader.Fail(*problem);
	for (const auto [entity, ship, fuel] : loaded.view<const Ship, const Fuel>().each())
	{
		if (const std::optional<std::string> problem = Broken(fuel))
			reader.Fail(*problem);
		if (!m_fuelTanks)
			continue;
		const std::optional<Fuel> tanks = m_fuelTanks(ship, loaded.try_get<Systems>(entity));
		if (!tanks || fuel.reactionMass > tanks->reactionMass || fuel.pellets > tanks->pellets)
			reader.Fail(
			    std::format(
			        "a ship of hull '{}' holds {} kg of reaction mass and {} kg of pellets, more than "
			        "its "
			        "tanks",
			        ship.hullId, fuel.reactionMass, fuel.pellets));
	}
	return Loaded{
	    std::move(counters), Index{index.begin(), index.end()},
	    m_pBase ? GrownOver(*m_pBase, loaded) : Content::Growth{}};
}


void Identities::Commit(std::any &prepared) noexcept
{
	auto &loaded = *std::any_cast<Loaded>(&prepared);
	m_counters = std::move(loaded.counters);
	m_index = std::move(loaded.index);
	if (!m_pBase)
		return;
	Content::Grow(m_content, std::move(loaded.growth));
	++m_contentVersion;
}
} // namespace Manifest::World
