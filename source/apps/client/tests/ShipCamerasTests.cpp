#include "TestHelpers.h"

#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include <jettison/test/Scratch.h>
#include <jettison/vfs/FileSystem.h>

#include <manifest/client/ShipCameras.h>

using Manifest::Client::FindView;
using Manifest::Client::NextView;
using Manifest::Client::ReadShipCameras;
using Manifest::Client::ShipCameras;


TEST_CASE("The package's cameras read, the side and orbit views in the view button's turn")
{
	Jettison::Vfs::FileSystem files;
	files.AddMount({"base", MANIFEST_MOD_DIRECTORY});
	const ShipCameras cameras = ReadShipCameras(files, "hull-skiff");
	std::vector<std::string> turn{"follow"};
	do
		turn.push_back(NextView(cameras, turn.back()));
	while (turn.back() != "follow" && turn.size() < 10);
	CHECK(turn == std::vector<std::string>{"follow", "cockpit", "side", "orbit", "follow"});

	// One out of the turn is reached by its name alone, and turns back to follow.
	REQUIRE(FindView(cameras, "far") != nullptr);
	CHECK(FindView(cameras, "far")->panDegrees > 0.0);
	CHECK(NextView(cameras, "far") == "follow");
	CHECK(FindView(cameras, "follow") == nullptr);
}


TEST_CASE("A hull's own cameras replace the default's, and a file with a bad view is refused")
{
	const Jettison::Test::Scratch scratch{"ship-cameras"};
	Jettison::Vfs::FileSystem files;
	(void)scratch.Put("cameras/default.yaml", "version: 1\nseat: [0, 1, 0]\n");
	(void)scratch.Put("cameras/hull-own.yaml", "version: 1\nseat: [0, 2, 0]\n");
	(void)scratch.Put(
	    "cameras/hull-twice.yaml",
	    "version: 1\nviews: [{name: side, eye: [1, 0, 0]}, {name: side, eye: [2, 0, 0]}]\n");
	(void)scratch.Put(
	    "cameras/hull-taken.yaml", "version: 1\nviews: [{name: cockpit, eye: [1, 0, 0]}]\n");
	(void)scratch.Put("cameras/hull-inside.yaml", "version: 1\nviews: [{name: side}]\n");
	(void)scratch.Put("cameras/hull-misspelt.yaml", "version: 1\nsaet: [0, 1, 0]\n");
	files.AddMount({"base", scratch.Path("")});
	CHECK(ReadShipCameras(files, "hull-skiff").seat.y == 1.0);
	CHECK(ReadShipCameras(files, "hull-own").seat.y == 2.0);
	for (const char *pHull : {"hull-twice", "hull-taken", "hull-inside", "hull-misspelt"})
	{
		CAPTURE(pHull);
		CHECK_THROWS_AS((void)ReadShipCameras(files, pHull), std::runtime_error);
	}
	CHECK_THROWS_AS((void)ReadShipCameras(Jettison::Vfs::FileSystem{}, "hull-own"), std::runtime_error);
}
