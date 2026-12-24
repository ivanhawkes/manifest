#include <manifest/content/Growth.h>

#include <algorithm>
#include <format>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <utility>

namespace Manifest::Content
{
namespace
{
constexpr std::string_view kPlanetPrefix = "Planet";
constexpr std::string_view kRegionPrefix = "Region";
} // namespace


std::string RegionOn(std::string_view planetId)
{
	if (planetId.starts_with(kPlanetPrefix))
		planetId.remove_prefix(kPlanetPrefix.size());
	return std::string{kRegionPrefix}.append(planetId);
}


namespace
{
// The colony's market at the site, its port built (L90): its kind of world's rows of the items the
// scenario trades, each the site's region's, which joins the scenario's.
void Open(
    const ContentSet &base, const ScenarioDefinition &scenario,
    const std::map<std::string, WorldKind, std::less<>> &kinds, VenueDefinition &site,
    std::vector<RegionDefinition> &regions)
{
	const auto kind = kinds.find(site.site);
	const ColonyWorld *pWorld =
	    kind == kinds.end() ? nullptr : FindWorld(base.tuning.colony, kind->second);
	if (pWorld == nullptr)
		throw Jettison::Serialise::FormatError{
		    std::format("'{}' has a market and is no kind of world a colony is on", site.site)};
	for (const MarketEntry &row : pWorld->market)
		if (std::ranges::find(scenario.items, row.itemId, &ItemSelection::itemId) !=
		    scenario.items.end())
			site.market.emplace_back(row).regionId = site.site;
	RegionDefinition &region = regions.emplace_back();
	region.regionId = site.site;
	region.planetId = site.planetId;
	region.kind = kind->second;
}
} // namespace


Growth GrownBy(
    const ContentSet &base, std::vector<Manifest::Space::GeneratedSystem> generated,
    const std::vector<std::string> &opened, const std::map<std::string, WorldKind, std::less<>> &kinds)
{
	const ScenarioDefinition &scenario = SelectedScenario(base);
	Growth growth{base.systems, base.galaxy.systems, scenario.venues, scenario.regions};
	const auto model = std::ranges::find_if(
	    scenario.venues, [](const VenueDefinition &venue) { return !venue.site.empty(); });

	// Named by their count, so by length and then by name is the order of it: 2 before 10.
	std::ranges::sort(
	    generated, {},
	    [](const Manifest::Space::GeneratedSystem &each)
	    {
		    return std::pair<std::size_t, std::string_view>{each.system.name.size(), each.system.name};
	    });
	for (Manifest::Space::GeneratedSystem &each : generated)
	{
		Manifest::Space::Resolve(each.system);
		for (const Manifest::Space::Body &body : each.system.bodies)
		{
			if (body.kind != Manifest::Space::BodyKind::Station || model == scenario.venues.end())
				continue;
			VenueDefinition &venue = growth.venues.emplace_back(*model);
			venue.venueId = body.name;
			venue.systemId = each.system.name;
			venue.planetId = body.parent;
			venue.site = RegionOn(body.parent);
			venue.regions = {{venue.site}};
			venue.market.clear();
			if (std::ranges::find(opened, venue.venueId) != opened.end())
				Open(base, scenario, kinds, venue, growth.regions);
		}
		growth.galaxy.push_back({each.system.name, each.position});
		growth.systems.push_back(std::move(each.system));
	}
	return growth;
}


void Grow(ContentSet &content, Growth growth) noexcept
{
	content.systems = std::move(growth.systems);
	content.galaxy.systems = std::move(growth.galaxy);
	ScenarioDefinition &scenario = content.scenarios.find(content.scenario)->second;
	scenario.venues = std::move(growth.venues);
	scenario.regions = std::move(growth.regions);
}
} // namespace Manifest::Content
