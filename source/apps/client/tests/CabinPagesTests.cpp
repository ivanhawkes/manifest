#include <manifest/client/CabinPages.h>
#include <manifest/client/HelmReadout.h>

#include <array>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

using Manifest::Client::AutomaticPage;
using Manifest::Client::CabinPage;
using Manifest::Client::CabinPlace;
using Manifest::Client::CabinWarning;
using Manifest::Client::DockingReadings;
using Manifest::Client::FlightReadings;
using Manifest::Client::HelmReadout;
using Manifest::Client::NextButton;
using Manifest::Client::Pressed;
using Manifest::Client::ReadDocking;
using Manifest::Client::ReadFlight;
using Manifest::Client::ReadStoresPage;
using Manifest::Client::ReadThrust;
using Manifest::Client::ReadWarnings;
using Manifest::Client::ScreenFigure;
using Manifest::Client::StageOf;
using Manifest::Client::StoresReadings;
using Manifest::Client::ThrustReadings;
using Manifest::Client::WarningAt;

TEST_CASE("A page's button puts its screen on the page and, pressed again, back on automatic")
{
	CHECK(Pressed(std::nullopt, CabinPage::Thrust) == CabinPage::Thrust);
	CHECK(Pressed(CabinPage::Thrust, CabinPage::Map) == CabinPage::Map);
	CHECK(Pressed(CabinPage::Thrust, CabinPage::Thrust) == std::nullopt);

	// The next page's input goes through every page and then to automatic, from there past the page
	// the screen shows of itself.
	std::optional<CabinPage> chosen;
	std::vector<std::string> pages;
	for (int press = 0; press < 7; ++press)
	{
		chosen = Pressed(chosen, NextButton(chosen, CabinPage::Stores));
		pages.push_back(chosen ? std::string{NameOf(*chosen)} : "auto");
	}
	CHECK(
	    pages ==
	    std::vector<std::string>{"flight", "docking", "thrust", "stores", "scope", "map", "auto"});
	CHECK(NextButton(std::nullopt, CabinPage::Flight) == CabinPage::Docking);
}


TEST_CASE("A screen left on automatic shows what it did, the right one the docking page once landing")
{
	for (const char *pStage : {"docked", "flight", "landing"})
	{
		CHECK(AutomaticPage(CabinPlace::Left, pStage, true) == CabinPage::Flight);
		CHECK(AutomaticPage(CabinPlace::Centre, pStage, true) == CabinPage::Scope);
		CHECK(AutomaticPage(CabinPlace::Centre, pStage, false) == CabinPage::Map);
	}
	CHECK(AutomaticPage(CabinPlace::Right, "docked", false) == CabinPage::Stores);
	CHECK(AutomaticPage(CabinPlace::Right, "flight", true) == CabinPage::Stores);
	CHECK(AutomaticPage(CabinPlace::Right, "landing", true) == CabinPage::Docking);

	// Landing from 50 m of the berth held, till a little further off again.
	HelmReadout helm;
	helm.flown = true;
	helm.distance = 40.0;
	CHECK(StageOf(helm, "") == "flight");
	helm.berth = true;
	CHECK(StageOf(helm, "flight") == "landing");
	helm.distance = 55.0;
	CHECK(StageOf(helm, "flight") == "flight");
	CHECK(StageOf(helm, "landing") == "landing");
	helm.distance = 61.0;
	CHECK(StageOf(helm, "landing") == "flight");
	helm.flown = false;
	CHECK(StageOf(helm, "landing") == "docked");
}


TEST_CASE("The flight page shows the speed far off and the height in the last metres, and not both")
{
	HelmReadout helm;
	helm.speed = 92.46;
	helm.approach = -5.64;
	const FlightReadings far = ReadFlight(helm, {});
	CHECK_FALSE(far.low);
	CHECK(far.speed == ScreenFigure{92.0, 0});
	CHECK(far.closing == ScreenFigure{5.6, 1});
	CHECK(far.opening);

	// A change too small to be read changes nothing, so nothing is drawn again; nor is a rate that
	// reads 0.0 one that draws away, nor is there a 10.0.
	helm.speed = 92.31;
	helm.approach = -5.61;
	CHECK(ReadFlight(helm, far) == far);
	helm.approach = -0.04;
	helm.speed = 9.96;
	CHECK_FALSE(ReadFlight(helm, far).opening);
	CHECK(ReadFlight(helm, far).closing == ScreenFigure{0.0, 1});
	CHECK(ReadFlight(helm, far).speed == ScreenFigure{10.0, 0});

	// Over something, still far off above the last metres.
	helm.over = true;
	helm.above = 31.0;
	CHECK_FALSE(ReadFlight(helm, far).low);
	helm.above = 12.44;
	helm.low = true;
	helm.sinking = -1.23;
	const FlightReadings low = ReadFlight(helm, far);
	CHECK(low.low);
	CHECK(low.height == ScreenFigure{12.0, 0});
	CHECK(low.sinking == ScreenFigure{1.2, 1});
	CHECK(low.rising);

	// The speed, which is not shown, draws nothing again. Once low it is low till a little above the
	// last metres, or over nothing.
	helm.speed = 50.0;
	CHECK(ReadFlight(helm, low) == low);
	helm.low = false;
	helm.above = 31.0;
	CHECK(ReadFlight(helm, low).low);
	helm.above = 33.5;
	CHECK_FALSE(ReadFlight(helm, low).low);
	helm.above = 31.0;
	helm.over = false;
	CHECK_FALSE(ReadFlight(helm, low).low);
}


TEST_CASE(
    "The stores page has the way to the station or the berth held, and the stores, a low one marked")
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
	const StoresReadings far = ReadStoresPage(helm, "flight");
	CHECK(far.target.stage == "flight");
	CHECK_FALSE(far.target.berth);
	CHECK(far.target.kilometres);
	CHECK(far.target.distance == ScreenFigure{1.2, 1});
	CHECK(far.target.aside == 12);
	CHECK(far.target.left);
	CHECK(far.target.rise == 5);
	CHECK_FALSE(far.target.down);
	CHECK(far.target.throttle == 40);
	CHECK(far.reactionMass == 3'980);
	CHECK(far.pellets == 21);
	CHECK(far.airDays == ScreenFigure{28.0, 0});

	// Nothing is drawn again for what cannot be read, the thrust and the limits of no berth among it.
	helm.reactionMass = 3'981;
	helm.stationDistance = 1236.0;
	helm.thrustUp = 50;
	helm.across.value = 9.0;
	CHECK(ReadStoresPage(helm, "flight") == far);

	// The berth held takes the station's place, by its own way, down to it on this page.
	helm.berth = true;
	helm.distance = 240.0;
	helm.bearing = 30;
	helm.elevation = -79;
	const StoresReadings held = ReadStoresPage(helm, "flight");
	CHECK(held.target.berth);
	CHECK_FALSE(held.target.kilometres);
	CHECK(held.target.distance == ScreenFigure{240.0, 0});
	CHECK(held.target.aside == 30);
	CHECK_FALSE(held.target.left);
	CHECK(held.target.down);
	CHECK(ReadStoresPage(helm, "landing") == held);
	helm.elevation = -80;
	CHECK(ReadStoresPage(helm, "flight").target.steep);
	CHECK(ReadStoresPage(helm, "flight").target.aside == 0);

	helm.massLow = true;
	const StoresReadings docked = ReadStoresPage(helm, "docked");
	CHECK(docked.target.stage == "docked");
	CHECK(docked.target.distance == ScreenFigure{});
	CHECK(docked.reactionMass == 3'980);
	CHECK(docked.massLow);
	CHECK_FALSE(docked.pelletsLow);
}


TEST_CASE("The docking page has the way and the speed to the berth, and over it the clamp's limits")
{
	HelmReadout helm;
	helm.flown = helm.berth = true;
	helm.distance = 240.0;
	helm.bearing = 30;
	helm.speed = 12.4;
	helm.approach = -3.0;
	const DockingReadings held = ReadDocking(helm, "flight");
	CHECK(held.target.distance == ScreenFigure{240.0, 0});
	CHECK(held.target.aside == 30);
	CHECK(held.speed == ScreenFigure{12.0, 0});
	CHECK(held.closing == ScreenFigure{3.0, 1});
	CHECK(held.opening);

	// The bearing, which swings about under a ship over its berth, draws nothing again then.
	helm.distance = 49.0;
	helm.across = {3.21, 2.0, false};
	helm.nose = {4.0, 15.0, true};
	helm.gear = "up";
	CHECK(held.gear.empty());
	const DockingReadings landing = ReadDocking(helm, "landing");
	CHECK(landing.target.stage == "landing");
	CHECK(landing.target.distance == ScreenFigure{49.0, 0});
	CHECK(landing.across.value == ScreenFigure{3.2, 1});
	CHECK_FALSE(landing.across.met);
	CHECK(landing.nose.met);
	CHECK(landing.gear == "up");
	CHECK(landing.nose.limit == 15.0);
	helm.bearing = 170;
	helm.speed = 9.0;
	CHECK(ReadDocking(helm, "landing") == landing);
}


TEST_CASE("The thrust page has what is fired, the engines' heat, what is felt and the flight assist")
{
	HelmReadout helm;
	helm.thrustAhead = 51;
	helm.thrustRight = -33;
	helm.thrustUp = 100;
	helm.throttle = -25;
	helm.engineWarmth = 0.557;
	helm.gravity = 0.43;
	helm.pressed = "back";
	helm.assist = false;
	const ThrustReadings shown = ReadThrust(helm);
	CHECK(shown.ahead == 50);
	CHECK(shown.right == -32);
	CHECK(shown.up == 100);
	CHECK(shown.throttle == -25);
	CHECK(shown.heat == 56);
	CHECK(shown.gravity == ScreenFigure{0.4, 1});
	CHECK(shown.pressed == "back");
	CHECK_FALSE(shown.assist);

	// A burn that wanders by a hair draws nothing again.
	helm.thrustAhead = 50;
	helm.gravity = 0.41;
	CHECK(ReadThrust(helm) == shown);
}


TEST_CASE(
    "The screens share the warnings out, the most pressing first, and a hard landing is on them all")
{
	constexpr std::array kPlaces{CabinPlace::Left, CabinPlace::Centre, CabinPlace::Right};
	const auto names = [&kPlaces](const HelmReadout &helm, std::size_t turn = 0)
	{
		std::vector<std::string> shown;
		for (const CabinPlace place : kPlaces)
			shown.push_back(WarningAt(ReadWarnings(helm), place, turn).name);
		return shown;
	};
	using Names = std::vector<std::string>;
	HelmReadout helm;
	helm.flown = true;
	CHECK(names(helm) == Names{"", "", ""});

	// While there is one, no screen is without.
	helm.pelletsLow = true;
	CHECK(names(helm) == Names{"pellets", "pellets", "pellets"});

	// The gear, which the docks put out where they fly.
	helm.gearWarning = true;
	CHECK(names(helm) == Names{"gear", "pellets", "gear"});
	helm.autoDocking = true;
	CHECK(names(helm) == Names{"pellets", "docks", "pellets"});
	helm.gearWarning = helm.autoDocking = false;
	helm.assist = false;
	CHECK(names(helm) == Names{"pellets", "assist", "pellets"});
	helm.autoDocking = true;
	helm.oxygenLow = true;
	CHECK(names(helm) == Names{"oxygen", "pellets", "docks"});
	helm.owed = 1'200;
	helm.massLow = true;
	CHECK(names(helm) == Names{"oxygen", "mass", "pellets"});
	CHECK(ReadWarnings(helm).at(4) == CabinWarning{"owed", {}, 1'200});

	// More than the screens: the last has the rest in turn, what can wait in port the last of them.
	CHECK(names(helm, 1) == Names{"oxygen", "mass", "docks"});
	CHECK(names(helm, 2) == Names{"oxygen", "mass", "owed"});
	CHECK(names(helm, 3) == Names{"oxygen", "mass", "pellets"});
	helm.repairs = 900;
	CHECK(ReadWarnings(helm).at(5) == CabinWarning{"damage", {}, 900});
	helm.contact = true;
	helm.contactBill = 16'000;
	CHECK(ReadWarnings(helm).front() == CabinWarning{"damage", {}, 16'000});
	helm.hard = true;
	helm.descent = 6.04;
	CHECK(names(helm) == Names{"hard", "hard", "hard"});
	CHECK(ReadWarnings(helm).front().descent == ScreenFigure{6.0, 1});
}
