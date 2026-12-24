#include <manifest/world/Customs.h>

#include <entt/entity/registry.hpp>

#include <algorithm>
#include <functional>

#include <jettison/reflect/Reflect.h>

#include <manifest/world/Identities.h>

namespace Manifest::World
{
namespace
{
// Whether any polity whose law holds at the venue meets the condition, given its ID and entity.
template <typename Condition>
bool AnyLaw(
    const entt::registry &registry, const Identities &identities, const Content::VenueDefinition &venue,
    Condition condition)
{
	const auto meets = [&](const std::string &organisationId)
	{
		const entt::entity organisation = identities.Find(Kind::Organisation, organisationId);
		return organisation != entt::null &&
		       registry.get<const Organisation>(organisation).kind ==
		           Content::OrganisationKind::Polity &&
		       condition(organisationId, organisation);
	};

	// The operator the world has, not the scenario's: a public port's comes with its opening.
	const entt::entity broker = identities.Find(Kind::Broker, venue.venueId);
	if (broker != entt::null && meets(registry.get<const Broker>(broker).operatorId))
		return true;
	return std::ranges::any_of(
	    venue.regions,
	    [&](const Content::RegionSelection &selection)
	    {
		    const entt::entity region = identities.Find(Kind::Region, selection.regionId);
		    return region != entt::null && meets(registry.get<const Region>(region).governorId);
	    });
}
} // namespace


std::vector<std::string> LawsAt(
    const entt::registry &registry, const Identities &identities, const Content::VenueDefinition &venue)
{
	std::vector<std::string> laws;
	(void)AnyLaw(
	    registry, identities, venue,
	    [&laws](const std::string &organisationId, entt::entity)
	    {
		    laws.push_back(organisationId);
		    return false;
	    });
	std::ranges::sort(laws);
	const auto repeated = std::ranges::unique(laws);
	laws.erase(repeated.begin(), repeated.end());
	return laws;
}


bool Banned(
    const entt::registry &registry, const Identities &identities, const Content::VenueDefinition &venue,
    std::string_view itemId, std::uint64_t step)
{
	if (registry.view<const Bans>().empty())
		return false;
	return AnyLaw(
	    registry, identities, venue,
	    [&](const std::string &, entt::entity organisation)
	    {
		    const auto *pBans = registry.try_get<const Bans>(organisation);
		    return pBans != nullptr && std::ranges::any_of(
		                                   pBans->goods, [&](const Ban &ban)
		                                   { return ban.itemId == itemId && ban.from <= step; });
	    });
}


std::vector<std::string> BannedAt(
    const entt::registry &registry, const Identities &identities, const Content::VenueDefinition &venue,
    std::uint64_t step)
{
	std::vector<std::string> goods;
	if (registry.view<const Bans>().empty())
		return goods;
	(void)AnyLaw(
	    registry, identities, venue,
	    [&](const std::string &, entt::entity organisation)
	    {
		    if (const auto *pBans = registry.try_get<const Bans>(organisation))
			    for (const Ban &ban : pBans->goods)
				    if (ban.from <= step)
					    goods.push_back(ban.itemId);
		    return false;
	    });
	std::ranges::sort(goods);
	const auto repeated = std::ranges::unique(goods);
	goods.erase(repeated.begin(), repeated.end());
	return goods;
}


std::optional<std::string> Broken(const Bans &bans)
{
	if (bans.goods.empty() ||
	    std::ranges::adjacent_find(bans.goods, std::greater_equal{}, &Ban::itemId) != bans.goods.end())
		return "a polity's bans are none, out of order or listed twice";
	return std::nullopt;
}


void RegisterCustomsTypes()
{
	using namespace Jettison::Reflect;
	constexpr Attribute kSaved = Attribute::Saved;
	RegisterType<Ban>("Manifest.World.Ban")
	    .Field<&Ban::itemId>("itemId", kSaved)
	    .Field<&Ban::from>("from", kSaved);
	RegisterType<Bans>("Manifest.World.Bans").Field<&Bans::goods>("goods", kSaved);
}
} // namespace Manifest::World
