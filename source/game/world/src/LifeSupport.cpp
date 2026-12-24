#include <manifest/world/LifeSupport.h>

#include <algorithm>
#include <cstddef>
#include <map>
#include <numeric>
#include <string>

#include <manifest/effects/EffectCatalogue.h>
#include <manifest/effects/ShipStats.h>
#include <manifest/world/Passengers.h>


namespace Manifest::World
{
double Added(const Content::ContentSet &content, std::span<const Fitting> fitted, Core::EffectStat stat)
{
	std::map<std::string, int> tiers;
	for (const Fitting &fitting : fitted)
		if (const Core::SkillNode *pSkill = Content::FindSkill(content, fitting.skillId))
			tiers[pSkill->targetEffectID] = fitting.tier;
	return Core::ShipStat(Core::EffectCatalogue::Default(), {}, tiers, stat);
}


std::vector<double> OxygenTanks(
    const Content::ContentSet &content, const Content::ShipClassSpec &hull,
    std::span<const Fitting> fitted)
{
	std::vector<double> tanks = hull.oxygenTanks.value_or(std::vector<double>{});
	const double days = Added(content, fitted, Core::EffectStat::LifeSupportDays);
	if (tanks.empty() || days <= 0.0)
		return tanks;

	// Never fewer than the hull's own, which a bank past the most TanksOf sizes would otherwise leave.
	Content::OxygenTankDefinition tank;
	tank.oxygen = tanks.front();
	const std::vector<double> longer = Content::TanksOf(
	    hull.occupants.value_or(0), {hull.oxygenBank->tankId, hull.oxygenBank->endurance + days}, tank,
	    content.tuning.lifeSupport.oxygenKilogramsPerOccupantDay);
	return longer.size() > tanks.size() ? longer : tanks;
}


double DrawShare(const Content::ContentSet &content, std::span<const Fitting> fitted)
{
	const std::vector<double> &shares = content.tuning.lifeSupport.recyclerShares;
	const auto tier = static_cast<std::size_t>(
	    std::max(Added(content, fitted, Core::EffectStat::AlgaeRecycler), 0.0));
	return tier == 0 || shares.empty() ? 1.0 : 1.0 - shares[std::min(tier, shares.size()) - 1];
}


Air AirOf(
    const Content::ContentSet &content, const Content::ShipClassSpec &hull,
    std::span<const Fitting> fitted, const LifeSupport &lifeSupport, std::uint32_t passengers)
{
	const double daily =
	    (hull.occupants.value_or(0) + static_cast<double>(passengers)) * DrawShare(content, fitted);
	Air air;
	if (!(daily > 0.0))
		return air;
	const auto held = [](const std::vector<double> &reserve)
	{ return std::accumulate(reserve.begin(), reserve.end(), 0.0); };
	if (!lifeSupport.tanks.empty())
		air.oxygenDays = held(lifeSupport.tanks) /
		                 (daily * content.tuning.lifeSupport.oxygenKilogramsPerOccupantDay);
	if (!lifeSupport.cartridges.empty())
		air.scrubbingDays = held(lifeSupport.cartridges) / daily;
	return air;
}


Air AirOf(const entt::registry &registry, const Content::ContentSet &content, entt::entity ship)
{
	const Content::ShipClassSpec *pHull =
	    Content::FindHull(content, registry.get<const Ship>(ship).hullId);
	const auto *pLifeSupport = registry.try_get<const LifeSupport>(ship);
	const auto *pSystems = registry.try_get<const Systems>(ship);
	if (!pHull || !pLifeSupport)
		return {};
	return AirOf(
	    content, *pHull,
	    pSystems ? std::span<const Fitting>{pSystems->fitted} : std::span<const Fitting>{},
	    *pLifeSupport, PassengersAboard(registry, ship));
}


int PeopleAboard(const entt::registry &registry, const Content::ShipClassSpec &hull, entt::entity ship)
{
	return hull.occupants.value_or(0) + static_cast<int>(PassengersAboard(registry, ship));
}
} // namespace Manifest::World
