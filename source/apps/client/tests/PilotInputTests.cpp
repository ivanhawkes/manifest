#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include <jettison/input/Actions.h>
#include <jettison/input/InputCode.h>

#include <manifest/client/PilotInput.h>

using Jettison::Input::Device;
using Jettison::Input::InputCode;
using Jettison::Input::InputSystem;
using Jettison::Input::Joysticks::Axis;
using Jettison::Input::Joysticks::Button;
using Jettison::Input::Keys::Character;
using Manifest::Client::PilotInput;
using Manifest::Client::Quantise;

namespace
{
// GLFW's gamepad numbers, as the input module takes them.
constexpr InputCode kLeftX{Device::GamepadAxis, 0};
constexpr InputCode kLeftY{Device::GamepadAxis, 1};
constexpr InputCode kRightX{Device::GamepadAxis, 2};
constexpr InputCode kRightY{Device::GamepadAxis, 3};
constexpr InputCode kBumperLeft{Device::GamepadButton, 4};
constexpr InputCode kBumperRight{Device::GamepadButton, 5};
constexpr InputCode kDpadUp{Device::GamepadButton, 11};
constexpr InputCode kButtonY{Device::GamepadButton, 3};

// A HOTAS on the first joystick: the stick's X and Y, the throttle and the twist.
const InputCode kStickX = Axis(0, 0);
const InputCode kStickY = Axis(0, 1);
const InputCode kThrottle = Axis(0, 2);
const InputCode kTwist = Axis(0, 3);

constexpr std::int8_t kFull = 127;

// What a half push reads as in 127ths, to the rounding of the dead zone's edge.
constexpr int kHalfLow = 60;
constexpr int kHalfHigh = 68;

// A pilot's input as the shell has it while the helm's context is on top: a device fed, the frame
// polled, the controls read as the client would send them.
struct Fixture
{
	Fixture() : pilot{input}
	{
		input.PushContext(PilotInput::kContext);
	}

	Manifest::Travel::Fly Flown()
	{
		input.Poll();
		return Quantise(pilot.Read(input));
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
	// own axes. A stick pushed forward, or a throttle, reads negative.
	const Same ahead{{0, 0, -kFull}, {kFull, kFull, kFull}};
	const Same astern{{0, 0, kFull}, {-kFull, -kFull, -kFull}};

	const auto check = [](const Same &expected, auto &&feed)
	{
		Fixture fixture;
		feed(fixture.input);
		const Manifest::Travel::Fly fly = fixture.Flown();
		CHECK(fly.linear == expected.linear);
		CHECK(fly.angular == expected.angular);
		CHECK(fly.assist);
	};
	SUBCASE("keyboard")
	{
		check(
		    ahead,
		    [](InputSystem &input)
		    {
			    for (const char key : {'w', 'q'})
				    input.SetButton(Character(key), true);
			    input.SetButton(Jettison::Input::Keys::Down, true);
			    input.SetButton(Jettison::Input::Keys::Left, true);
		    });
		check(
		    astern,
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
		    ahead,
		    [](InputSystem &input)
		    {
			    input.SetAxis(kLeftY, -1.0f);
			    input.SetAxis(kRightY, 1.0f);
			    input.SetAxis(kRightX, -1.0f);
			    input.SetButton(kBumperLeft, true);
		    });
		check(
		    astern,
		    [](InputSystem &input)
		    {
			    input.SetAxis(kLeftY, 1.0f);
			    input.SetAxis(kRightY, -1.0f);
			    input.SetAxis(kRightX, 1.0f);
			    input.SetButton(kBumperRight, true);
		    });
	}
	SUBCASE("HOTAS")
	{
		check(
		    ahead,
		    [](InputSystem &input)
		    {
			    input.SetAxis(kThrottle, -1.0f);
			    input.SetAxis(kStickY, 1.0f);
			    input.SetAxis(kTwist, -1.0f);
			    input.SetAxis(kStickX, -1.0f);
		    });
		check(
		    astern,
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
	gamepad.input.SetAxis(kLeftX, 1.0f);
	gamepad.input.SetButton(kDpadUp, true);
	const Manifest::Travel::Fly fromPad = gamepad.Flown();
	CHECK(fromKeys.linear == std::array<std::int8_t, 3>{kFull, kFull, 0});
	CHECK(fromPad.linear == fromKeys.linear);

	// Inside the dead zone a stick's rest reads as nothing; a half push, past it, as about half.
	Fixture stick;
	stick.input.SetAxis(kLeftY, 0.05f);
	stick.input.SetAxis(kThrottle, 0.05f);
	CHECK(stick.Flown().linear == std::array<std::int8_t, 3>{0, 0, 0});
	Fixture half;
	half.input.SetAxis(kLeftY, -0.54f);
	Fixture hotas;
	hotas.input.SetAxis(kThrottle, -0.54f);
	const Manifest::Travel::Fly fromHalf = half.Flown();
	CHECK(fromHalf.linear[2] <= -kHalfLow);
	CHECK(fromHalf.linear[2] >= -kHalfHigh);
	CHECK(hotas.Flown().linear == fromHalf.linear);
}


TEST_CASE("The assist and the view are buttons on every device, and a binding can be changed")
{
	Fixture fixture;
	fixture.input.Poll();
	CHECK_FALSE(fixture.pilot.AssistToggled(fixture.input));
	fixture.input.SetButton(kButtonY, true);
	fixture.input.Poll();
	CHECK(fixture.pilot.AssistToggled(fixture.input));
	CHECK_FALSE(fixture.pilot.ViewToggled(fixture.input));
	fixture.input.SetButton(kButtonY, false);
	fixture.input.SetButton(Button(0, 2), true);
	fixture.input.Poll();
	CHECK(fixture.pilot.ViewToggled(fixture.input));

	// The throttle moved to T: W no longer asks for it, T does.
	fixture.input.SetButton(Button(0, 2), false);
	fixture.input.Rebind(
	    std::string{PilotInput::kContext}, fixture.input.Action("throttle"),
	    std::vector<Jettison::Input::Binding>{Jettison::Input::Binding{Character('t')}});
	fixture.input.SetButton(Character('w'), true);
	CHECK(fixture.Flown().linear[2] == 0);
	fixture.input.SetButton(Character('t'), true);
	CHECK(fixture.Flown().linear[2] == -kFull);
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
}
