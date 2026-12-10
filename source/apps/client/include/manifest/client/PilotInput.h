#pragma once

#include <string_view>

#include <jettison/input/Actions.h>
#include <jettison/physics/Flight.h>

#include <manifest/travel/Travel.h>

namespace Manifest::Client
{
// The pilot's controls as input actions (docs/client.md, "The helm"), in a context of their own that
// the client pushes with Shell::SetGameContext while the player holds a helm, so the keys that move
// the screens fly the ship instead. The retired space sample's, ported: defaults for a keyboard, a
// gamepad and a HOTAS, every one rebindable (Jettison::Input::InputSystem::Rebind) and saved in the
// player's settings, a HOTAS's joysticks named by their devices.
//
//   action        keyboard      gamepad              joystick 1, a HOTAS's stick
//   throttle      W / S         left stick Y         axis 2, the throttle
//   strafe        D / A         left stick X
//   lift          R / F         d-pad up / down
//   pitch         Down / Up     right stick Y        axis 1, the stick's Y
//   yaw           Left / Right  right stick X        axis 3, the twist or the rudder
//   roll          Q / E         bumpers              axis 0, the stick's X
//   helm_assist   Z             Y                    button 1
//   helm_view     V             back                 button 2
//
// A stick pushed forward reads negative in GLFW, so pushing it pitches the nose down, as it does in
// every flight game, and the keyboard's arrows do the same. HOTAS layouts vary by maker; these are
// the common one, and a HOTAS whose throttle is a joystick of its own is rebound to Joystick2.Axis2.
class PilotInput
{
  public:
	static constexpr std::string_view kContext = "helm";

	// Defines the actions and the context on the input system, with their defaults.
	explicit PilotInput(Jettison::Input::InputSystem &input);

	// The demands the actions make this frame, in the ship's axes as Jettison::Physics::FlightControls
	// has them; the assist is on and there is no reference, which are the caller's.
	Jettison::Physics::FlightControls Read(const Jettison::Input::InputSystem &input) const;

	bool AssistToggled(const Jettison::Input::InputSystem &input) const
	{
		return input.WasPressedThisFrame(m_assist);
	}

	bool ViewToggled(const Jettison::Input::InputSystem &input) const
	{
		return input.WasPressedThisFrame(m_view);
	}

  private:
	Jettison::Input::ActionId m_throttle;
	Jettison::Input::ActionId m_strafe;
	Jettison::Input::ActionId m_lift;
	Jettison::Input::ActionId m_pitch;
	Jettison::Input::ActionId m_yaw;
	Jettison::Input::ActionId m_roll;
	Jettison::Input::ActionId m_assist;
	Jettison::Input::ActionId m_view;
};

// The controls as the helm's Fly sends them: each demand in 127ths, -1 as -127, and the assist as it
// is, so a keyboard, a gamepad and a HOTAS that ask alike send alike. The ship and the reference
// venue are the model's to fill in.
Manifest::Travel::Fly Quantise(const Jettison::Physics::FlightControls &controls);
} // namespace Manifest::Client
