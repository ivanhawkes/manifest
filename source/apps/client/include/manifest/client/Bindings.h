#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <jettison/input/Actions.h>
#include <jettison/input/InputCode.h>

#include <manifest/client/HelmSettings.h>

namespace Manifest::Client
{
// The controls screen's table of what each control is on, and the player's changes to it
// (docs/client.md, "The helm"), over the input system's bindings, which hold them.

// The table's columns, each one kind of device's inputs.
enum class InputColumn : std::uint8_t
{
	Keyboard,
	Gamepad,
	Joystick
};

// A row: one thing the player does, a button action or one way of an axis action.
struct PlayerControl
{
	// Its row's id on the screen, and its name's key in the string tables, under
	// manifest.controls.action. (but see ControlName).
	std::string_view id;
	std::string_view context;
	std::string_view action;

	// The way of an axis action the row is for, 1 or -1; 0 for a button action.
	int direction{0};
};

// Every row, in the table's order.
std::span<const PlayerControl> Controls();

// The row of the id, or null.
const PlayerControl *FindControl(std::string_view id);

// The last part of the key of the row's name: its id, but the nose's two ways change places while the
// pitch is inverted, since the setting turns over what the bindings ask.
std::string_view ControlName(const PlayerControl &control, const HelmSettings &settings);

// The column an input is listed in; none for the mouse's.
std::optional<InputColumn> ColumnOf(Jettison::Input::InputCode input);

// Whether the input moves both ways from a centre: a stick's or a joystick's axis, not a trigger.
bool IsTwoWay(Jettison::Input::InputCode input);

// The column's inputs the control is on, each with the way it is pushed for it.
std::vector<Jettison::Input::HeardInput> InputsOf(
    const Jettison::Input::InputSystem &input, const PlayerControl &control, InputColumn column);

// Whether the control's cell in the column can be put on the input: one of the column's device, and
// not a two-way axis for a button action, which either way would press. Never Escape, which cancels.
bool Takes(const PlayerControl &control, InputColumn column, const Jettison::Input::HeardInput &heard);

// The control put on the input in place of its column's others. A key, button or trigger leaves the
// axis's other way on the keys, buttons and triggers it had there; a two-way axis takes both ways,
// signed so that the way it was pushed is the control's. The input is taken off every other control,
// and the controls that lost it are returned.
std::vector<const PlayerControl *> AssignInput(
    Jettison::Input::InputSystem &input, const PlayerControl &control,
    const Jettison::Input::HeardInput &heard);

// The control's action back on its defaults, an axis's two ways together, which are taken off every
// other control: those that lost one are returned.
std::vector<const PlayerControl *> ResetControl(
    Jettison::Input::InputSystem &input, const PlayerControl &control);

void ResetControls(Jettison::Input::InputSystem &input);

// A row as the screen shows it, in the player's words. While one of its cells listens, that cell asks
// for an input; its note names what the last change took its input from.
struct BindingRow
{
	std::string id;
	std::string name;
	std::string keyboard;
	std::string gamepad;
	std::string joystick;
	std::string note;
	bool listening{false};

	bool operator==(const BindingRow &) const = default;
};

struct BindingScreen
{
	std::vector<BindingRow> rows;

	bool operator==(const BindingScreen &) const = default;
};
} // namespace Manifest::Client
