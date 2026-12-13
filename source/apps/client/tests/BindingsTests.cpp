#include <doctest/doctest.h>

#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <jettison/input/Actions.h>
#include <jettison/input/InputCode.h>

#include <manifest/client/Bindings.h>
#include <manifest/client/HelmSettings.h>
#include <manifest/client/PilotInput.h>

using Jettison::Input::ActionType;
using Jettison::Input::Device;
using Jettison::Input::FormatBindings;
using Jettison::Input::HeardInput;
using Jettison::Input::InputCode;
using Jettison::Input::InputSystem;
using Jettison::Input::Joysticks::Axis;
using Jettison::Input::Joysticks::Button;
using Jettison::Input::Keys::Character;
using Jettison::Input::Keys::Escape;
using Manifest::Client::Controls;
using Manifest::Client::FindControl;
using Manifest::Client::InputColumn;
using Manifest::Client::InputsOf;
using Manifest::Client::PilotInput;
using Manifest::Client::PlayerControl;
using Manifest::Client::Takes;

namespace
{
constexpr InputCode kLeftX{Device::GamepadAxis, 0};
constexpr InputCode kLeftY{Device::GamepadAxis, 1};
constexpr InputCode kL2{Device::GamepadAxis, 4};
constexpr InputCode kR2{Device::GamepadAxis, 5};
constexpr InputCode kSquare{Device::GamepadButton, 2};
constexpr InputCode kL1{Device::GamepadButton, 4};
constexpr InputCode kR1{Device::GamepadButton, 5};

// The pilot's actions and the shell's that the table lists, on the shell's defaults.
struct Fixture
{
	Fixture() : pilot{input}
	{
		input.DefineContext("shell");
		for (const auto &[name, key] :
		     {std::pair{"quicksave", Jettison::Input::Keys::F5},
		      std::pair{"quickload", Jettison::Input::Keys::F9},
		      std::pair{"toggle_saves", Character('l')}})
			input.Bind("shell", input.DefineAction(name, ActionType::Button), {key});
	}

	const PlayerControl &Row(std::string_view id)
	{
		const PlayerControl *pControl = FindControl(id);
		REQUIRE(pControl != nullptr);
		return *pControl;
	}

	// The controls that lost the input, by id.
	std::vector<std::string_view> Assign(std::string_view id, InputCode code, int direction = 1)
	{
		return Ids(AssignInput(input, Row(id), {code, direction}));
	}

	static std::vector<std::string_view> Ids(const std::vector<const PlayerControl *> &controls)
	{
		std::vector<std::string_view> ids;
		for (const PlayerControl *pControl : controls)
			ids.push_back(pControl->id);
		return ids;
	}

	std::string Bound(std::string_view id)
	{
		const PlayerControl &control = Row(id);
		return FormatBindings(input.Bindings(control.context, input.Action(control.action)));
	}

	InputSystem input;
	PilotInput pilot;
};

using Ids = std::vector<std::string_view>;
using Inputs = std::vector<HeardInput>;
} // namespace


TEST_CASE("The table lists each way of an axis on the input that pushes it, by its device")
{
	Fixture fixture;
	const auto on = [&](std::string_view id, InputColumn column)
	{ return InputsOf(fixture.input, fixture.Row(id), column); };
	CHECK(on("throttleUp", InputColumn::Keyboard) == Inputs{{Character('w'), 1}});
	CHECK(on("throttleUp", InputColumn::Gamepad) == Inputs{{kR2, 1}});
	CHECK(on("throttleDown", InputColumn::Gamepad) == Inputs{{kL2, 1}});
	CHECK(on("throttleUp", InputColumn::Joystick).empty());
	CHECK(on("throttleLever", InputColumn::Joystick) == Inputs{{Axis(0, 2), -1}});

	// The stick back lifts the nose, and to the left rolls left.
	CHECK(on("pitchUp", InputColumn::Gamepad) == Inputs{{kLeftY, 1}});
	CHECK(on("pitchDown", InputColumn::Gamepad) == Inputs{{kLeftY, -1}});
	CHECK(on("rollLeft", InputColumn::Gamepad) == Inputs{{kLeftX, -1}});
	CHECK(on("dock", InputColumn::Joystick) == Inputs{{Button(0, 3), 1}});

	// By default no input is on two controls of the table.
	for (const PlayerControl &control : Controls())
		for (const InputColumn column :
		     {InputColumn::Keyboard, InputColumn::Gamepad, InputColumn::Joystick})
			for (const HeardInput &input : InputsOf(fixture.input, control, column))
				for (const PlayerControl &other : Controls())
				{
					CAPTURE(control.id);
					CAPTURE(other.id);
					if (other.action != control.action)
						for (const HeardInput &its : InputsOf(fixture.input, other, column))
							CHECK(its.input != input.input);
				}

	// Pitch inverted, what the bindings call nose up puts it down.
	Manifest::Client::HelmSettings settings;
	CHECK(ControlName(fixture.Row("pitchUp"), settings) == "pitchUp");
	settings.invertPitch = true;
	CHECK(ControlName(fixture.Row("pitchUp"), settings) == "pitchDown");
	CHECK(ControlName(fixture.Row("pitchDown"), settings) == "pitchUp");
	CHECK(ControlName(fixture.Row("yawLeft"), settings) == "yawLeft");
}


TEST_CASE("A cell takes its own device's inputs, no stick for a button, and never Escape")
{
	Fixture fixture;
	const PlayerControl &throttle = fixture.Row("throttleUp");
	const PlayerControl &assist = fixture.Row("assist");
	CHECK(Takes(throttle, InputColumn::Keyboard, {Character('t'), 1}));
	CHECK_FALSE(Takes(throttle, InputColumn::Gamepad, {Character('t'), 1}));
	CHECK_FALSE(Takes(throttle, InputColumn::Keyboard, {Escape, 1}));
	CHECK(Takes(throttle, InputColumn::Gamepad, {kLeftY, -1}));
	CHECK_FALSE(Takes(throttle, InputColumn::Joystick, {kLeftY, -1}));
	CHECK(Takes(assist, InputColumn::Gamepad, {kR2, 1}));
	CHECK_FALSE(Takes(assist, InputColumn::Gamepad, {kLeftY, -1}));
	CHECK_FALSE(Takes(assist, InputColumn::Joystick, {Axis(1, 0), 1}));
}


TEST_CASE("An input put on one way of an axis keeps the other way's, and the other devices' stay")
{
	Fixture fixture;
	CHECK(fixture.Assign("throttleUp", Character('t')).empty());
	CHECK(
	    fixture.Bound("throttleUp") == "GamepadAxis.RightTrigger/GamepadAxis.LeftTrigger, Key.T/Key.S");
	CHECK(fixture.Assign("throttleDown", Character('y')).empty());
	CHECK(
	    fixture.Bound("throttleUp") == "GamepadAxis.RightTrigger/GamepadAxis.LeftTrigger, Key.T/Key.Y");

	// A stick pushed forward, which reads negative, for more throttle takes both ways of it, from the
	// pitch it was on; a button for one way of it then leaves the other way none.
	CHECK(fixture.Assign("throttleUp", kLeftY, -1) == Ids{"pitchUp", "pitchDown"});
	CHECK(fixture.Bound("throttleUp") == "Key.T/Key.Y, GamepadAxis.LeftY*-1");
	CHECK(fixture.Bound("pitchUp") == "Key.Down/Key.Up, Joystick1.Axis1");
	CHECK(fixture.Assign("throttleDown", kSquare) == Ids{"dock"});
	CHECK(fixture.Bound("throttleUp") == "Key.T/Key.Y, Gamepad.X*-1");
	CHECK(fixture.Assign("throttleUp", kR2).empty());
	CHECK(fixture.Bound("throttleUp") == "Key.T/Key.Y, GamepadAxis.RightTrigger/Gamepad.X");

	// Flown by: the input does what its row says.
	fixture.input.PushContext(PilotInput::kContext);
	fixture.input.SetButton(kSquare, true);
	fixture.input.Poll();
	CHECK(fixture.input.Axis(fixture.input.Action("throttle_ramp")) == -1.0f);

	// The same stick the other way for the same control turns it over, and takes nothing.
	CHECK(fixture.Assign("pitchDown", Axis(0, 1), 1).empty());
	CHECK(fixture.Bound("pitchUp") == "Key.Down/Key.Up, Joystick1.Axis1*-1");
}


TEST_CASE("An input already on another control is taken off it, and that control is named")
{
	Fixture fixture;
	CHECK(fixture.Assign("assist", Character('w')) == Ids{"throttleUp"});
	CHECK(fixture.Bound("assist") == "Gamepad.Y, Joystick1.Button1, Key.W");
	CHECK(fixture.Bound("throttleUp") == "Key.S*-1, GamepadAxis.RightTrigger/GamepadAxis.LeftTrigger");

	// Off the same axis's other way too.
	CHECK(fixture.Assign("strafeLeft", kR1) == Ids{"strafeRight"});
	CHECK(fixture.Bound("strafeLeft") == "Key.D/Key.A, Gamepad.RightBumper*-1");
	CHECK(InputsOf(fixture.input, fixture.Row("strafeRight"), InputColumn::Gamepad).empty());

	// Between the helm's controls and the shell's, both ways.
	CHECK(fixture.Assign("view", Jettison::Input::Keys::F5) == Ids{"quickSave"});
	CHECK(fixture.Bound("quickSave").empty());
	CHECK(fixture.Assign("quickSave", kL1).empty());
	CHECK(fixture.Bound("quickSave") == "Gamepad.LeftBumper");

	// An input put where it is already changes nothing.
	CHECK(fixture.Assign("quickSave", kL1).empty());
	CHECK(fixture.Bound("quickSave") == "Gamepad.LeftBumper");
}


TEST_CASE("A control put back to its defaults takes them back, both ways, and all go back together")
{
	Fixture fixture;
	const std::string throttle = fixture.Bound("throttleUp");
	const std::string assist = fixture.Bound("assist");
	(void)fixture.Assign("throttleUp", Character('t'));
	(void)fixture.Assign("throttleDown", Character('y'));
	(void)fixture.Assign("assist", Character('w'));
	CHECK(Fixture::Ids(ResetControl(fixture.input, fixture.Row("throttleDown"))) == Ids{"assist"});
	CHECK(fixture.Bound("throttleUp") == throttle);
	CHECK(fixture.Bound("assist") == "Gamepad.Y, Joystick1.Button1");

	Manifest::Client::ResetControls(fixture.input);
	CHECK(fixture.Bound("assist") == assist);
	CHECK(fixture.input.OverriddenInputs().empty());
}
