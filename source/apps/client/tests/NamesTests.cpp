#include <array>
#include <memory>
#include <set>
#include <string>
#include <string_view>

#include <doctest/doctest.h>

#include <jettison/sim/DefinitionRegistry.h>
#include <jettison/ui/StringTable.h>
#include <jettison/vfs/FileSystem.h>

#include <manifest/content/Content.h>

#include "Names.h"

using Jettison::Ui::StringTable;
using Manifest::Client::NameOf;
using Manifest::Client::SortKeyOf;

namespace
{
constexpr std::array<std::string_view, 4> kLanguages{"en", "fr", "de", "ja"};


void Mount(Jettison::Vfs::FileSystem &files)
{
	files.AddMount({"engine", MANIFEST_ENGINE_ASSETS});
	files.AddMount({"base", MANIFEST_MOD_DIRECTORY});
}


// Every ID of the content that a screen may show: the scenario's own places and people, its systems'
// bodies but for the stars, and every item, hull and pad class.
std::set<std::string> Shown(const Manifest::Content::ContentSet &content)
{
	std::set<std::string> ids;
	for (const auto &item : content.gameMode.items)
		ids.insert(item.itemId);
	for (const auto &hull : content.hulls)
		ids.insert(hull.hullId);
	for (const auto &[padClass, definition] : content.padClasses)
		ids.insert(padClass);
	for (const auto &system : content.systems)
	{
		ids.insert(system.name);
		for (const auto &body : system.bodies)
			if (body.kind != Manifest::Space::BodyKind::Star)
				ids.insert(body.name);
	}
	const Manifest::Content::ScenarioDefinition &scenario =
	    Manifest::Content::SelectedScenario(content);
	for (const auto &region : scenario.regions)
		ids.insert(region.regionId);
	for (const auto &venue : scenario.venues)
		ids.insert(venue.venueId);
	for (const auto &organisation : scenario.organisations)
		ids.insert(organisation.organisationId);
	return ids;
}
} // namespace


TEST_CASE("Everything the shipped scenarios hold that a screen shows has a name in each language")
{
	Jettison::Vfs::FileSystem files;
	Mount(files);
	for (const std::string_view scenario : {"trading", "governance", "stargates"})
	{
		CAPTURE(scenario);
		Jettison::Sim::DefinitionRegistry definitions{files};
		const std::set<std::string> ids = Shown(Manifest::Content::LoadScenario(definitions, scenario));
		REQUIRE(ids.size() > 200);
		for (const std::string_view language : kLanguages)
		{
			CAPTURE(language);
			const auto names = StringTable::Entries(files, language);
			for (const std::string &id : ids)
			{
				CAPTURE(id);
				const auto name = names.find("manifest.names." + id);
				CHECK((name != names.end() && !name->second.empty()));
			}
		}
	}
}


TEST_CASE("An ID is read by its language's name, a player's, a generated world's rule or in words")
{
	Jettison::Vfs::FileSystem files;
	Mount(files);
	StringTable strings;
	strings.Load(files, "en");
	CHECK(NameOf(strings, "RegionAriadneBifrost") == "Bifrost, Ariadne");
	CHECK(NameOf(strings, "FacilitySteelMill") == "Steel Mill");
	CHECK(NameOf(strings, "ItemSteel", "Given") == "Steel");
	CHECK(NameOf(strings, "Company2", "Bea Co") == "Bea Co");
	CHECK(NameOf(strings, "").empty());

	// A world generated, by its count and its planet's letter.
	CHECK(NameOf(strings, "SystemFrontier12") == "Frontier 12");
	CHECK(NameOf(strings, "PlanetFrontier1B") == "Frontier 1B");
	CHECK(NameOf(strings, "VenueFrontier1B") == "Frontier 1B Port");

	// What has no name of its own, a mod's, by its ID.
	CHECK(NameOf(strings, "ItemBrassGears") == "Brass Gears");
	CHECK(NameOf(strings, "ItemAICore2") == "AI Core 2");
	CHECK(NameOf(strings, "GateFrontierPost") == "Gate Frontier Post");
	CHECK(NameOf(strings, "Company12") == "Company 12");
	CHECK(NameOf(strings, "Item") == "Item");

	strings.Load(files, "de");
	CHECK(NameOf(strings, "ItemSteel") == "Stahl");
	CHECK(NameOf(strings, "GateFrontier3C") == "Tor von Grenzland 3C");
	CHECK(NameOf(strings, "ItemBrassGears") == "Brass Gears");
	strings.Load(files, "fr");
	CHECK(NameOf(strings, "VenueFrontier1B") == "Port de Frontière 1B");
	strings.Load(files, "ja");
	CHECK(NameOf(strings, "RegionFrontier1B") == "辺境1B");
	CHECK(strings.Problems() == 0);
}


TEST_CASE("Names sort by their letters, whatever their case and accents")
{
	CHECK(SortKeyOf("Électronique") == "electronique");
	CHECK(SortKeyOf("Öl") < SortKeyOf("Papier"));
	CHECK(SortKeyOf("Œuvres d’art") < SortKeyOf("Or"));
	CHECK(SortKeyOf("鉄鋼") == "鉄鋼");
}
