#include <manifest/client/HelmReadout.h>
#include <manifest/client/RightScreen.h>

#include <doctest/doctest.h>

using Manifest::Client::HelmReadout;
using Manifest::Client::ReadRightScreen;
using Manifest::Client::RightReadings;
using Manifest::Client::ScreenFigure;

TEST_CASE("The right screen shows the way to the station, then to the berth, then the clamp's limits")
{
	HelmReadout helm;
	helm.flown = true;
	helm.station = true;
	helm.stationDistance = 1240.0;
	helm.stationBearing = -12;
	helm.stationElevation = 5;
	helm.throttle = 40;
	helm.reactionMass = 3'987;
	helm.pellets = 21;
	helm.oxygenDays = 28.4;
	const RightReadings far = ReadRightScreen(helm, {});
	CHECK(far.stage == "flight");
	CHECK_FALSE(far.berth);
	CHECK(far.kilometres);
	CHECK(far.distance == ScreenFigure{1.2, 1});
	CHECK(far.aside == 12);
	CHECK(far.left);
	CHECK(far.rise == 5);
	CHECK_FALSE(far.down);
	CHECK(far.throttle == 40);
	CHECK(far.reactionMass == 3'980);
	CHECK(far.pellets == 21);
	CHECK(far.airDays == ScreenFigure{28.0, 0});
	CHECK(far.warning.empty());

	// Nothing is drawn again for what cannot be read, the thrust and the limits of no berth among it.
	helm.reactionMass = 3'981;
	helm.stationDistance = 1236.0;
	helm.thrustUp = 50;
	helm.across.value = 9.0;
	CHECK(ReadRightScreen(helm, far) == far);

	// The berth held takes the station's place, by its own way.
	helm.berth = true;
	helm.distance = 240.0;
	helm.bearing = 30;
	helm.elevation = -79;
	const RightReadings held = ReadRightScreen(helm, far);
	CHECK(held.stage == "flight");
	CHECK(held.berth);
	CHECK_FALSE(held.kilometres);
	CHECK(held.distance == ScreenFigure{240.0, 0});
	CHECK(held.aside == 30);
	CHECK_FALSE(held.left);
	CHECK(held.down);
	helm.elevation = -80;
	CHECK(ReadRightScreen(helm, held).steep);
	CHECK(ReadRightScreen(helm, held).aside == 0);

	// Near it, the limits, till the ship is a little further off than they came at; the bearing, which
	// swings about under a ship over its berth, draws nothing again then.
	helm.distance = 49.0;
	helm.across = {3.21, 2.0, false};
	helm.nose = {4.0, 15.0, true};
	const RightReadings landing = ReadRightScreen(helm, held);
	CHECK(landing.stage == "landing");
	CHECK(landing.across.value == ScreenFigure{3.2, 1});
	CHECK_FALSE(landing.across.met);
	CHECK(landing.nose.met);
	CHECK(landing.nose.limit == 15.0);
	helm.bearing = 170;
	CHECK(ReadRightScreen(helm, landing) == landing);
	helm.distance = 55.0;
	CHECK(ReadRightScreen(helm, landing).stage == "landing");
	CHECK(ReadRightScreen(helm, held).stage == "flight");
	helm.distance = 61.0;
	CHECK(ReadRightScreen(helm, landing).stage == "flight");

	// Clamped, its stores.
	helm.distance = 0.0;
	helm.flown = false;
	const RightReadings docked = ReadRightScreen(helm, landing);
	CHECK(docked.stage == "docked");
	CHECK(docked.reactionMass == 3'980);
}


TEST_CASE("The right screen gives one line at a time, the most pressing first, and marks a low store")
{
	HelmReadout helm;
	helm.flown = true;
	helm.assist = false;
	helm.massLow = true;
	CHECK(ReadRightScreen(helm, {}).warning == "assist");
	CHECK(ReadRightScreen(helm, {}).massLow);
	CHECK_FALSE(ReadRightScreen(helm, {}).pelletsLow);
	helm.autoDocking = true;
	CHECK(ReadRightScreen(helm, {}).warning == "docks");
	helm.repairs = 900;
	CHECK(ReadRightScreen(helm, {}).warning == "damage");
	CHECK(ReadRightScreen(helm, {}).credits == 900);
	helm.owed = 1'200;
	CHECK(ReadRightScreen(helm, {}).warning == "owed");
	CHECK(ReadRightScreen(helm, {}).credits == 1'200);
	helm.contact = true;
	helm.contactBill = 16'000;
	CHECK(ReadRightScreen(helm, {}).warning == "damage");
	CHECK(ReadRightScreen(helm, {}).credits == 16'000);
	helm.hard = true;
	helm.descent = 6.04;
	CHECK(ReadRightScreen(helm, {}).warning == "hard");
	CHECK(ReadRightScreen(helm, {}).descent == ScreenFigure{6.0, 1});
}
