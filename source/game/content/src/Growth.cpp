#include <manifest/content/Growth.h>

#include <algorithm>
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


Growth GrownBy(const ContentSet &base, std::vector<Manifest::Space::GeneratedSystem> generated)
{
	const ScenarioDefinition &scenario = SelectedScenario(base);
	Growth growth{base.systems, base.galaxy.systems, scenario.venues};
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
	content.scenarios.find(content.scenario)->second.venues = std::move(growth.venues);
}
} // namespace Manifest::Content
