#pragma once

#include <string>
#include <vector>

#include <RmlUi/Core/Input.h>

#include <jettison/input/Actions.h>

namespace Rml
{
class Context;
}

namespace Manifest::Client
{
// A gamepad's way about a panel over the frame's whole width: the d-pad and left stick, A and the
// bumpers press the document's own keys, the arrows, Enter and Tab, and B closes it.
class PadKeys
{
  public:
	// The actions, <context>_up and the rest, in an input context of the panel's.
	void Define(Jettison::Input::InputSystem &input, const std::string &context);

	// This frame's presses sent to the documents. True to close the panel.
	bool Press(const Jettison::Input::InputSystem &input, Rml::Context &context) const;

  private:
	struct PadKey
	{
		Jettison::Input::ActionId action;
		Rml::Input::KeyIdentifier key{Rml::Input::KI_UNKNOWN};
		int modifiers{0};
	};
	std::vector<PadKey> m_keys;
	Jettison::Input::ActionId m_close;
};
} // namespace Manifest::Client
