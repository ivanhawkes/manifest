#include "TestHelpers.h"

#include <filesystem>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <doctest/doctest.h>
#include <glm/geometric.hpp>

#include <jettison/test/Scratch.h>
#include <jettison/vfs/FileSystem.h>

#include <manifest/client/ShipCameras.h>

using Manifest::Client::FindView;
using Manifest::Client::NextView;
using Manifest::Client::ReadShipCameras;
using Manifest::Client::ShipCameras;


TEST_CASE("The package's cameras read, the landing, side and orbit views in the view button's turn")
{
	Jettison::Vfs::FileSystem files;
	files.AddMount({"base", MANIFEST_MOD_DIRECTORY});
	const ShipCameras cameras = ReadShipCameras(files, "hull-skiff");
	std::vector<std::string> turn{"follow"};
	do
		turn.push_back(NextView(cameras, turn.back()));
	while (turn.back() != "follow" && turn.size() < 10);
	CHECK(turn == std::vector<std::string>{"follow", "cockpit", "landing", "side", "orbit", "follow"});

	// Every ship's landing view looks straight down, its nose's way at the top, from over the deck it
	// rests on.
	const std::vector<std::pair<const char *, double>> hulls{
	    {"hull-lone-trader-starter", 1.8 / 9.8},
	    {"hull-trader-long-haul", 14.0 / 56.0},
	    {"hull-freighter-medium", 25.0 / 120.0},
	    {"hull-pulse-carrier", 56.0 / 280.0}};
	for (const auto &[pHull, height] : hulls)
	{
		CAPTURE(pHull);
		const ShipCameras own = ReadShipCameras(files, pHull);
		const auto *pLanding = FindView(own, "landing");
		REQUIRE(pLanding != nullptr);
		// A hair ahead of straight down, which is what puts the nose at the top.
		const glm::dvec3 way = glm::normalize(pLanding->focus - pLanding->eye);
		CHECK(way.y < -0.9999);
		CHECK(way.x == 0.0);
		CHECK(way.z < -1.0e-6);
		CHECK(pLanding->eye.y > -height / 2.0);
	}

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
	(void)scratch.Put("cameras/hull-own.yaml", "version: 1\nseat: [0, 2, 0]\nseatPitch: -4\n");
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
	CHECK(ReadShipCameras(files, "hull-skiff").seatPitch == 0.0);
	CHECK(ReadShipCameras(files, "hull-own").seatPitch == -4.0);
	for (const char *pHull : {"hull-twice", "hull-taken", "hull-inside", "hull-misspelt"})
	{
		CAPTURE(pHull);
		CHECK_THROWS_AS((void)ReadShipCameras(files, pHull), std::runtime_error);
	}
	CHECK_THROWS_AS((void)ReadShipCameras(Jettison::Vfs::FileSystem{}, "hull-own"), std::runtime_error);
}
