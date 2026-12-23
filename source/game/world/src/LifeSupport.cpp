#include <manifest/world/LifeSupport.h>

#include <algorithm>
#include <cstddef>
#include <map>
#include <string>

#include <manifest/effects/EffectCatalogue.h>
#include <manifest/effects/ShipStats.h>


namespace Manifest::World
{
namespace
{
// What the fitted systems alone add to the stat, over any hull's own; a system of no skill the game
// mode has adds nothing (Company::Upgrade and a load refuse it).
double Added(const Content::ContentSet &content, std::span<const Fitting> fitted, Core::EffectStat stat)
{
	std::map<std::string, int> tiers;
	for (const Fitting &fitting : fitted)
		if (const auto skill =
		        std::ranges::find(content.gameMode.skills, fitting.skillId, &Core::SkillNode::skillId);
		    skill != content.gameMode.skills.end())
			tiers[skill->targetEffectID] = fitting.tier;
	return Core::ShipStat(Core::EffectCatalogue::Default(), {}, tiers, stat);
}
} // namespace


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
} // namespace Manifest::World
