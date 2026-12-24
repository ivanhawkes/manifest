#include "PadKeys.h"

#include <initializer_list>

#include <RmlUi/Core/Context.h>

namespace Manifest::Client
{
void PadKeys::Define(Jettison::Input::InputSystem &input, const std::string &context)
{
	using namespace Jettison::Input;
	using namespace Rml::Input;
	const auto button = [&input, &context](const char *pName, std::initializer_list<Binding> bindings)
	{
		const ActionId action = input.DefineAction(context + pName, ActionType::Button);
		for (const Binding &binding : bindings)
			input.Bind(context, action, binding);
		return action;
	};
	m_keys = {
	    {button("_up", {{Gamepad::DpadUp}, {Gamepad::LeftY, {}, -1.0f}}), KI_UP},
	    {button("_down", {{Gamepad::DpadDown}, {Gamepad::LeftY}}), KI_DOWN},
	    {button("_left", {{Gamepad::DpadLeft}, {Gamepad::LeftX, {}, -1.0f}}), KI_LEFT},
	    {button("_right", {{Gamepad::DpadRight}, {Gamepad::LeftX}}), KI_RIGHT},
	    {button("_choose", {{Gamepad::A}}), KI_RETURN},
	    {button("_next", {{Gamepad::RightBumper}}), KI_TAB},
	    {button("_previous", {{Gamepad::LeftBumper}}), KI_TAB, KM_SHIFT}};
	m_close = button("_close", {{Gamepad::B}});
}


bool PadKeys::Press(const Jettison::Input::InputSystem &input, Rml::Context &context) const
{
	for (const PadKey &each : m_keys)
		if (input.WasPressedThisFrame(each.action))
		{
			context.ProcessKeyDown(each.key, each.modifiers);
			context.ProcessKeyUp(each.key, each.modifiers);
		}
	return input.WasPressedThisFrame(m_close);
}
} // namespace Manifest::Client
