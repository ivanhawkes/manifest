#include "TestHelpers.h"
#include <yaml-cpp/yaml.h>

#include <string>

#include <jettison/core/Bytes.h>
#include <jettison/core/Version.h>
#include <jettison/vfs/FileSystem.h>


TEST_CASE("Manifest directory and pack expose identical content through the engine VFS")
{
	Jettison::Vfs::FileSystem directory;
	directory.AddMount({"mod:manifest", MANIFEST_MOD_DIRECTORY});
	Jettison::Vfs::FileSystem pack;
	pack.AddMount({"mod:manifest", MANIFEST_MOD_PACK});

	const auto files = directory.Enumerate("");
	REQUIRE(files == pack.Enumerate(""));

	// mod.yaml, one record per definition and scenario, the graphical client's scene, screens, words,
	// fonts, cameras and looks, the word filter, its cabins' clips and sounds, and the cooked models
	// with their library materials and textures.
	const auto definitions = directory.Enumerate("defs");
	const auto scenarios = directory.Enumerate("defs/scenarios");
	const auto scene = directory.Enumerate("scene");
	const auto screens = directory.Enumerate("ui");
	const auto words = directory.Enumerate("strings");
	const auto fonts = directory.Enumerate("fonts");
	const auto cameras = directory.Enumerate("cameras");
	const auto looks = directory.Enumerate("looks");
	const auto filters = directory.Enumerate("filters");
	const auto animations = directory.Enumerate("animations");
	const auto audio = directory.Enumerate("audio");
	const auto models = directory.Enumerate("models");
	const auto materials = directory.Enumerate("materials");
	const auto textures = directory.Enumerate("textures");
	REQUIRE_FALSE(definitions.empty());
	REQUIRE_FALSE(scenarios.empty());
	REQUIRE_FALSE(screens.empty());
	REQUIRE_FALSE(words.empty());
	REQUIRE_FALSE(scene.empty());
	REQUIRE_FALSE(cameras.empty());
	REQUIRE_FALSE(looks.empty());
	REQUIRE_FALSE(filters.empty());
	REQUIRE_FALSE(animations.empty());
	REQUIRE_FALSE(audio.empty());
	REQUIRE_FALSE(textures.empty());
	CHECK(pack.Exists("models/ships/hauler-a/hauler-a.meshlets"));
	CHECK(pack.Exists("materials/ships/hauler-a-hull.material.yaml"));
	// The client's Japanese font is fetched only where the client is built.
	CHECK(fonts.empty() == !MANIFEST_HAS_CLIENT);
	REQUIRE(
	    files.size() == 1 + definitions.size() + scene.size() + screens.size() + words.size() +
	                        fonts.size() + cameras.size() + looks.size() + filters.size() +
	                        animations.size() + audio.size() + models.size() + materials.size() +
	                        textures.size());
	for (const auto &path : files)
	{
		CAPTURE(path);
		REQUIRE(directory.Read(path).has_value());
		CHECK(directory.Read(path) == pack.Read(path));
	}
	const auto metadata = pack.Read("mod.yaml");
	REQUIRE(metadata.has_value());
	const YAML::Node mod = YAML::Load(std::string{Jettison::Core::AsText(*metadata)});
	CHECK(mod["version"].as<int>() == 1);
	CHECK(mod["name"].as<std::string>() == "Manifest");
	CHECK(mod["engine"].as<std::string>() == std::string(Jettison::Core::EngineVersion()));
	CHECK(pack.Exists("defs/game-modes/manifest.yaml"));
}
