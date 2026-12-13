#include <manifest/client/HelmReadout.h>
#include <manifest/client/LeftScreen.h>

#include <doctest/doctest.h>

using Manifest::Client::HelmReadout;
using Manifest::Client::LeftReadings;
using Manifest::Client::ReadLeftScreen;
using Manifest::Client::ScreenFigure;

TEST_CASE("The left screen shows the speed far off and the height in the last metres, and not both")
{
	HelmReadout helm;
	helm.speed = 92.46;
	helm.approach = -5.64;
	const LeftReadings far = ReadLeftScreen(helm, {});
	CHECK_FALSE(far.low);
	CHECK(far.speed == ScreenFigure{92.0, 0});
	CHECK(far.closing == ScreenFigure{5.6, 1});
	CHECK(far.opening);
	CHECK(far.warning.empty());

	// A change too small to be read changes nothing, so nothing is drawn again; nor is a rate that
	// reads 0.0 one that draws away, nor is there a 10.0.
	helm.speed = 92.31;
	helm.approach = -5.61;
	CHECK(ReadLeftScreen(helm, far) == far);
	helm.approach = -0.04;
	helm.speed = 9.96;
	CHECK_FALSE(ReadLeftScreen(helm, far).opening);
	CHECK(ReadLeftScreen(helm, far).closing == ScreenFigure{0.0, 1});
	CHECK(ReadLeftScreen(helm, far).speed == ScreenFigure{10.0, 0});

	// Over something, still far off above the last metres.
	helm.over = true;
	helm.above = 31.0;
	CHECK_FALSE(ReadLeftScreen(helm, far).low);
	helm.above = 12.44;
	helm.low = true;
	helm.sinking = -1.23;
	const LeftReadings low = ReadLeftScreen(helm, far);
	CHECK(low.low);
	CHECK(low.height == ScreenFigure{12.0, 0});
	CHECK(low.sinking == ScreenFigure{1.2, 1});
	CHECK(low.rising);

	// The speed, which is not shown, draws nothing again. Once low it is low till a little above the
	// last metres, or over nothing.
	helm.speed = 50.0;
	CHECK(ReadLeftScreen(helm, low) == low);
	helm.low = false;
	helm.above = 31.0;
	CHECK(ReadLeftScreen(helm, low).low);
	helm.above = 33.5;
	CHECK_FALSE(ReadLeftScreen(helm, low).low);
	helm.above = 31.0;
	helm.over = false;
	CHECK_FALSE(ReadLeftScreen(helm, low).low);
}


TEST_CASE("The left screen gives one warning at a time, a hard landing's before the stores'")
{
	HelmReadout helm;
	helm.pelletsLow = true;
	CHECK(ReadLeftScreen(helm, {}).warning == "pellets");
	helm.massLow = true;
	CHECK(ReadLeftScreen(helm, {}).warning == "mass");
	helm.oxygenLow = true;
	CHECK(ReadLeftScreen(helm, {}).warning == "oxygen");
	helm.hard = true;
	CHECK(ReadLeftScreen(helm, {}).warning == "hard");
}
