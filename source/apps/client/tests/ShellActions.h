#pragma once

#include <jettison/input/Actions.h>
#include <jettison/input/InputCode.h>

namespace Manifest::Test
{
// The shell's actions the controls screen lists, on their defaults (Jettison's docs/ui.md, "The shell's
// actions"), for a suite with no shell.
inline void DefineShellActions(Jettison::Input::InputSystem &input)
{
	using Jettison::Input::ActionType;
	using Jettison::Input::InputCode;
	namespace Keys = Jettison::Input::Keys;
	using Keys::Character;
	input.DefineContext("shell");
	input.DefineContext("console", true);
	const auto button = [&input](const char *name, InputCode key, bool inConsole = false)
	{
		const Jettison::Input::ActionId action = input.DefineAction(name, ActionType::Button);
		input.Bind("shell", action, {key});
		if (inConsole)
			input.Bind("console", action, {key});
	};
	button("toggle_ui", Keys::F1, true);
	button("toggle_console", Keys::GraveAccent, true);
	button("back", Keys::Escape, true);
	button("toggle_debug_draw", Keys::F2);
	button("cycle_debug_view", Keys::F3);
	button("camera_next", Character('c'));
	button("toggle_saves", Character('l'));
	button("quicksave", Keys::F5);
	button("quickload", Keys::F9);
	const auto orbit = input.DefineAction("camera_orbit", ActionType::Vector);
	input.Bind("shell", orbit, {Character('d'), Character('a'), 1.0f, 0.0f, 0});
	input.Bind("shell", orbit, {Character('w'), Character('s'), 1.0f, 0.0f, 1});
	input.Bind(
	    "shell", input.DefineAction("camera_zoom", ActionType::Axis), {Character('e'), Character('q')});
}
} // namespace Manifest::Test
