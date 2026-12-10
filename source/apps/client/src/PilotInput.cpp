#include <manifest/client/PilotInput.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>

#include <jettison/input/InputCode.h>

namespace Manifest::Client
{
namespace
{
using Jettison::Input::ActionType;
using Jettison::Input::Binding;
using Jettison::Input::Device;
using Jettison::Input::InputCode;

// A stick's rest is rarely exactly zero, and a ship that creeps when let go is a ship that cannot hold
// station: the share of a stick's travel read as nothing, which the rest of it starts again from.
constexpr float kDeadZone = 0.08f;

// GLFW's gamepad axes and buttons (GLFW_GAMEPAD_AXIS_*, GLFW_GAMEPAD_BUTTON_*), which the input
// module takes by number.
constexpr std::int32_t kLeftX = 0;
constexpr std::int32_t kLeftY = 1;
constexpr std::int32_t kRightX = 2;
constexpr std::int32_t kRightY = 3;
constexpr std::int32_t kButtonY = 3;
constexpr std::int32_t kLeftBumper = 4;
constexpr std::int32_t kRightBumper = 5;
constexpr std::int32_t kBack = 6;
constexpr std::int32_t kDpadUp = 11;
constexpr std::int32_t kDpadDown = 13;

// A HOTAS's raw axes and buttons on the first joystick, as GLFW numbers them: the stick's X and Y, the
// throttle and the twist.
constexpr std::uint8_t kHotas = 0;
constexpr std::int32_t kStickX = 0;
constexpr std::int32_t kStickY = 1;
constexpr std::int32_t kThrottle = 2;
constexpr std::int32_t kTwist = 3;
constexpr std::int32_t kAssistButton = 1;
constexpr std::int32_t kViewButton = 2;

// Pushed forward, a stick or a throttle reads negative, so what asks for more of a demand when pushed
// forward scales it by this.
constexpr float kForwardScale = -1.0f;

InputCode Stick(std::int32_t axis)
{
	return {Device::GamepadAxis, axis};
}


InputCode Pad(std::int32_t button)
{
	return {Device::GamepadButton, button};
}
} // namespace


PilotInput::PilotInput(Jettison::Input::InputSystem &input)
{
	using Jettison::Input::Joysticks::Axis;
	using Jettison::Input::Joysticks::Button;
	using Jettison::Input::Keys::Character;
	using Jettison::Input::Keys::Down;
	using Jettison::Input::Keys::Left;
	using Jettison::Input::Keys::Right;
	using Jettison::Input::Keys::Up;
	m_throttle = input.DefineAction("throttle", ActionType::Axis);
	m_strafe = input.DefineAction("strafe", ActionType::Axis);
	m_lift = input.DefineAction("lift", ActionType::Axis);
	m_pitch = input.DefineAction("pitch", ActionType::Axis);
	m_yaw = input.DefineAction("yaw", ActionType::Axis);
	m_roll = input.DefineAction("roll", ActionType::Axis);
	m_assist = input.DefineAction("helm_assist", ActionType::Button);
	m_view = input.DefineAction("helm_view", ActionType::Button);
	const std::string context{kContext};
	input.DefineContext(context);

	input.Bind(context, m_throttle, {Character('w'), Character('s')});
	input.Bind(context, m_throttle, {Stick(kLeftY), {}, kForwardScale, kDeadZone});
	input.Bind(context, m_throttle, {Axis(kHotas, kThrottle), {}, kForwardScale, kDeadZone});
	input.Bind(context, m_strafe, {Character('d'), Character('a')});
	input.Bind(context, m_strafe, {Stick(kLeftX), {}, 1.0f, kDeadZone});
	input.Bind(context, m_lift, {Character('r'), Character('f')});
	input.Bind(context, m_lift, {Pad(kDpadUp), Pad(kDpadDown)});
	input.Bind(context, m_pitch, {Down, Up});
	input.Bind(context, m_pitch, {Stick(kRightY), {}, 1.0f, kDeadZone});
	input.Bind(context, m_pitch, {Axis(kHotas, kStickY), {}, 1.0f, kDeadZone});
	input.Bind(context, m_yaw, {Left, Right});
	input.Bind(context, m_yaw, {Stick(kRightX), {}, -1.0f, kDeadZone});
	input.Bind(context, m_yaw, {Axis(kHotas, kTwist), {}, -1.0f, kDeadZone});
	input.Bind(context, m_roll, {Character('q'), Character('e')});
	input.Bind(context, m_roll, {Pad(kLeftBumper), Pad(kRightBumper)});
	input.Bind(context, m_roll, {Axis(kHotas, kStickX), {}, -1.0f, kDeadZone});
	input.Bind(context, m_assist, Binding{Character('z')});
	input.Bind(context, m_assist, Binding{Pad(kButtonY)});
	input.Bind(context, m_assist, Binding{Button(kHotas, kAssistButton)});
	input.Bind(context, m_view, Binding{Character('v')});
	input.Bind(context, m_view, Binding{Pad(kBack)});
	input.Bind(context, m_view, Binding{Button(kHotas, kViewButton)});
}


Jettison::Physics::FlightControls PilotInput::Read(const Jettison::Input::InputSystem &input) const
{
	Jettison::Physics::FlightControls controls;

	// Ahead is the ship's -Z.
	controls.linear = {input.Axis(m_strafe), input.Axis(m_lift), -input.Axis(m_throttle)};
	controls.angular = {input.Axis(m_pitch), input.Axis(m_yaw), input.Axis(m_roll)};
	return controls;
}


Manifest::Travel::Fly Quantise(const Jettison::Physics::FlightControls &controls)
{
	constexpr float kFull = std::numeric_limits<std::int8_t>::max();
	const auto steps = [](const glm::vec3 &demand)
	{
		std::array<std::int8_t, 3> made{};
		for (glm::length_t axis = 0; axis < demand.length(); ++axis)
			made[static_cast<std::size_t>(axis)] =
			    static_cast<std::int8_t>(std::round(std::clamp(demand[axis], -1.0f, 1.0f) * kFull));
		return made;
	};
	Manifest::Travel::Fly fly;
	fly.linear = steps(controls.linear);
	fly.angular = steps(controls.angular);
	fly.assist = controls.assist;
	return fly;
}
} // namespace Manifest::Client
