#pragma once

#include <array>
#include <cstddef>
#include <string_view>

#include <jettison/input/Actions.h>
#include <jettison/physics/Flight.h>

#include <manifest/client/CabinPages.h>
#include <manifest/client/HelmSettings.h>
#include <manifest/travel/Travel.h>

namespace Manifest::Client
{
// The pilot's controls as input actions (docs/client.md, "The helm"), in a context of their own that
// the client pushes with Shell::SetGameContext while the player holds a helm, so the keys that move
// the screens fly the ship instead. Defaults for a keyboard, a gamepad (GLFW's mapping: a PS5
// controller's Cross, Circle, Square and Triangle are A, B, X and Y, its Create button back) and a
// HOTAS, every one remapped on the controls screen (Bindings.h) and saved in the player's settings, a
// HOTAS's joysticks named by their devices.
//
//   action             keyboard      gamepad              joystick 1, a HOTAS's stick
//   throttle_ramp      W / S         R2 / L2              -
//   throttle           -             -                    axis 2, the throttle (absolute)
//   throttle_step_up   -             d-pad up             -
//   throttle_step_down -             d-pad down           -
//   throttle_zero      X             d-pad left           -
//   strafe             D / A         R1 / L1
//   lift               R / F         right stick Y
//   pitch              Down / Up     left stick Y         axis 1, the stick's Y
//   yaw                Left / Right  right stick X        axis 3, the twist or the rudder
//   roll               Q / E         left stick X         axis 0, the stick's X
//   helm_assist        Z             Y (Triangle)         button 1
//   helm_view          V             back (Create)        button 2
//   helm_dock          G             X (Square)           button 3
//   helm_hud           H             -                    -
//   helm_screen_left   1             A (Cross)            button 4
//   helm_screen_centre 2             d-pad right          button 5
//   helm_screen_right  3             B (Circle)           button 6
//   helm_lamps         T             -                    button 7
//   helm_gear          N             guide (PS)           button 8
//
// The throttle is held (HelmSettings): a setpoint the ramp moves at the depth it is pressed to, a
// trigger's whole travel from nothing to the full rate, which stays where it is left; or, absolute,
// the throttle axis's reading. A stick pushed forward reads negative in GLFW, so pushing it pitches
// the nose down, as it does in every flight game, unless the pitch is inverted, and the keyboard's
// arrows do the same. HOTAS layouts vary by maker; these are the common one, and a HOTAS whose
// throttle is a joystick of its own is rebound to Joystick2.Axis2.
class PilotInput
{
  public:
	static constexpr std::string_view kContext = "helm";

	// Defines the actions and the context on the input system, with their defaults.
	explicit PilotInput(Jettison::Input::InputSystem &input);

	// The demands the actions make this frame, seconds after the last, in the ship's axes as
	// Jettison::Physics::FlightControls has them, the held throttle moved by the time; the assist is
	// on and there is no reference, which are the caller's.
	Jettison::Physics::FlightControls Read(const Jettison::Input::InputSystem &input, double seconds);

	bool AssistToggled(const Jettison::Input::InputSystem &input) const
	{
		return input.WasPressedThisFrame(m_assist);
	}

	bool ViewToggled(const Jettison::Input::InputSystem &input) const
	{
		return input.WasPressedThisFrame(m_view);
	}

	bool DockToggled(const Jettison::Input::InputSystem &input) const
	{
		return input.WasPressedThisFrame(m_dock);
	}

	bool HudToggled(const Jettison::Input::InputSystem &input) const
	{
		return input.WasPressedThisFrame(m_hud);
	}

	// Whether the cabin's screen in the place is to be flipped to its next page.
	bool ScreenFlipped(const Jettison::Input::InputSystem &input, CabinPlace place) const
	{
		return input.WasPressedThisFrame(m_screens[static_cast<std::size_t>(place)]);
	}

	bool LampsToggled(const Jettison::Input::InputSystem &input) const
	{
		return input.WasPressedThisFrame(m_lamps);
	}

	bool GearToggled(const Jettison::Input::InputSystem &input) const
	{
		return input.WasPressedThisFrame(m_gear);
	}

	// Whether a turn, a strafe or a lift is asked for past kTakeBackShare of its travel: the pilot
	// taking the ship back from the docks.
	bool TakesBack(const Jettison::Input::InputSystem &input) const;

	// The throttle's setpoint, -1 full astern to 1 full ahead, and it put back to 0.
	float Throttle() const
	{
		return m_setpoint;
	}

	void ResetThrottle();

	const HelmSettings &Settings() const
	{
		return m_settings;
	}

	void SetSettings(const HelmSettings &settings)
	{
		m_settings = settings;
	}

	// How far a control is pushed, of its travel, to take the ship back from the docks: well past
	// what holding station or a correction asks.
	static constexpr float kTakeBackShare = 0.8f;

	// What the throttle's steps move it to, the next quarter up or down.
	static constexpr float kThrottleStep = 0.25f;

  private:
	// The setpoint the throttle's actions leave it at this frame.
	float MoveThrottle(const Jettison::Input::InputSystem &input, double seconds);

	Jettison::Input::ActionId m_ramp;
	Jettison::Input::ActionId m_throttle;
	Jettison::Input::ActionId m_stepUp;
	Jettison::Input::ActionId m_stepDown;
	Jettison::Input::ActionId m_zero;
	Jettison::Input::ActionId m_strafe;
	Jettison::Input::ActionId m_lift;
	Jettison::Input::ActionId m_pitch;
	Jettison::Input::ActionId m_yaw;
	Jettison::Input::ActionId m_roll;
	Jettison::Input::ActionId m_assist;
	Jettison::Input::ActionId m_view;
	Jettison::Input::ActionId m_dock;
	Jettison::Input::ActionId m_hud;
	std::array<Jettison::Input::ActionId, kCabinPlaces.size()> m_screens;
	Jettison::Input::ActionId m_lamps;
	Jettison::Input::ActionId m_gear;
	HelmSettings m_settings;

	// The held throttle, and whether a ramp that brought it to 0 holds it there until it is let go,
	// so a trigger held too long stops at 0 rather than running on into reverse.
	float m_setpoint{0.0f};
	bool m_detent{false};
};

// A control's reading shaped as the settings have it: nothing inside the dead zone, the rest started
// again from 0 at its edge and raised to the curve's power, its sign kept.
float Shape(float reading, const HelmSettings &settings);

// The controls as the helm's Fly sends them: each demand in 127ths, -1 as -127, and the assist as it
// is, so a keyboard, a gamepad and a HOTAS that ask alike send alike. The ship and the reference
// venue are the model's to fill in.
Manifest::Travel::Fly Quantise(const Jettison::Physics::FlightControls &controls);
} // namespace Manifest::Client
