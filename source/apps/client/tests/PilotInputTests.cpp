#include <doctest/doctest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include <jettison/core/Config.h>
#include <jettison/input/Actions.h>
#include <jettison/input/InputCode.h>
#include <jettison/test/LogCapture.h>
#include <jettison/test/Scratch.h>

#include <manifest/client/CabinPages.h>
#include <manifest/client/HelmSettings.h>
#include <manifest/client/PilotInput.h>

using Jettison::Input::Device;
using Jettison::Input::InputCode;
using Jettison::Input::InputSystem;
using Jettison::Input::Joysticks::Axis;
using Jettison::Input::Joysticks::Button;
using Jettison::Input::Keys::Character;
using Manifest::Client::CabinPlace;
using Manifest::Client::HelmSettings;
using Manifest::Client::PilotInput;
using Manifest::Client::Quantise;

namespace
{
// The gamepad by the names on a PS5 pad.
constexpr InputCode kLeftX = Jettison::Input::Gamepad::LeftX;
constexpr InputCode kLeftY = Jettison::Input::Gamepad::LeftY;
constexpr InputCode kRightX = Jettison::Input::Gamepad::RightX;
constexpr InputCode kRightY = Jettison::Input::Gamepad::RightY;
constexpr InputCode kL2 = Jettison::Input::Gamepad::LeftTrigger;
constexpr InputCode kR2 = Jettison::Input::Gamepad::RightTrigger;
constexpr InputCode kSquare = Jettison::Input::Gamepad::X;
constexpr InputCode kTriangle = Jettison::Input::Gamepad::Y;
constexpr InputCode kL1 = Jettison::Input::Gamepad::LeftBumper;
constexpr InputCode kR1 = Jettison::Input::Gamepad::RightBumper;
constexpr InputCode kDpadUp = Jettison::Input::Gamepad::DpadUp;
constexpr InputCode kDpadRight = Jettison::Input::Gamepad::DpadRight;
constexpr InputCode kDpadDown = Jettison::Input::Gamepad::DpadDown;
constexpr InputCode kDpadLeft = Jettison::Input::Gamepad::DpadLeft;

// A HOTAS on the first joystick: the stick's X and Y, the throttle and the twist.
const InputCode kStickX = Axis(0, 0);
const InputCode kStickY = Axis(0, 1);
const InputCode kThrottle = Axis(0, 2);
const InputCode kTwist = Axis(0, 3);

constexpr std::int8_t kFull = 127;

// What a half push reads as in 127ths, to the rounding of the dead zone's edge.
constexpr int kHalfLow = 62;
constexpr int kHalfHigh = 65;

// A trigger at rest, half way and pressed home.
constexpr float kRest = 0.0f;
constexpr float kHalfway = 0.5f;
constexpr float kHome = 1.0f;

// A frame of the fake clock, and the default ramp's whole range.
constexpr double kFrame = 0.1;
constexpr double kRamp = 2.0;

// A pilot's input as the shell has it while the helm's context is on top, a gamepad's triggers at
// rest: a device fed, the frame polled, the controls read as the client would send them.
struct Fixture
{
	Fixture() : pilot{input}
	{
		input.PushContext(PilotInput::kContext);
		input.SetAxis(kL2, kRest);
		input.SetAxis(kR2, kRest);
	}

	Manifest::Travel::Fly Flown(double seconds = kFrame)
	{
		input.Poll();
		return Quantise(pilot.Read(input, seconds));
	}

	// The throttle's setpoint after a frame.
	float Throttle(double seconds = kFrame)
	{
		(void)Flown(seconds);
		return pilot.Throttle();
	}

	// A button pressed for a frame and let go for the next: the setpoint after each.
	float Tap(InputCode button)
	{
		input.SetButton(button, true);
		const float pressed = Throttle();
		input.SetButton(button, false);
		CHECK(Throttle() == pressed);
		return pressed;
	}

	InputSystem input;
	PilotInput pilot;
};

struct Same
{
	std::array<std::int8_t, 3> linear;
	std::array<std::int8_t, 3> angular;
};
} // namespace


TEST_CASE("A keyboard, a gamepad and a HOTAS that ask alike send the same controls")
{
	// Full ahead, the nose up, a turn left and a roll left: what a hand on each does, by the device's
	// own axes. A stick pushed forward, or a throttle, reads negative; the held throttle is ramped for
	// its whole range, and a HOTAS's is absolute.
	const Same ahead{{0, 0, -kFull}, {kFull, kFull, kFull}};
	const Same astern{{0, 0, kFull}, {-kFull, -kFull, -kFull}};

	const auto check = [](const Same &expected, bool absolute, auto &&feed)
	{
		Fixture fixture;
		HelmSettings settings;
		settings.absoluteThrottle = absolute;
		fixture.pilot.SetSettings(settings);
		feed(fixture.input);
		const Manifest::Travel::Fly fly = fixture.Flown(kRamp);
		CHECK(fly.linear == expected.linear);
		CHECK(fly.angular == expected.angular);
		CHECK(fly.assist);
	};
	SUBCASE("keyboard")
	{
		check(
		    ahead, false,
		    [](InputSystem &input)
		    {
			    for (const char key : {'w', 'q'})
				    input.SetButton(Character(key), true);
			    input.SetButton(Jettison::Input::Keys::Down, true);
			    input.SetButton(Jettison::Input::Keys::Left, true);
		    });
		check(
		    astern, false,
		    [](InputSystem &input)
		    {
			    for (const char key : {'s', 'e'})
				    input.SetButton(Character(key), true);
			    input.SetButton(Jettison::Input::Keys::Up, true);
			    input.SetButton(Jettison::Input::Keys::Right, true);
		    });
	}
	SUBCASE("gamepad")
	{
		check(
		    ahead, false,
		    [](InputSystem &input)
		    {
			    input.SetAxis(kR2, kHome);
			    input.SetAxis(kLeftY, 1.0f);
			    input.SetAxis(kRightX, -1.0f);
			    input.SetAxis(kLeftX, -1.0f);
		    });
		check(
		    astern, false,
		    [](InputSystem &input)
		    {
			    input.SetAxis(kL2, kHome);
			    input.SetAxis(kLeftY, -1.0f);
			    input.SetAxis(kRightX, 1.0f);
			    input.SetAxis(kLeftX, 1.0f);
		    });
	}
	SUBCASE("HOTAS")
	{
		check(
		    ahead, true,
		    [](InputSystem &input)
		    {
			    input.SetAxis(kThrottle, -1.0f);
			    input.SetAxis(kStickY, 1.0f);
			    input.SetAxis(kTwist, -1.0f);
			    input.SetAxis(kStickX, -1.0f);
		    });
		check(
		    astern, true,
		    [](InputSystem &input)
		    {
			    input.SetAxis(kThrottle, 1.0f);
			    input.SetAxis(kStickY, -1.0f);
			    input.SetAxis(kTwist, 1.0f);
			    input.SetAxis(kStickX, 1.0f);
		    });
	}
}


TEST_CASE("A keyboard and a gamepad strafe and climb alike, and a stick's rest sends nothing")
{
	Fixture keyboard;
	keyboard.input.SetButton(Character('d'), true);
	keyboard.input.SetButton(Character('r'), true);
	const Manifest::Travel::Fly fromKeys = keyboard.Flown();

	Fixture gamepad;
	gamepad.input.SetButton(kR1, true);
	gamepad.input.SetAxis(kRightY, -1.0f);
	const Manifest::Travel::Fly fromPad = gamepad.Flown();
	CHECK(fromKeys.linear == std::array<std::int8_t, 3>{kFull, kFull, 0});
	CHECK(fromPad.linear == fromKeys.linear);
	gamepad.input.SetButton(kR1, false);
	gamepad.input.SetButton(kL1, true);
	CHECK(gamepad.Flown().linear[0] == -kFull);

	// Inside the dead zone a stick's rest reads as nothing; past it, the rest of its travel starts
	// again from 0: 0.55 is half of what lies past 0.1, to the rounding of the dead zone's edge.
	Fixture stick;
	stick.input.SetAxis(kLeftY, 0.08f);
	stick.input.SetAxis(kRightX, -0.08f);
	CHECK(stick.Flown().angular == std::array<std::int8_t, 3>{0, 0, 0});
	stick.input.SetAxis(kLeftY, -0.55f);
	const int half = stick.Flown().angular[0];
	CHECK(half >= -kHalfHigh);
	CHECK(half <= -kHalfLow);
}


TEST_CASE(
    "The assist, the view and the auto-dock are buttons on every device, and a binding can be changed")
{
	Fixture fixture;
	fixture.input.Poll();
	CHECK_FALSE(fixture.pilot.AssistToggled(fixture.input));
	fixture.input.SetButton(kTriangle, true);
	fixture.input.Poll();
	CHECK(fixture.pilot.AssistToggled(fixture.input));
	CHECK_FALSE(fixture.pilot.ViewToggled(fixture.input));
	fixture.input.SetButton(kTriangle, false);
	fixture.input.SetButton(Button(0, 2), true);
	fixture.input.Poll();
	CHECK(fixture.pilot.ViewToggled(fixture.input));
	CHECK_FALSE(fixture.pilot.DockToggled(fixture.input));
	fixture.input.SetButton(kSquare, true);
	fixture.input.Poll();
	CHECK(fixture.pilot.DockToggled(fixture.input));
	fixture.input.SetButton(kSquare, false);
	fixture.input.SetButton(Character('g'), true);
	fixture.input.Poll();
	CHECK_FALSE(fixture.pilot.DockToggled(fixture.input));
	fixture.input.SetButton(Character('g'), false);
	fixture.input.Poll();
	fixture.input.SetButton(Character('g'), true);
	fixture.input.Poll();
	CHECK(fixture.pilot.DockToggled(fixture.input));

	// The throttle's ramp moved to T: W no longer moves it, T does.
	fixture.input.SetButton(Button(0, 2), false);
	fixture.input.Rebind(
	    std::string{PilotInput::kContext}, fixture.input.Action("throttle_ramp"),
	    std::vector<Jettison::Input::Binding>{Jettison::Input::Binding{Character('t')}});
	fixture.input.SetButton(Character('w'), true);
	CHECK(fixture.Throttle(kRamp) == 0.0f);
	fixture.input.SetButton(Character('t'), true);
	CHECK(fixture.Throttle(kRamp) == 1.0f);
}


TEST_CASE("The HUD is turned over by a key of its own")
{
	Fixture fixture;
	fixture.input.Poll();
	fixture.input.SetButton(Character('h'), true);
	fixture.input.Poll();
	CHECK(fixture.pilot.HudToggled(fixture.input));
	CHECK_FALSE(fixture.pilot.ViewToggled(fixture.input));
	CHECK_FALSE(fixture.pilot.DockToggled(fixture.input));
	fixture.input.SetButton(Character('h'), false);
	fixture.input.Poll();
	CHECK_FALSE(fixture.pilot.HudToggled(fixture.input));
}


TEST_CASE("Each of the cabin's screens is flipped by a key, a gamepad's button and a joystick's")
{
	namespace Pad = Jettison::Input::Gamepad;
	Fixture fixture;
	fixture.input.Poll();
	constexpr std::array kPlaces{CabinPlace::Left, CabinPlace::Centre, CabinPlace::Right};
	const std::array<std::array<InputCode, 3>, 3> buttons{{
	    {Character('1'), Pad::A, Button(0, 4)},
	    {Character('2'), kDpadRight, Button(0, 5)},
	    {Character('3'), Pad::B, Button(0, 6)},
	}};
	for (std::size_t at = 0; at < kPlaces.size(); ++at)
		for (const InputCode button : buttons[at])
		{
			fixture.input.SetButton(button, true);
			fixture.input.Poll();
			for (const CabinPlace place : kPlaces)
				CHECK(fixture.pilot.ScreenFlipped(fixture.input, place) == (place == kPlaces[at]));
			CHECK_FALSE(fixture.pilot.HudToggled(fixture.input));

			// Held, it flips once.
			fixture.input.Poll();
			CHECK_FALSE(fixture.pilot.ScreenFlipped(fixture.input, kPlaces[at]));
			fixture.input.SetButton(button, false);
			fixture.input.Poll();
		}
}


TEST_CASE("The helm's settings invert the pitch, scale the turns and the thrust, and shape a stick")
{
	Fixture fixture;
	fixture.input.SetAxis(kLeftY, 1.0f);
	fixture.input.SetAxis(kLeftX, -1.0f);
	fixture.input.SetButton(Character('d'), true);
	CHECK(fixture.Flown().angular[0] == kFull);

	HelmSettings settings;
	settings.invertPitch = true;
	settings.rotationScale = 0.5;
	settings.thrustScale = 0.5;
	fixture.pilot.SetSettings(settings);
	const Manifest::Travel::Fly scaled = fixture.Flown();
	CHECK(scaled.angular[0] == -64);
	CHECK(scaled.angular[2] == 64);
	CHECK(scaled.linear[0] == 64);

	// A wider dead zone and a squared curve: 0.6 is half of what lies past 0.2, a quarter once squared.
	settings = {};
	settings.deadZone = 0.2;
	settings.curve = 2.0;
	CHECK(Manifest::Client::Shape(0.6f, settings) == doctest::Approx(0.25f));
	CHECK(Manifest::Client::Shape(-0.6f, settings) == doctest::Approx(-0.25f));
	CHECK(Manifest::Client::Shape(0.2f, settings) == 0.0f);
	CHECK(Manifest::Client::Shape(1.0f, settings) == doctest::Approx(1.0f));

	// Pushed past four fifths of its travel, a stick takes the ship back from the docks; a correction
	// does not.
	fixture.input.SetButton(Character('d'), false);
	fixture.input.SetAxis(kLeftX, 0.0f);
	fixture.input.SetAxis(kLeftY, 0.5f);
	fixture.input.Poll();
	CHECK_FALSE(fixture.pilot.TakesBack(fixture.input));
	fixture.input.SetAxis(kLeftY, -0.9f);
	fixture.input.Poll();
	CHECK(fixture.pilot.TakesBack(fixture.input));
}


TEST_CASE(
    "The held throttle ramps at a trigger's depth, holds on release, steps, stops at 0 and clamps")
{
	// With no dead zone, so the rate is the trigger's depth itself.
	Fixture fixture;
	HelmSettings linear;
	linear.deadZone = 0.0;
	fixture.pilot.SetSettings(linear);
	constexpr double kStep = kFrame / kRamp;

	// R2 half way ramps at half the rate: a fortieth of the range a tenth of a second, frame by frame.
	fixture.input.SetAxis(kR2, kHalfway);
	for (int frame = 1; frame <= 10; ++frame)
		CHECK(fixture.Throttle() == doctest::Approx(0.5 * kStep * frame));

	// Let go, it holds through any number of frames, and the ship is sent a quarter ahead.
	fixture.input.SetAxis(kR2, kRest);
	for (int frame = 0; frame < 30; ++frame)
		CHECK(fixture.Throttle() == doctest::Approx(0.25));
	CHECK(fixture.Flown().linear[2] == -32);

	// The d-pad steps to the next quarter, from one or from between them, and its left stops it.
	CHECK(fixture.Tap(kDpadUp) == doctest::Approx(0.5));
	CHECK(fixture.Tap(kDpadUp) == doctest::Approx(0.75));
	CHECK(fixture.Tap(kDpadDown) == doctest::Approx(0.5));
	fixture.input.SetAxis(kR2, kHome);
	CHECK(fixture.Throttle() == doctest::Approx(0.5 + kStep));
	fixture.input.SetAxis(kR2, kRest);
	CHECK(fixture.Tap(kDpadDown) == doctest::Approx(0.5));
	CHECK(fixture.Tap(kDpadLeft) == 0.0f);
	CHECK(fixture.Tap(Character('x')) == 0.0f);

	// Held home it reaches full ahead in the ramp's time and no further.
	fixture.input.SetAxis(kR2, kHome);
	for (int frame = 0; frame < 30; ++frame)
		(void)fixture.Throttle();
	CHECK(fixture.Throttle() == 1.0f);
	CHECK(fixture.Tap(kDpadUp) == 1.0f);

	// L2 brings it down and stops at 0, held there while L2 is; let go and pressed again, it goes on
	// into reverse, as far as full astern.
	fixture.input.SetAxis(kR2, kRest);
	fixture.input.SetAxis(kL2, kHome);
	for (int frame = 0; frame < 40; ++frame)
		CHECK(fixture.Throttle() >= 0.0f);
	CHECK(fixture.Throttle() == 0.0f);
	fixture.input.SetAxis(kL2, kRest);
	CHECK(fixture.Throttle() == 0.0f);
	fixture.input.SetAxis(kL2, kHome);
	CHECK(fixture.Throttle() == doctest::Approx(-kStep));
	for (int frame = 0; frame < 30; ++frame)
		(void)fixture.Throttle();
	CHECK(fixture.Throttle() == -1.0f);
	CHECK(fixture.Tap(kDpadDown) == -1.0f);

	// A slower ramp moves it less a frame; a reset puts it back to 0.
	fixture.input.SetAxis(kL2, kRest);
	fixture.pilot.ResetThrottle();
	HelmSettings slow = linear;
	slow.rampSeconds = 4.0;
	fixture.pilot.SetSettings(slow);
	fixture.input.SetButton(Character('w'), true);
	CHECK(fixture.Throttle() == doctest::Approx(kFrame / slow.rampSeconds));
}


TEST_CASE("An absolute throttle follows its axis, inverted if asked, and the ramp moves nothing")
{
	Fixture fixture;
	HelmSettings settings;
	settings.absoluteThrottle = true;
	fixture.pilot.SetSettings(settings);
	fixture.input.SetAxis(kR2, kHome);
	CHECK(fixture.Throttle(kRamp) == 0.0f);
	fixture.input.SetAxis(kThrottle, -1.0f);
	CHECK(fixture.Throttle() == 1.0f);
	fixture.input.SetAxis(kThrottle, 0.0f);
	CHECK(fixture.Throttle() == 0.0f);
	settings.invertThrottle = true;
	fixture.pilot.SetSettings(settings);
	fixture.input.SetAxis(kThrottle, -1.0f);
	CHECK(fixture.Throttle() == -1.0f);
}


TEST_CASE("The helm's settings are kept in the player's settings, a bad one its default with a warning")
{
	const Jettison::Test::Scratch scratch{"helm-settings"};
	Jettison::Core::Config config;
	CHECK(Manifest::Client::ReadHelmSettings(config) == HelmSettings{});

	// Beside the shell's own, such as a binding, through the file and back.
	config.Set("input.helm.view", "Key.B");
	HelmSettings changed;
	changed.hud = false;
	changed.lamps = false;
	changed.invertPitch = true;
	changed.absoluteThrottle = true;
	changed.invertThrottle = true;
	changed.rampSeconds = 3.5;
	changed.rotationScale = 0.4;
	changed.thrustScale = 1.7;
	changed.deadZone = 0.15;
	changed.curve = 2.5;
	changed.screens = {
	    std::nullopt, Manifest::Client::CabinPage::Thrust, Manifest::Client::CabinPage::Map};
	Manifest::Client::WriteHelmSettings(config, changed);
	const std::filesystem::path file = scratch.Path("settings.yaml");
	config.Save(file);
	Jettison::Core::Config kept;
	kept.Load(file);
	CHECK(Manifest::Client::ReadHelmSettings(kept) == changed);
	CHECK(kept.GetString("input.helm.view") == "Key.B");
	CHECK(kept.GetString("helm.throttle") == "absolute");
	CHECK(kept.GetString("helm.lamps") == "false");
	CHECK(kept.GetString("helm.screens.left") == "auto");
	CHECK(kept.GetString("helm.screens.centre") == "thrust");

	// Out of bounds, not a number and no mode: each its default, said.
	const Jettison::Test::LogCapture log;
	Jettison::Core::Config bad;
	bad.Set("helm.rotationScale", "5");
	bad.Set("helm.curve", "steep");
	bad.Set("helm.throttle", "sideways");
	bad.Set("helm.thrustScale", "0.5");
	bad.Set("helm.screens.right", "radio");
	HelmSettings expected;
	expected.thrustScale = 0.5;
	CHECK(Manifest::Client::ReadHelmSettings(bad) == expected);
	CHECK(log.Contains("helm.rotationScale"));
	CHECK(log.Contains("helm.curve"));
	CHECK(log.Contains("helm.throttle"));
	CHECK(log.Contains("helm.screens.right"));
}


TEST_CASE("The controls screen's presses step each setting within its bounds and turn the switches")
{
	using Manifest::Client::AdjustHelmSetting;
	HelmSettings settings;
	CHECK(AdjustHelmSetting(settings, "rotationScale", 1));
	CHECK(settings.rotationScale == 1.01);
	for (int press = 0; press < 105; ++press)
		CHECK(AdjustHelmSetting(settings, "rotationScale", 1));
	CHECK(settings.rotationScale == 2.0);
	for (int press = 0; press < 195; ++press)
		CHECK(AdjustHelmSetting(settings, "rotationScale", -1));
	CHECK(settings.rotationScale == 0.1);
	CHECK(AdjustHelmSetting(settings, "curve", 1));
	CHECK(settings.curve == 1.01);
	CHECK(AdjustHelmSetting(settings, "deadZone", -1));
	CHECK(settings.deadZone == 0.09);
	CHECK(AdjustHelmSetting(settings, "rampSeconds", 1));
	CHECK(settings.rampSeconds == 2.1);
	CHECK(AdjustHelmSetting(settings, "invertPitch", 1));
	CHECK(settings.invertPitch);
	CHECK(AdjustHelmSetting(settings, "throttle", 1));
	CHECK(settings.absoluteThrottle);
	CHECK(settings.hud);
	CHECK(AdjustHelmSetting(settings, "hud", 1));
	CHECK_FALSE(settings.hud);
	CHECK_FALSE(AdjustHelmSetting(settings, "warp", 1));
}


TEST_CASE("A setting typed is taken within its bounds, with a point or a comma, and nothing else is")
{
	using Manifest::Client::TypeHelmSetting;
	HelmSettings settings;
	CHECK(TypeHelmSetting(settings, "rotationScale", "0.87"));
	CHECK(settings.rotationScale == 0.87);
	CHECK(TypeHelmSetting(settings, "thrustScale", "1,25"));
	CHECK(settings.thrustScale == 1.25);
	CHECK(TypeHelmSetting(settings, "curve", "40"));
	CHECK(settings.curve == 3.0);
	const HelmSettings before = settings;
	for (const char *pTyped : {"", "fast", "0.5x", "nan", "inf"})
		CHECK_FALSE(TypeHelmSetting(settings, "deadZone", pTyped));
	CHECK_FALSE(TypeHelmSetting(settings, "invertPitch", "1"));
	CHECK(settings == before);
}


TEST_CASE("Quantised controls hold the demands in 127ths and nothing past them")
{
	Jettison::Physics::FlightControls controls;
	controls.linear = {2.0f, -2.0f, 0.5f};
	controls.angular = {-1.0f, 1.0f, 0.0f};
	controls.assist = false;
	const Manifest::Travel::Fly fly = Quantise(controls);
	CHECK(fly.linear == std::array<std::int8_t, 3>{kFull, -kFull, 64});
	CHECK(fly.angular == std::array<std::int8_t, 3>{-kFull, kFull, 0});
	CHECK_FALSE(fly.assist);

	// Nothing out of range is sent, and nothing sent, whatever its bytes, is read as out of range.
	constexpr float kInfinite = std::numeric_limits<float>::infinity();
	CHECK(
	    Manifest::Travel::InSteps({std::numeric_limits<float>::quiet_NaN(), kInfinite, -kInfinite}) ==
	    std::array<std::int8_t, 3>{0, kFull, -kFull});
	CHECK(Manifest::Travel::OfSteps({-128, -kFull, kFull}) == glm::vec3{-1.0f, -1.0f, 1.0f});
}
