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

// The client's own action beside the shell's, in the shell's context, which opens and closes the skill
// trees' window at the helm too: K, or a gamepad's Start, which nothing else has. The shell's actions
// are defined before it.
inline constexpr std::string_view kSkillTreesAction = "skill_trees";

Jettison::Input::ActionId DefineSkillTrees(Jettison::Input::InputSystem &input);

// And the one that opens and closes the galaxy panel, likewise: M, or a gamepad's left stick pressed.
inline constexpr std::string_view kGalaxyMapAction = "galaxy_map";

Jettison::Input::ActionId DefineGalaxyMap(Jettison::Input::InputSystem &input);

// And the one that opens and closes the fleet screen: O, or a gamepad's right stick pressed.
inline constexpr std::string_view kFleetAction = "fleet";

Jettison::Input::ActionId DefineFleet(Jettison::Input::InputSystem &input);

// The table's columns, each one kind of device's inputs.
enum class InputColumn : std::uint8_t
{
	Keyboard,
	Gamepad,
	Joystick
};

// What a row's control works, and the heading it is under.
enum class ControlGroup : std::uint8_t
{
	Helm,
	Camera,
	Game
};

// A row: one thing the player does, a button action or one way of an axis action.
struct PlayerControl
{
	// Its row's id on the screen, and its name's key in the string tables, under
	// manifest.controls.action. (but see ControlName).
	std::string_view id;
	ControlGroup group{ControlGroup::Helm};
	std::string_view action;

	// The way of an axis action the row is for, 1 or -1; 0 for a button action.
	int direction{0};

	// Which of a vector action's axes the row is for; 0 for any other.
	std::uint8_t component{0};

	// Bound in the console's context as well as the shell's, so it works while the console is open.
	bool inConsole{false};
};

// Every row, in the table's order.
std::span<const PlayerControl> Controls();

// The contexts the control's action is bound in, every change made in each: the pilot's, or the shell's
// and for some the console's.
std::span<const std::string_view> ContextsOf(const PlayerControl &control);

// Whether two controls may be on one input: one of the helm's and one of the free camera's. While the
// helm is held its context takes the input and the camera flies the ship's views, and while it is not
// the helm reads nothing, so only one ever acts. Any other two would both act, or one hide the other.
bool MayShare(const PlayerControl &one, const PlayerControl &other);

// The row of the id, or null.
const PlayerControl *FindControl(std::string_view id);

// The last part of the key of the row's name: its id, but the nose's two ways change places while the
// pitch is inverted, since the setting turns over what the bindings ask.
std::string_view ControlName(const PlayerControl &control, const HelmSettings &settings);

// The column an input is listed in; none for the mouse's.
std::optional<InputColumn> ColumnOf(Jettison::Input::InputCode input);

// The column's inputs the control is on, each with the way it is pushed for it.
std::vector<Jettison::Input::HeardInput> InputsOf(
    const Jettison::Input::InputSystem &input, const PlayerControl &control, InputColumn column);

// Whether the control's cell in the column can be put on the input: one of the column's device, and
// not a two-way axis for a button action, which either way would press. Never Escape, which cancels.
bool Takes(const PlayerControl &control, InputColumn column, const Jettison::Input::HeardInput &heard);

// The control put on the input in place of its column's others. A key, button or trigger leaves the
// axis's other way on the keys, buttons and triggers it had there; a two-way axis takes both ways,
// signed so that the way it was pushed is the control's. The input is taken off every other control
// it may not be shared with (MayShare), and the controls that lost it are returned.
std::vector<const PlayerControl *> AssignInput(
    Jettison::Input::InputSystem &input, const PlayerControl &control,
    const Jettison::Input::HeardInput &heard);

// The control back on its defaults, an axis's two ways together, which are taken off every other
// control they may not be shared with: those that lost one are returned.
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

struct BindingGroup
{
	std::string name;
	std::vector<BindingRow> rows;

	bool operator==(const BindingGroup &) const = default;
};

struct BindingScreen
{
	std::vector<BindingGroup> groups;

	bool operator==(const BindingScreen &) const = default;
};
} // namespace Manifest::Client
