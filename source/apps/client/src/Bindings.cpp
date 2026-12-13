#include <manifest/client/Bindings.h>

#include <manifest/client/PilotInput.h>

#include <algorithm>
#include <array>

namespace Manifest::Client
{
namespace
{
using Jettison::Input::Binding;
using Jettison::Input::Device;
using Jettison::Input::HeardInput;
using Jettison::Input::InputCode;
using Jettison::Input::InputSystem;

// The shell's own context, whose save keys the player changes here too (Jettison's docs/ui.md).
constexpr std::string_view kShell = "shell";

// Each axis's two ways as PilotInput has them: a positive pitch lifts the nose, and a positive yaw or
// roll is to the left.
constexpr std::array kControls{
    PlayerControl{"throttleUp", PilotInput::kContext, "throttle_ramp", 1},
    PlayerControl{"throttleDown", PilotInput::kContext, "throttle_ramp", -1},
    PlayerControl{"throttleStepUp", PilotInput::kContext, "throttle_step_up"},
    PlayerControl{"throttleStepDown", PilotInput::kContext, "throttle_step_down"},
    PlayerControl{"throttleStop", PilotInput::kContext, "throttle_zero"},
    PlayerControl{"throttleLever", PilotInput::kContext, "throttle", 1},
    PlayerControl{"strafeRight", PilotInput::kContext, "strafe", 1},
    PlayerControl{"strafeLeft", PilotInput::kContext, "strafe", -1},
    PlayerControl{"liftUp", PilotInput::kContext, "lift", 1},
    PlayerControl{"liftDown", PilotInput::kContext, "lift", -1},
    PlayerControl{"pitchUp", PilotInput::kContext, "pitch", 1},
    PlayerControl{"pitchDown", PilotInput::kContext, "pitch", -1},
    PlayerControl{"yawLeft", PilotInput::kContext, "yaw", 1},
    PlayerControl{"yawRight", PilotInput::kContext, "yaw", -1},
    PlayerControl{"rollLeft", PilotInput::kContext, "roll", 1},
    PlayerControl{"rollRight", PilotInput::kContext, "roll", -1},
    PlayerControl{"assist", PilotInput::kContext, "helm_assist"},
    PlayerControl{"view", PilotInput::kContext, "helm_view"},
    PlayerControl{"dock", PilotInput::kContext, "helm_dock"},
    PlayerControl{"quickSave", kShell, "quicksave"},
    PlayerControl{"quickLoad", kShell, "quickload"},
    PlayerControl{"saves", kShell, "toggle_saves"}};

// GLFW's first gamepad axis that is a trigger, the sticks' before it.
constexpr std::int32_t kFirstTrigger = 4;

// What the bindings come to without the inputs the predicate names: a pair keeps its other input, on
// the side it was.
template <typename Predicate>
std::vector<Binding> Without(const std::vector<Binding> &bindings, Predicate removed)
{
	std::vector<Binding> kept;
	for (Binding binding : bindings)
	{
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


// The input taken off every control but the action's own; those that were on it are added to lost,
// each once.
void TakeOff(
    InputSystem &input, InputCode code, std::string_view action,
    std::vector<const PlayerControl *> &lost)
{
	for (const PlayerControl &other : kControls)
		if (other.action != action && IsOn(input, other, code) &&
		    std::ranges::find(lost, &other) == lost.end())
			lost.push_back(&other);
	for (const PlayerControl &other : kControls)
	{
		if (other.action == action)
			continue;
		const Jettison::Input::ActionId id = input.Action(other.action);
		const std::vector<Binding> &bindings = input.Bindings(other.context, id);
		std::vector<Binding> kept = Without(bindings, [code](InputCode each) { return each == code; });
		if (kept != bindings)
			input.Rebind(other.context, id, std::move(kept));
	}
}
} // namespace


std::span<const PlayerControl> Controls()
{
	return kControls;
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


bool IsTwoWay(InputCode input)
{
	return input.device == Device::JoystickAxis ||
	       (input.device == Device::GamepadAxis && input.code < kFirstTrigger);
}


std::vector<HeardInput> InputsOf(
    const InputSystem &input, const PlayerControl &control, InputColumn column)
{
	std::vector<HeardInput> inputs;
	const auto add = [&](InputCode code, int way)
	{
		if (ColumnOf(code) != column)
			return;
		if (control.direction == 0)
			inputs.push_back({code, 1});
		else if (IsTwoWay(code))
			inputs.push_back({code, way * control.direction});
		else if (way == control.direction)
			inputs.push_back({code, 1});
	};
	for (const Binding &binding : input.Bindings(control.context, input.Action(control.action)))
	{
		const int way = binding.scale < 0.0f ? -1 : 1;
		add(binding.input, way);
		if (binding.negative)
			add(*binding.negative, -way);
	}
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
	TakeOff(input, heard.input, control.action, lost);

	const Jettison::Input::ActionId action = input.Action(control.action);
	std::vector<Binding> bindings = Without(
	    input.Bindings(control.context, action),
	    [column](InputCode each) { return ColumnOf(each) == column; });
	if (IsTwoWay(heard.input))
		bindings.push_back({heard.input, {}, static_cast<float>(control.direction * heard.direction)});
	else
	{
		// What the axis's other way keeps, the first of them as the pair of the input heard.
		std::vector<InputCode> kept;
		for (const PlayerControl &other : kControls)
		{
			if (other.action != control.action || other.direction == control.direction)
				continue;
			for (const HeardInput &on : InputsOf(input, other, *column))
				if (on.input == heard.input)
					lost.push_back(&other);
				else if (!IsTwoWay(on.input))
					kept.push_back(on.input);
		}
		const auto scale = control.direction < 0 ? -1.0f : 1.0f;
		Binding made{heard.input, {}, scale};
		if (!kept.empty() && scale > 0.0f)
			made.negative = kept.front();
		else if (!kept.empty())
			made = {kept.front(), heard.input};
		bindings.push_back(made);
		for (std::size_t other = 1; other < kept.size(); ++other)
			bindings.push_back({kept[other], {}, -scale});
	}
	input.Rebind(control.context, action, std::move(bindings));
	return lost;
}


std::vector<const PlayerControl *> ResetControl(InputSystem &input, const PlayerControl &control)
{
	const Jettison::Input::ActionId action = input.Action(control.action);
	input.ResetBindings(control.context, action);
	std::vector<const PlayerControl *> lost;
	for (const Binding &binding : input.Bindings(control.context, action))
	{
		TakeOff(input, binding.input, control.action, lost);
		if (binding.negative)
			TakeOff(input, *binding.negative, control.action, lost);
	}
	return lost;
}


void ResetControls(InputSystem &input)
{
	for (const PlayerControl &control : kControls)
		input.ResetBindings(control.context, input.Action(control.action));
}
} // namespace Manifest::Client
