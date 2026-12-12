#pragma once

#include <filesystem>
#include <string_view>

namespace Manifest::Client
{
// The player's helm controls (docs/client.md, "The helm"): what the controls screen sets, PilotInput
// flies by and the player's settings keep under helm.* (ReadHelmSettings, WriteHelmSettings). The
// throttle is held by default, a setpoint the ramp's inputs move at rampSeconds for its whole range;
// absolute, a throttle axis sets it, inverted with invertThrottle. A stick's reading is nothing inside
// deadZone and is raised to curve's power past it, then scaled: turns by rotationScale, strafe and
// lift by thrustScale.
struct HelmSettings
{
	bool invertPitch{false};
	bool absoluteThrottle{false};
	bool invertThrottle{false};
	double rampSeconds{2.0};
	double rotationScale{1.0};
	double thrustScale{1.0};
	double deadZone{0.1};
	double curve{1.0};

	bool operator==(const HelmSettings &) const = default;
};

// The settings the file holds, each named as its field under helm. (helm.throttle is held or
// absolute). One missing is its default; one not of its type, or outside its bounds, is its default
// with a warning, as is every one of a file that does not read.
HelmSettings ReadHelmSettings(const std::filesystem::path &file);

// The settings written to the file, anything else it holds kept; a file that did not read is kept
// beside it as <file>.unread first. Throws std::runtime_error naming the file when it cannot be
// written.
void WriteHelmSettings(const std::filesystem::path &file, const HelmSettings &settings);

// The setting of the field's name a step up (direction above 0) or down, held within its bounds, or a
// switch turned over; throttle turns the throttle's mode. False for no setting of that name.
bool AdjustHelmSetting(HelmSettings &settings, std::string_view name, int direction);

// The number setting of the field's name as the player typed it, with a decimal point or comma, held
// within its bounds. False, changing nothing, for no such setting or what is not a number.
bool TypeHelmSetting(HelmSettings &settings, std::string_view name, std::string_view typed);
} // namespace Manifest::Client
