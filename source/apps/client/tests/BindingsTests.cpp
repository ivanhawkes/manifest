#include <doctest/doctest.h>

#include <string>
#include <string_view>
#include <vector>

#include <jettison/core/Config.h>
#include <jettison/input/Actions.h>
#include <jettison/input/InputCode.h>
#include <jettison/input/ShellActions.h>

#include <manifest/client/Bindings.h>
#include <manifest/client/HelmSettings.h>
#include <manifest/client/PilotInput.h>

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
constexpr InputCode kLeftX = Jettison::Input::Gamepad::LeftX;
constexpr InputCode kLeftY = Jettison::Input::Gamepad::LeftY;
constexpr InputCode kL2 = Jettison::Input::Gamepad::LeftTrigger;
constexpr InputCode kR2 = Jettison::Input::Gamepad::RightTrigger;
constexpr InputCode kSquare = Jettison::Input::Gamepad::X;
constexpr InputCode kL1 = Jettison::Input::Gamepad::LeftBumper;
constexpr InputCode kR1 = Jettison::Input::Gamepad::RightBumper;

// The pilot's actions and the shell's that the table lists, on the shell's defaults.
struct Fixture
{
	Fixture() : pilot{input}
	{
		Jettison::Input::DefineShellActions(input);
		(void)Manifest::Client::DefineSkillTrees(input);
		(void)Manifest::Client::DefineGalaxyMap(input);
		(void)Manifest::Client::DefineFleet(input);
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
		ids.reserve(controls.size());
		for (const PlayerControl *pControl : controls)
			ids.push_back(pControl->id);
		return ids;
	}

	std::string Bound(std::string_view id)
	{
		const PlayerControl &control = Row(id);
		return BoundIn(Manifest::Client::ContextsOf(control).front(), control.action);
	}

	std::string BoundIn(std::string_view context, std::string_view action)
	{
		return FormatBindings(input.Bindings(context, input.Action(action)));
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
	CHECK(on("hud", InputColumn::Keyboard) == Inputs{{Character('h'), 1}});
	CHECK(on("lamps", InputColumn::Keyboard) == Inputs{{Character('t'), 1}});
	CHECK(on("lamps", InputColumn::Joystick) == Inputs{{Button(0, 7), 1}});
	CHECK(on("gear", InputColumn::Keyboard) == Inputs{{Character('n'), 1}});
	CHECK(on("gear", InputColumn::Gamepad) == Inputs{{Jettison::Input::Gamepad::Guide, 1}});
	CHECK(on("gear", InputColumn::Joystick) == Inputs{{Button(0, 8), 1}});

	// A vector's four ways are four rows.
	CHECK(on("cameraLeft", InputColumn::Keyboard) == Inputs{{Character('a'), 1}});
	CHECK(on("cameraUp", InputColumn::Keyboard) == Inputs{{Character('w'), 1}});
	CHECK(on("zoomOut", InputColumn::Keyboard) == Inputs{{Character('q'), 1}});
	CHECK(on("back", InputColumn::Keyboard) == Inputs{{Escape, 1}});

	// By default no input is on two controls of the table but the helm's and the free camera's.
	for (const PlayerControl &control : Controls())
		for (const InputColumn column :
		     {InputColumn::Keyboard, InputColumn::Gamepad, InputColumn::Joystick})
			for (const HeardInput &input : InputsOf(fixture.input, control, column))
				for (const PlayerControl &other : Controls())
				{
					CAPTURE(control.id);
					CAPTURE(other.id);
					if (other.action != control.action && !MayShare(control, other))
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
	CHECK(fixture.Assign("throttleUp", Character('u')).empty());
	CHECK(
	    fixture.Bound("throttleUp") == "GamepadAxis.RightTrigger/GamepadAxis.LeftTrigger, Key.U/Key.S");
	CHECK(fixture.Assign("throttleDown", Character('y')).empty());
	CHECK(
	    fixture.Bound("throttleUp") == "GamepadAxis.RightTrigger/GamepadAxis.LeftTrigger, Key.U/Key.Y");

	// A stick pushed forward, which reads negative, for more throttle takes both ways of it, from the
	// pitch it was on; a button for one way of it then leaves the other way none.
	CHECK(fixture.Assign("throttleUp", kLeftY, -1) == Ids{"pitchUp", "pitchDown"});
	CHECK(fixture.Bound("throttleUp") == "Key.U/Key.Y, GamepadAxis.LeftY*-1");
	CHECK(fixture.Bound("pitchUp") == "Key.Down/Key.Up, Joystick1.Axis1");
	CHECK(fixture.Assign("throttleDown", kSquare) == Ids{"dock"});
	CHECK(fixture.Bound("throttleUp") == "Key.U/Key.Y, Gamepad.X*-1");
	CHECK(fixture.Assign("throttleUp", kR2).empty());
	CHECK(fixture.Bound("throttleUp") == "Key.U/Key.Y, GamepadAxis.RightTrigger/Gamepad.X");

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

	// Between the helm's controls and the game's, both ways.
	CHECK(fixture.Assign("view", Jettison::Input::Keys::F5) == Ids{"quickSave"});
	CHECK(fixture.Bound("quickSave").empty());
	CHECK(fixture.Assign("quickSave", kL1).empty());
	CHECK(fixture.Bound("quickSave") == "Gamepad.LeftBumper");

	// An input put where it is already changes nothing.
	CHECK(fixture.Assign("quickSave", kL1).empty());
	CHECK(fixture.Bound("quickSave") == "Gamepad.LeftBumper");
}


TEST_CASE("A vector's rows change their own axis, and the other's bindings stay")
{
	Fixture fixture;
	CHECK(fixture.Assign("cameraRight", Character('n')).empty());
	CHECK(fixture.Bound("cameraRight") == "y:Key.W/Key.S, Key.N/Key.A");
	CHECK(fixture.Assign("cameraDown", Character('j')).empty());
	CHECK(fixture.Bound("cameraRight") == "Key.N/Key.A, y:Key.W/Key.J");

	// A stick on one axis, either way up, and a key of the other axis's, which loses it.
	CHECK(fixture.Assign("cameraUp", kLeftY, -1).empty());
	CHECK(fixture.Bound("cameraRight") == "Key.N/Key.A, y:Key.W/Key.J, y:GamepadAxis.LeftY*-1");
	CHECK(fixture.Assign("cameraLeft", Character('w')) == Ids{"cameraUp"});
	CHECK(fixture.Bound("cameraRight") == "y:Key.J*-1, y:GamepadAxis.LeftY*-1, Key.N/Key.W");

	// Each axis is put back by itself, taking its defaults from the other, and then both are the
	// shell's own again, with nothing kept for the settings.
	CHECK(Fixture::Ids(ResetControl(fixture.input, fixture.Row("cameraUp"))) == Ids{"cameraLeft"});
	CHECK(fixture.Bound("cameraRight") == "Key.N, y:Key.W/Key.S");
	CHECK(ResetControl(fixture.input, fixture.Row("cameraLeft")).empty());
	CHECK(fixture.Bound("cameraRight") == "Key.D/Key.A, y:Key.W/Key.S");
	CHECK(fixture.input.OverriddenInputs().empty());
}


TEST_CASE("A helm control and a free camera's share an input, and no other two do")
{
	Fixture fixture;
	CHECK(fixture.Assign("assist", Character('c')).empty());
	CHECK(fixture.Bound("cameraNext") == "Key.C");
	CHECK(fixture.Assign("zoomIn", Character('r')).empty());
	CHECK(
	    InputsOf(fixture.input, fixture.Row("liftUp"), InputColumn::Keyboard) ==
	    Inputs{{Character('r'), 1}});

	// The quick save takes it from both, and the camera's from each other.
	CHECK(fixture.Assign("quickSave", Character('c')) == Ids{"assist", "cameraNext"});
	CHECK(fixture.Bound("cameraNext").empty());
	CHECK(fixture.Assign("cameraNext", Character('r')) == Ids{"zoomIn"});
	CHECK(fixture.Assign("dock", Jettison::Input::Keys::F1) == Ids{"devTools"});

	// A default taken back leaves the helm's on it, and takes it from the game's.
	CHECK(Fixture::Ids(ResetControl(fixture.input, fixture.Row("cameraNext"))) == Ids{"quickSave"});
	(void)fixture.Assign("view", Character('c'));
	CHECK(ResetControl(fixture.input, fixture.Row("cameraNext")).empty());
}


TEST_CASE("A control the console has too is changed, taken and put back in both contexts")
{
	Fixture fixture;
	const auto both = [&fixture](std::string_view action)
	{
		const std::string shell = fixture.BoundIn("shell", action);
		CHECK(fixture.BoundIn("console", action) == shell);
		return shell;
	};
	CHECK(fixture.Assign("console", Character('u')).empty());
	CHECK(both("toggle_console") == "Key.U");
	CHECK(fixture.Assign("back", Jettison::Input::Gamepad::Guide) == Ids{"gear"});
	CHECK(both("back") == "Key.Escape, Gamepad.Guide");
	CHECK(fixture.Assign("back", Jettison::Input::Keys::F4).empty());
	CHECK(both("back") == "Gamepad.Guide, Key.F4");

	// The key that opens the console closes it.
	fixture.input.PushContext("shell");
	fixture.input.PushContext("console");
	fixture.input.Poll();
	fixture.input.SetButton(Character('u'), true);
	fixture.input.Poll();
	CHECK(fixture.input.WasPressedThisFrame(fixture.input.Action("toggle_console")));

	Jettison::Core::Config settings;
	fixture.input.SaveBindings(settings);
	CHECK(settings.GetString("input.shell.toggle_console") == "Key.U");
	CHECK(settings.GetString("input.console.toggle_console") == "Key.U");

	CHECK(fixture.Assign("quickSave", Character('u')) == Ids{"console"});
	CHECK(both("toggle_console").empty());
	CHECK(ResetControl(fixture.input, fixture.Row("console")).empty());
	CHECK(both("toggle_console") == "Key.GraveAccent");
	CHECK(ResetControl(fixture.input, fixture.Row("back")).empty());
	CHECK(both("back") == "Key.Escape");
	(void)fixture.Assign("devTools", Character('u'));
	Manifest::Client::ResetControls(fixture.input);
	CHECK(both("toggle_ui") == "Key.F1");
	CHECK(fixture.input.OverriddenInputs().empty());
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
