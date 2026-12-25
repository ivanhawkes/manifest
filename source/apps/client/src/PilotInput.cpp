#include <manifest/client/PilotInput.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>

#include <jettison/input/InputCode.h>

namespace Manifest::Client
{
namespace
{
using Jettison::Input::ActionType;
using Jettison::Input::Binding;

// A HOTAS's raw axes and buttons on the first joystick, as GLFW numbers them: the stick's X and Y, the
// throttle and the twist.
constexpr std::uint8_t kHotas = 0;
constexpr std::int32_t kStickX = 0;
constexpr std::int32_t kStickY = 1;
constexpr std::int32_t kThrottle = 2;
constexpr std::int32_t kTwist = 3;
constexpr std::int32_t kAssistButton = 1;
constexpr std::int32_t kViewButton = 2;
constexpr std::int32_t kDockButton = 3;
constexpr std::int32_t kFirstScreenButton = 4;
constexpr std::int32_t kLampsButton = 7;
constexpr std::int32_t kGearButton = 8;

// Pushed forward, a stick or a throttle reads negative, so what asks for more of a demand when pushed
// forward scales it by this.
constexpr float kForwardScale = -1.0f;
} // namespace


PilotInput::PilotInput(Jettison::Input::InputSystem &input)
{
	namespace Gamepad = Jettison::Input::Gamepad;
	using Jettison::Input::Joysticks::Axis;
	using Jettison::Input::Joysticks::Button;
	using Jettison::Input::Keys::Character;
	using Jettison::Input::Keys::Down;
	using Jettison::Input::Keys::Left;
	using Jettison::Input::Keys::Right;
	using Jettison::Input::Keys::Up;
	m_ramp = input.DefineAction("throttle_ramp", ActionType::Axis);
	m_throttle = input.DefineAction("throttle", ActionType::Axis);
	m_stepUp = input.DefineAction("throttle_step_up", ActionType::Button);
	m_stepDown = input.DefineAction("throttle_step_down", ActionType::Button);
	m_zero = input.DefineAction("throttle_zero", ActionType::Button);
	m_strafe = input.DefineAction("strafe", ActionType::Axis);
	m_lift = input.DefineAction("lift", ActionType::Axis);
	m_pitch = input.DefineAction("pitch", ActionType::Axis);
	m_yaw = input.DefineAction("yaw", ActionType::Axis);
	m_roll = input.DefineAction("roll", ActionType::Axis);
	m_assist = input.DefineAction("helm_assist", ActionType::Button);
	m_view = input.DefineAction("helm_view", ActionType::Button);
	m_dock = input.DefineAction("helm_dock", ActionType::Button);
	m_hud = input.DefineAction("helm_hud", ActionType::Button);
	for (std::size_t place = 0; place < kCabinPlaces.size(); ++place)
		m_screens[place] =
		    input.DefineAction(std::format("helm_screen_{}", kCabinPlaces[place]), ActionType::Button);
	m_lamps = input.DefineAction("helm_lamps", ActionType::Button);
	m_gear = input.DefineAction("helm_gear", ActionType::Button);
	const std::string context{kContext};
	input.DefineContext(context);

	// The dead zone and the curve are the settings', applied as the actions are read.
	input.Bind(context, m_ramp, {Character('w'), Character('s')});
	input.Bind(context, m_ramp, {Gamepad::RightTrigger, Gamepad::LeftTrigger});
	input.Bind(context, m_throttle, {Axis(kHotas, kThrottle), {}, kForwardScale});
	input.Bind(context, m_stepUp, Binding{Gamepad::DpadUp});
	input.Bind(context, m_stepDown, Binding{Gamepad::DpadDown});
	input.Bind(context, m_zero, Binding{Character('x')});
	input.Bind(context, m_zero, Binding{Gamepad::DpadLeft});
	input.Bind(context, m_strafe, {Character('d'), Character('a')});
	input.Bind(context, m_strafe, {Gamepad::RightBumper, Gamepad::LeftBumper});
	input.Bind(context, m_lift, {Character('r'), Character('f')});
	input.Bind(context, m_lift, {Gamepad::RightY, {}, kForwardScale});
	input.Bind(context, m_pitch, {Down, Up});
	input.Bind(context, m_pitch, {Gamepad::LeftY});
	input.Bind(context, m_pitch, {Axis(kHotas, kStickY)});
	input.Bind(context, m_yaw, {Left, Right});
	input.Bind(context, m_yaw, {Gamepad::RightX, {}, -1.0f});
	input.Bind(context, m_yaw, {Axis(kHotas, kTwist), {}, -1.0f});
	input.Bind(context, m_roll, {Character('q'), Character('e')});
	input.Bind(context, m_roll, {Gamepad::LeftX, {}, -1.0f});
	input.Bind(context, m_roll, {Axis(kHotas, kStickX), {}, -1.0f});
	input.Bind(context, m_assist, Binding{Character('z')});
	input.Bind(context, m_assist, Binding{Gamepad::Y});
	input.Bind(context, m_assist, Binding{Button(kHotas, kAssistButton)});
	input.Bind(context, m_view, Binding{Character('v')});
	input.Bind(context, m_view, Binding{Gamepad::Back});
	input.Bind(context, m_view, Binding{Button(kHotas, kViewButton)});
	input.Bind(context, m_dock, Binding{Character('g')});
	input.Bind(context, m_dock, Binding{Gamepad::X});
	input.Bind(context, m_dock, Binding{Button(kHotas, kDockButton)});
	input.Bind(context, m_hud, Binding{Character('h')});
	constexpr std::array kScreenKeys{Character('1'), Character('2'), Character('3')};
	constexpr std::array kScreenPads{Gamepad::A, Gamepad::DpadRight, Gamepad::B};
	for (std::size_t place = 0; place < kCabinPlaces.size(); ++place)
	{
		const Jettison::Input::ActionId action = m_screens[place];
		input.Bind(context, action, Binding{kScreenKeys[place]});
		input.Bind(context, action, Binding{kScreenPads[place]});
		input.Bind(
		    context, action,
		    Binding{Button(kHotas, kFirstScreenButton + static_cast<std::int32_t>(place))});
	}

	input.Bind(context, m_lamps, Binding{Character('t')});
	input.Bind(context, m_lamps, Binding{Button(kHotas, kLampsButton)});

	// The one button of a gamepad that nothing else has.
	input.Bind(context, m_gear, Binding{Character('n')});
	input.Bind(context, m_gear, Binding{Gamepad::Guide});
	input.Bind(context, m_gear, Binding{Button(kHotas, kGearButton)});
}


Jettison::Physics::FlightControls PilotInput::Read(
    const Jettison::Input::InputSystem &input, double seconds)
{
	const auto shaped = [&](Jettison::Input::ActionId action)
	{ return Shape(input.Axis(action), m_settings); };
	const auto thrust = static_cast<float>(m_settings.thrustScale);
	const auto rotation = static_cast<float>(m_settings.rotationScale);
	const float pitch = m_settings.invertPitch ? -shaped(m_pitch) : shaped(m_pitch);
	Jettison::Physics::FlightControls controls;

	// Ahead is the ship's -Z.
	controls.linear = {
	    shaped(m_strafe) * thrust, shaped(m_lift) * thrust, -MoveThrottle(input, seconds)};
	controls.angular = glm::vec3{pitch, shaped(m_yaw), shaped(m_roll)} * rotation;
	return controls;
}


bool PilotInput::TakesBack(const Jettison::Input::InputSystem &input) const
{
	return std::ranges::any_of(
	    std::array{m_strafe, m_lift, m_pitch, m_yaw, m_roll}, [&](Jettison::Input::ActionId action)
	    { return std::abs(input.Axis(action)) > kTakeBackShare; });
}


void PilotInput::ResetThrottle()
{
	m_setpoint = 0.0f;
	m_detent = false;
}


float PilotInput::MoveThrottle(const Jettison::Input::InputSystem &input, double seconds)
{
	if (m_settings.absoluteThrottle)
	{
		const float reading = Shape(input.Axis(m_throttle), m_settings);
		m_setpoint = m_settings.invertThrottle ? -reading : reading;
		return m_setpoint;
	}

	// A step goes to the next quarter past the setpoint, a hair's slack so one on a quarter moves.
	constexpr float kSlack = 1e-4f;
	if (input.WasPressedThisFrame(m_stepUp))
		m_setpoint =
		    std::min((std::floor(m_setpoint / kThrottleStep + kSlack) + 1.0f) * kThrottleStep, 1.0f);
	if (input.WasPressedThisFrame(m_stepDown))
		m_setpoint =
		    std::max((std::ceil(m_setpoint / kThrottleStep - kSlack) - 1.0f) * kThrottleStep, -1.0f);
	if (input.WasPressedThisFrame(m_zero))
		m_setpoint = 0.0f;

	const float rate = Shape(input.Axis(m_ramp), m_settings);
	if (rate == 0.0f)
	{
		m_detent = false;
		return m_setpoint;
	}
	if (m_detent)
		return m_setpoint;
	const float moved = std::clamp(
	    m_setpoint + rate * static_cast<float>(seconds / m_settings.rampSeconds), -1.0f, 1.0f);
	const bool crossed =
	    m_setpoint != 0.0f && (moved == 0.0f || std::signbit(moved) != std::signbit(m_setpoint));
	m_setpoint = crossed ? 0.0f : moved;
	m_detent = crossed;
	return m_setpoint;
}


float Shape(float reading, const HelmSettings &settings)
{
	const auto deadZone = static_cast<float>(settings.deadZone);
	const float size = std::min(std::abs(reading), 1.0f);
	if (size <= deadZone)
		return 0.0f;
	return std::copysign(
	    std::pow((size - deadZone) / (1.0f - deadZone), static_cast<float>(settings.curve)), reading);
}


Manifest::Travel::Fly Quantise(const Jettison::Physics::FlightControls &controls)
{
	Manifest::Travel::Fly fly;
	fly.linear = Manifest::Travel::InSteps(controls.linear);
	fly.angular = Manifest::Travel::InSteps(controls.angular);
	fly.assist = controls.assist;
	return fly;
}
} // namespace Manifest::Client
