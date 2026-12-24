#pragma once

#include <string_view>

#include <manifest/client/CabinPages.h>

namespace Jettison::Core
{
class Config;
}

namespace Manifest::Client
{
// The player's helm controls (docs/client.md, "The helm"): what the controls screen sets, PilotInput
// flies by and the player's settings keep under helm.* (ReadHelmSettings, WriteHelmSettings). The
// throttle is held by default, a setpoint the ramp's inputs move at rampSeconds for its whole range;
// absolute, a throttle axis sets it, inverted with invertThrottle. A stick's reading is nothing inside
// deadZone and is raised to curve's power past it, then scaled: turns by rotationScale, strafe and
// lift by thrustScale. Whether the HUD is laid over the view, and whether the cabin's lamps are on; and
// the page each of the cabin's screens is on, kept as helm.screens.<place>, a page's name or auto.
struct HelmSettings
{
	bool hud{true};
	bool lamps{true};
	bool invertPitch{false};
	bool absoluteThrottle{false};
	bool invertThrottle{false};
	double rampSeconds{2.0};
	double rotationScale{1.0};
	double thrustScale{1.0};
	double deadZone{0.1};
	double curve{1.0};
	CabinChoice screens;

	bool operator==(const HelmSettings &) const = default;
};

// The helm's settings in the player's (Jettison::App::Shell::UserSettings), each named as its field
// under helm. (helm.throttle is held or absolute). One missing is its default; one not of its type, or
// outside its bounds, is its default with a warning.
HelmSettings ReadHelmSettings(const Jettison::Core::Config &config);

// The helm's settings put in the player's, which the shell then saves.
void WriteHelmSettings(Jettison::Core::Config &config, const HelmSettings &settings);

// The setting of the field's name a step up (direction above 0) or down, held within its bounds, or a
// switch turned over; throttle turns the throttle's mode. False for no setting of that name.
bool AdjustHelmSetting(HelmSettings &settings, std::string_view name, int direction);

// The number setting of the field's name as the player typed it, with a decimal point or comma, held
// within its bounds. False, changing nothing, for no such setting or what is not a number.
bool TypeHelmSetting(HelmSettings &settings, std::string_view name, std::string_view typed);
} // namespace Manifest::Client
