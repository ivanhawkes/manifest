#include <manifest/client/Bindings.h>

#include <manifest/client/PilotInput.h>

#include <algorithm>
#include <array>
#include <iterator>
#include <utility>

namespace Manifest::Client
{
namespace
{
using Jettison::Input::Binding;
using Jettison::Input::Device;
using Jettison::Input::HeardInput;
using Jettison::Input::InputCode;
using Jettison::Input::InputSystem;
using Jettison::Input::IsTwoWay;

constexpr std::array<std::string_view, 1> kHelmContexts{PilotInput::kContext};

// The shell's own, whose actions the player changes here too (Jettison's docs/ui.md, "The shell's
// actions"): all of them but those the mouse works.
constexpr std::array<std::string_view, 2> kShellContexts{"shell", "console"};

// Each axis's two ways as PilotInput has them: a positive pitch lifts the nose, and a positive yaw or
// roll is to the left.
constexpr std::array kControls{
    PlayerControl{"throttleUp", ControlGroup::Helm, "throttle_ramp", 1},
    PlayerControl{"throttleDown", ControlGroup::Helm, "throttle_ramp", -1},
    PlayerControl{"throttleStepUp", ControlGroup::Helm, "throttle_step_up"},
    PlayerControl{"throttleStepDown", ControlGroup::Helm, "throttle_step_down"},
    PlayerControl{"throttleStop", ControlGroup::Helm, "throttle_zero"},
    PlayerControl{"throttleLever", ControlGroup::Helm, "throttle", 1},
    PlayerControl{"strafeRight", ControlGroup::Helm, "strafe", 1},
    PlayerControl{"strafeLeft", ControlGroup::Helm, "strafe", -1},
    PlayerControl{"liftUp", ControlGroup::Helm, "lift", 1},
    PlayerControl{"liftDown", ControlGroup::Helm, "lift", -1},
    PlayerControl{"pitchUp", ControlGroup::Helm, "pitch", 1},
    PlayerControl{"pitchDown", ControlGroup::Helm, "pitch", -1},
    PlayerControl{"yawLeft", ControlGroup::Helm, "yaw", 1},
    PlayerControl{"yawRight", ControlGroup::Helm, "yaw", -1},
    PlayerControl{"rollLeft", ControlGroup::Helm, "roll", 1},
    PlayerControl{"rollRight", ControlGroup::Helm, "roll", -1},
    PlayerControl{"assist", ControlGroup::Helm, "helm_assist"},
    PlayerControl{"view", ControlGroup::Helm, "helm_view"},
    PlayerControl{"dock", ControlGroup::Helm, "helm_dock"},
    PlayerControl{"hud", ControlGroup::Helm, "helm_hud"},
    PlayerControl{"screenLeft", ControlGroup::Helm, "helm_screen_left"},
    PlayerControl{"screenCentre", ControlGroup::Helm, "helm_screen_centre"},
    PlayerControl{"screenRight", ControlGroup::Helm, "helm_screen_right"},
    PlayerControl{"gear", ControlGroup::Helm, "helm_gear"},
    PlayerControl{"lamps", ControlGroup::Helm, "helm_lamps"},
    PlayerControl{"cameraRight", ControlGroup::Camera, "camera_orbit", 1},
    PlayerControl{"cameraLeft", ControlGroup::Camera, "camera_orbit", -1},
    PlayerControl{"cameraUp", ControlGroup::Camera, "camera_orbit", 1, 1},
    PlayerControl{"cameraDown", ControlGroup::Camera, "camera_orbit", -1, 1},
    PlayerControl{"zoomIn", ControlGroup::Camera, "camera_zoom", 1},
    PlayerControl{"zoomOut", ControlGroup::Camera, "camera_zoom", -1},
    PlayerControl{"cameraNext", ControlGroup::Camera, "camera_next"},
    PlayerControl{"back", ControlGroup::Game, "back", 0, 0, true},
    PlayerControl{"trees", ControlGroup::Game, kSkillTreesAction},
    PlayerControl{"galaxy", ControlGroup::Game, kGalaxyMapAction},
    PlayerControl{"fleet", ControlGroup::Game, kFleetAction},
    PlayerControl{"quickSave", ControlGroup::Game, "quicksave"},
    PlayerControl{"quickLoad", ControlGroup::Game, "quickload"},
    PlayerControl{"saves", ControlGroup::Game, "toggle_saves"},
    PlayerControl{"console", ControlGroup::Game, "toggle_console", 0, 0, true},
    PlayerControl{"devTools", ControlGroup::Game, "toggle_ui", 0, 0, true},
    PlayerControl{"debugLines", ControlGroup::Game, "toggle_debug_draw"},
    PlayerControl{"debugView", ControlGroup::Game, "cycle_debug_view"}};

// Whether the two are of one axis, whose ways share its bindings, or of one button.
bool SameAxis(const PlayerControl &one, const PlayerControl &other)
{
	return one.action == other.action && one.component == other.component;
}


// What the bindings come to without the inputs the predicate names on the component's axis: a pair
// keeps its other input, on the side it was, and the other component's are as they were.
template <typename Predicate>
std::vector<Binding> Without(
    const std::vector<Binding> &bindings, std::uint8_t component, Predicate removed)
{
	std::vector<Binding> kept;
	for (Binding binding : bindings)
	{
		if (binding.component != component)
		{
			kept.push_back(binding);
			continue;
		}
		if (binding.negative && removed(*binding.negative))
			binding.negative.reset();
		if (removed(binding.input))
		{
			if (!binding.negative)
				continue;
			binding.input = *binding.negative;
			binding.negative.reset();
			binding.scale = -binding.scale;
		}
		kept.push_back(binding);
	}
	return kept;
}


bool IsOn(const InputSystem &input, const PlayerControl &control, InputCode code)
{
	const std::optional<InputColumn> column = ColumnOf(code);
	return column && std::ranges::any_of(
	                     InputsOf(input, control, *column),
	                     [code](const HeardInput &on) { return on.input == code; });
}


// The input taken off every control of another axis that may not share it; those that were on it are
// added to lost, each once.
void TakeOff(
    InputSystem &input, InputCode code, const PlayerControl &control,
    std::vector<const PlayerControl *> &lost)
{
	const auto conflicts = [&control](const PlayerControl &other)
	{ return !SameAxis(control, other) && !MayShare(control, other); };
	for (const PlayerControl &other : kControls)
		if (conflicts(other) && IsOn(input, other, code) &&
		    std::ranges::find(lost, &other) == lost.end())
			lost.push_back(&other);
	for (const PlayerControl &other : kControls)
	{
		if (!conflicts(other))
			continue;
		const Jettison::Input::ActionId id = input.Action(other.action);
		for (const std::string_view context : ContextsOf(other))
		{
			const std::vector<Binding> &bindings = input.Bindings(context, id);
			std::vector<Binding> kept =
			    Without(bindings, other.component, [code](InputCode each) { return each == code; });
			if (kept != bindings)
				input.Rebind(context, id, std::move(kept));
		}
	}
}
} // namespace


Jettison::Input::ActionId DefineSkillTrees(InputSystem &input)
{
	const Jettison::Input::ActionId action =
	    input.DefineAction(std::string{kSkillTreesAction}, Jettison::Input::ActionType::Button);
	for (const InputCode code :
	     {Jettison::Input::Keys::Character('k'), Jettison::Input::Gamepad::Start})
		input.Bind(kShellContexts.front(), action, Binding{code});
	return action;
}


Jettison::Input::ActionId DefineGalaxyMap(InputSystem &input)
{
	const Jettison::Input::ActionId action =
	    input.DefineAction(std::string{kGalaxyMapAction}, Jettison::Input::ActionType::Button);
	for (const InputCode code :
	     {Jettison::Input::Keys::Character('m'), Jettison::Input::Gamepad::LeftThumb})
		input.Bind(kShellContexts.front(), action, Binding{code});
	return action;
}


Jettison::Input::ActionId DefineFleet(InputSystem &input)
{
	const Jettison::Input::ActionId action =
	    input.DefineAction(std::string{kFleetAction}, Jettison::Input::ActionType::Button);
	for (const InputCode code :
	     {Jettison::Input::Keys::Character('o'), Jettison::Input::Gamepad::RightThumb})
		input.Bind(kShellContexts.front(), action, Binding{code});
	return action;
}


std::span<const PlayerControl> Controls()
{
	return kControls;
}


std::span<const std::string_view> ContextsOf(const PlayerControl &control)
{
	if (control.group == ControlGroup::Helm)
		return kHelmContexts;
	return std::span{kShellContexts}.first(control.inConsole ? 2 : 1);
}


bool MayShare(const PlayerControl &one, const PlayerControl &other)
{
	return (one.group == ControlGroup::Helm && other.group == ControlGroup::Camera) ||
	       (one.group == ControlGroup::Camera && other.group == ControlGroup::Helm);
}


const PlayerControl *FindControl(std::string_view id)
{
	const auto found = std::ranges::find(kControls, id, &PlayerControl::id);
	return found == kControls.end() ? nullptr : &*found;
}


std::string_view ControlName(const PlayerControl &control, const HelmSettings &settings)
{
	if (!settings.invertPitch || control.action != "pitch")
		return control.id;
	return control.direction > 0 ? "pitchDown" : "pitchUp";
}


std::optional<InputColumn> ColumnOf(InputCode input)
{
	switch (input.device)
	{
		case Device::Keyboard: return InputColumn::Keyboard;
		case Device::GamepadButton:
		case Device::GamepadAxis: return InputColumn::Gamepad;
		case Device::JoystickButton:
		case Device::JoystickAxis: return InputColumn::Joystick;
		case Device::MouseButton:
		case Device::MouseAxis: break;
	}
	return std::nullopt;
}


std::vector<HeardInput> InputsOf(
    const InputSystem &input, const PlayerControl &control, InputColumn column)
{
	std::vector<HeardInput> inputs = input.InputsOf(
	    ContextsOf(control).front(), input.Action(control.action), control.direction,
	    control.component);
	std::erase_if(inputs, [column](const HeardInput &each) { return ColumnOf(each.input) != column; });
	return inputs;
}


bool Takes(const PlayerControl &control, InputColumn column, const HeardInput &heard)
{
	return heard.input != Jettison::Input::Keys::Escape && ColumnOf(heard.input) == column &&
	       (control.direction != 0 || !IsTwoWay(heard.input));
}


std::vector<const PlayerControl *> AssignInput(
    InputSystem &input, const PlayerControl &control, const HeardInput &heard)
{
	const std::optional<InputColumn> column = ColumnOf(heard.input);
	std::vector<const PlayerControl *> lost;
	TakeOff(input, heard.input, control, lost);

	const Jettison::Input::ActionId action = input.Action(control.action);
	std::vector<Binding> bindings = Without(
	    input.Bindings(ContextsOf(control).front(), action), control.component,
	    [column](InputCode each) { return ColumnOf(each) == column; });
	if (IsTwoWay(heard.input))
		bindings.push_back(
		    {heard.input,
		     {},
		     static_cast<float>(control.direction * heard.direction),
		     0.0f,
		     control.component});
	else
	{
		// What the axis's other way keeps, the first of them as the pair of the input heard.
		std::vector<InputCode> kept;
		for (const PlayerControl &other : kControls)
		{
			if (!SameAxis(other, control) || other.direction == control.direction)
				continue;
			for (const HeardInput &on : InputsOf(input, other, *column))
				if (on.input == heard.input)
					lost.push_back(&other);
				else if (!IsTwoWay(on.input))
					kept.push_back(on.input);
		}
		const auto scale = control.direction < 0 ? -1.0f : 1.0f;
		Binding made{heard.input, {}, scale, 0.0f, control.component};
		if (!kept.empty() && scale > 0.0f)
			made.negative = kept.front();
		else if (!kept.empty())
			made = {kept.front(), heard.input, 1.0f, 0.0f, control.component};
		bindings.push_back(made);
		for (std::size_t other = 1; other < kept.size(); ++other)
			bindings.push_back({kept[other], {}, -scale, 0.0f, control.component});
	}
	for (const std::string_view context : ContextsOf(control))
		input.Rebind(context, action, bindings);
	return lost;
}


std::vector<const PlayerControl *> ResetControl(InputSystem &input, const PlayerControl &control)
{
	const Jettison::Input::ActionId action = input.Action(control.action);
	const auto anyInput = [](InputCode) { return true; };
	for (const std::string_view context : ContextsOf(control))
	{
		// The input system resets a whole action: a vector's other axis is put back as it was.
		std::vector<Binding> others =
		    Without(input.Bindings(context, action), control.component, anyInput);
		input.ResetBindings(context, action);
		const std::vector<Binding> &defaults = input.Bindings(context, action);
		if (others == Without(defaults, control.component, anyInput))
			continue;
		std::ranges::copy_if(
		    defaults, std::back_inserter(others),
		    [&control](const Binding &binding) { return binding.component == control.component; });
		input.Rebind(context, action, std::move(others));
	}
	std::vector<const PlayerControl *> lost;
	for (const InputColumn column :
	     {InputColumn::Keyboard, InputColumn::Gamepad, InputColumn::Joystick})
		for (const PlayerControl &way : kControls)
			if (SameAxis(way, control))
				for (const HeardInput &on : InputsOf(input, way, column))
					TakeOff(input, on.input, control, lost);
	return lost;
}


void ResetControls(InputSystem &input)
{
	for (const PlayerControl &control : kControls)
		for (const std::string_view context : ContextsOf(control))
			input.ResetBindings(context, input.Action(control.action));
}
} // namespace Manifest::Client
