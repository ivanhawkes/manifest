#include <manifest/travel/Customs.h>

#include <algorithm>
#include <bit>
#include <utility>

#include <jettison/math/Integer.h>
#include <jettison/math/Random.h>
#include <jettison/reflect/Reflect.h>

#include <manifest/types/Units.h>
#include <manifest/world/Customs.h>

namespace Manifest::Travel
{
namespace
{
using Command::Actor;
using Command::Result;
using Jettison::Sim::SimWorld;
using World::Kind;

// Keeps a search's draw apart from any other of the same step and ship, a raid's or a policy's.
constexpr std::uint64_t kSearchDraw = std::uint64_t{0xC5} << 56;


void Add(std::vector<World::Lot> &lots, const World::Lot &lot)
{
	const auto at = std::ranges::find(lots, lot.itemId, &World::Lot::itemId);
	if (at == lots.end())
		lots.push_back(lot);
	else
		at->totes += lot.totes;
}


std::vector<World::Lot> Together(const Contraband &contraband)
{
	std::vector<World::Lot> lots = contraband.cargo;
	for (const World::Lot &lot : contraband.freight)
		Add(lots, lot);
	return lots;
}


// The totes of the item the company still owes the tenders awarded to it at the venue: a government
// does not seize what it called for.
std::uint64_t Called(
    const entt::registry &registry, std::string_view companyId, std::string_view venueId,
    std::string_view itemId)
{
	std::uint64_t totes = 0;
	for (const auto [entity, tender] : registry.view<const World::Tender>().each())
		if (tender.state == World::TenderState::Awarded && tender.companyId == companyId &&
		    tender.venueId == venueId && tender.itemId == itemId)
			totes += tender.totes - tender.delivered;
	return totes;
}


// The risk of that contraband aboard the ship.
CustomsRisk RiskOf(
    const SimWorld &world, const Fleet &fleet, entt::entity ship, std::vector<World::Lot> lots)
{
	CustomsRisk risk{.contraband = std::move(lots)};
	if (risk.contraband.empty())
		return risk;
	const Content::ContentSet &content = fleet.Content();
	std::uint64_t totes = 0;
	std::int64_t worth = 0;
	for (const World::Lot &lot : risk.contraband)
	{
		totes += lot.totes;
		worth = Jettison::Math::SaturatingAdd(worth, fleet.Appraise(world, {}, lot.itemId, lot.totes));
	}
	const auto hull = content.dockHulls.find(
	    Content::RegistryName(world.Registry().get<const World::Ship>(ship).hullId));
	const double cubicMetres =
	    hull == content.dockHulls.end()
	        ? 0.0
	        : double{hull->second.length} * double{hull->second.beam} * double{hull->second.height};
	risk.searchBps = SearchBps(content.tuning.customs, cubicMetres, totes);
	risk.fine = std::min(
	    Core::kMaxCredits,
	    Jettison::Math::MulDiv(
	        worth, content.tuning.customs.fineBps, Core::kWholeBps, Jettison::Math::Round::Up)
	        .value_or(Core::kMaxCredits));
	return risk;
}


Result BanSet(
    SimWorld &world, const World::Identities &identities, const Content::ContentSet &content,
    const Actor &actor, const SetBan &set)
{
	entt::registry &registry = world.Registry();
	const entt::entity organisation = identities.Find(Kind::Organisation, set.organisationId);
	if (organisation == entt::null || Content::FindItem(content, set.itemId) == nullptr)
		return Result::UnknownTarget;
	const World::Organisation &polity = registry.get<const World::Organisation>(organisation);
	if (polity.kind != Content::OrganisationKind::Polity || polity.principalId.empty() ||
	    polity.principalId != actor.id)
		return Result::NotAuthorised;
	if (!Content::Bannable(content, set.itemId))
		return Result::NotBannable;
	const auto *pHeld = registry.try_get<const World::Bans>(organisation);
	World::Bans bans = pHeld != nullptr ? *pHeld : World::Bans{};
	const auto at = std::ranges::lower_bound(bans.goods, set.itemId, {}, &World::Ban::itemId);
	const bool held = at != bans.goods.end() && at->itemId == set.itemId;
	if (held == set.banned)
		return Result::Succeeded;
	if (set.banned)
		bans.goods.insert(at, {set.itemId, world.Clock().Step() + 1});
	else
		bans.goods.erase(at);
	if (bans.goods.empty())
		registry.remove<World::Bans>(organisation);
	else
		registry.emplace_or_replace<World::Bans>(organisation, std::move(bans));
	return Result::Succeeded;
}
} // namespace


Contraband ContrabandAboard(
    const entt::registry &registry, const World::Identities &identities,
    const Content::ContentSet &content, entt::entity ship, std::string_view venueId, std::uint64_t step)
{
	Contraband contraband;
	const Content::VenueDefinition *pVenue = Content::FindVenue(content, venueId);
	const std::vector<World::Lot> &cargo = registry.get<const World::Cargo>(ship).lots;
	const std::vector<World::Lot> freight =
	    World::FreightAboard(registry, registry.get<const World::Identity>(ship).id);
	if (pVenue == nullptr || (cargo.empty() && freight.empty()))
		return contraband;
	const std::string &companyId = registry.get<const World::Ship>(ship).companyId;
	const std::vector<std::string> laws = World::LawsAt(registry, identities, *pVenue);
	const std::vector<std::string> banned = World::BannedAt(registry, identities, *pVenue, step);
	const auto *pLicences =
	    registry.try_get<const World::Licences>(identities.Require(Kind::Company, companyId));
	const bool licensed =
	    laws.empty() ||
	    (pLicences != nullptr &&
	     std::ranges::any_of(
	         laws, [&](const std::string &polity)
	         { return std::ranges::find(pLicences->polities, polity) != pLicences->polities.end(); }));
	const auto unlawful = [&](const std::string &itemId)
	{
		const Core::ItemNode *pItem = Content::FindItem(content, itemId);
		return std::ranges::binary_search(banned, itemId) ||
		       (!licensed && pItem != nullptr && pItem->licensed);
	};
	for (const World::Lot &lot : cargo)
		if (unlawful(lot.itemId))
			if (const std::uint64_t called = Called(registry, companyId, venueId, lot.itemId);
			    lot.totes > called)
				Add(contraband.cargo, {lot.itemId, lot.totes - called});
	for (const World::Lot &lot : freight)
		if (unlawful(lot.itemId))
			Add(contraband.freight, lot);
	return contraband;
}


int SearchBps(const Content::CustomsTuning &tuning, double cubicMetres, std::uint64_t totes)
{
	if (totes == 0)
		return 0;

	// Doublings counted in whole numbers, which every build takes alike.
	const auto sizes = static_cast<std::uint64_t>(cubicMetres / tuning.hullCubicMetres);
	const int chance = tuning.hullBps * static_cast<int>(std::bit_width(sizes)) +
	                   tuning.contrabandBps * static_cast<int>(std::bit_width(totes));
	return std::min(tuning.mostBps, chance);
}


CustomsRisk RiskAt(
    const SimWorld &world, const World::Identities &identities, const Fleet &fleet, entt::entity ship,
    std::string_view venueId)
{
	const entt::registry &registry = world.Registry();
	const std::uint64_t step = world.Clock().Step();
	CustomsRisk risk = RiskOf(
	    world, fleet, ship,
	    Together(ContrabandAboard(registry, identities, fleet.Content(), ship, venueId, step)));
	if (const Content::VenueDefinition *pVenue = Content::FindVenue(fleet.Content(), venueId))
		risk.banned = World::BannedAt(registry, identities, *pVenue, step);
	return risk;
}


std::int64_t Search(
    SimWorld &world, const World::Identities &identities, const Fleet &fleet, entt::entity ship)
{
	entt::registry &registry = world.Registry();
	World::Journey &journey = registry.get<World::Journey>(ship);
	const Contraband contraband =
	    ContrabandAboard(registry, identities, fleet.Content(), ship, journey.venueId, journey.started);
	if (contraband.Empty())
		return 0;
	CustomsRisk risk = RiskOf(world, fleet, ship, Together(contraband));
	auto random =
	    Jettison::Math::Random::FromKeys(world.Clock().Step(), kSearchDraw | entt::to_integral(ship));
	if (random.Range(0, Core::kWholeBps - 1) >= risk.searchBps)
	{
		journey.customs = World::Customs{};
		return 0;
	}

	const std::string &shipId = registry.get<const World::Identity>(ship).id;
	const std::string &companyId = registry.get<const World::Ship>(ship).companyId;
	World::Cargo &cargo = registry.get<World::Cargo>(ship);
	for (const World::Lot &taken : contraband.cargo)
		std::ranges::find(cargo.lots, taken.itemId, &World::Lot::itemId)->totes -= taken.totes;
	std::erase_if(cargo.lots, [](const World::Lot &lot) { return lot.totes == 0; });
	if (auto *pJob = registry.try_get<World::Job>(ship))
		World::ReconcileLot(*pJob, cargo);
	for (const auto [entity, contract] : registry.view<World::Freight>().each())
		if (contract.state == World::TenderState::Awarded && contract.shipId == shipId &&
		    std::ranges::find(contraband.freight, contract.itemId, &World::Lot::itemId) !=
		        contraband.freight.end())
			contract.raided += contract.Aboard();
	for (const World::Lot &taken : risk.contraband)
	{
		world.Events().Emit(
		    World::Activity{
		        .what = "seized-by-customs",
		        .companyId = companyId,
		        .shipId = shipId,
		        .placeId = journey.venueId,
		        .itemId = taken.itemId,
		        .totes = taken.totes});
		world.Events().Emit(World::Consumed{taken.itemId, taken.totes});
	}
	journey.customs = World::Customs{true, std::move(risk.contraband), risk.fine};
	return risk.fine;
}


void RegisterCustomsTypes()
{
	using namespace Jettison::Reflect;
	RegisterType<SetBan>("Manifest.Travel.SetBan")
	    .Field<&SetBan::organisationId>("organisationId", Attribute::Saved)
	    .Field<&SetBan::itemId>("itemId", Attribute::Saved)
	    .Field<&SetBan::banned>("banned", Attribute::Saved);
}


void RegisterCustoms(
    Command::Requests &requests, World::Identities &identities, const Content::ContentSet &content)
{
	requests.Register<SetBan>(
	    std::string{kSetBan}, kVersion, Command::ActorKind::Principal,
	    [&identities, &content](SimWorld &target, const Actor &actor, const SetBan &set)
	    { return BanSet(target, identities, content, actor, set); });
}
} // namespace Manifest::Travel
