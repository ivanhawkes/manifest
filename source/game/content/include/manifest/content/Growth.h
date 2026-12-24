#pragma once

#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include <manifest/content/Content.h>
#include <manifest/space/StarSystem.h>

namespace Manifest::Content
{
// The lists of a content set that grow as its world generates star systems (L12).
struct Growth
{
	std::vector<Manifest::Space::StarSystem> systems;
	std::vector<Manifest::Space::GalaxySystem> galaxy;

	// The selected scenario's.
	std::vector<VenueDefinition> venues;
	std::vector<RegionDefinition> regions;
};

// The region on a generated planet, which is named for it: RegionFrontier1B on PlanetFrontier1B.
std::string RegionOn(std::string_view planetId);

// The base set's lists with the generated systems after its own, resolved, in the order they were
// generated whatever order they are given in, and for each Station body of theirs the port site it is
// (L90): a venue as the scenario's first port site is, over its planet's region, unbuilt, with no
// market; none in a scenario with no port site. A site among those opened, its colony's port built
// there, has its kind of world's rows (colony.worlds, L33) of the items the scenario trades as its
// market, each its region's, and that region, of the kind given for its ID, is in the scenario's after
// its own, so in its economy. Throws
// Jettison::Serialise::FormatError for a system that does not resolve or a site opened on a region of
// no kind in colony.worlds, and as SelectedScenario does.
Growth GrownBy(
    const ContentSet &base, std::vector<Manifest::Space::GeneratedSystem> generated,
    const std::vector<std::string> &opened, const std::map<std::string, WorldKind, std::less<>> &kinds);

// Puts the lists in the set in place of its own: every pointer, reference and view into them is then
// dangling.
void Grow(ContentSet &content, Growth growth) noexcept;
} // namespace Manifest::Content
