#include <manifest/client/HelmSettings.h>

#include "ClientLog.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <format>
#include <optional>
#include <string>

#include <jettison/core/Config.h>
#include <jettison/core/Text.h>

namespace Manifest::Client
{
namespace
{
// A number setting: its key's last segment, its field, its bounds and how many of a press's steps are
// in one: hundredths, a ramp's seconds tenths.
// The ramp from a quarter of a second, a twitch, to ten, a liner's; the scales from a tenth, fine
// work at a berth, to double; the dead zone to half a stick's travel; the curve from linear to cubed.
struct Range
{
	std::string_view name;
	double HelmSettings::*field;
	double least;
	double most;
	double steps;
};

constexpr std::array kRanges{
    Range{"rampSeconds", &HelmSettings::rampSeconds, 0.25, 10.0, 10.0},
    Range{"rotationScale", &HelmSettings::rotationScale, 0.1, 2.0, 100.0},
    Range{"thrustScale", &HelmSettings::thrustScale, 0.1, 2.0, 100.0},
    Range{"deadZone", &HelmSettings::deadZone, 0.0, 0.5, 100.0},
    Range{"curve", &HelmSettings::curve, 1.0, 3.0, 100.0}};

struct Switch
{
	std::string_view name;
	bool HelmSettings::*field;
};

constexpr std::array kSwitches{
    Switch{"hud", &HelmSettings::hud}, Switch{"lamps", &HelmSettings::lamps},
    Switch{"invertPitch", &HelmSettings::invertPitch},
    Switch{"invertThrottle", &HelmSettings::invertThrottle}};

// The throttle's mode, by its key and its two values.
constexpr std::string_view kThrottle = "throttle";
constexpr std::string_view kHeld = "held";
constexpr std::string_view kAbsolute = "absolute";

// A cabin's screen that turns itself.
constexpr std::string_view kAutomatic = "auto";

std::string Key(std::string_view name)
{
	return std::format("helm.{}", name);
}


std::string ScreenKey(std::string_view place)
{
	return Key(std::format("screens.{}", place));
}


void Warn(std::string_view key, std::string_view why)
{
	Jettison::Core::Log(
	    Jettison::Core::Severity::Warning, kClient, "The setting {} {}: its default is used", key, why);
}
} // namespace


HelmSettings ReadHelmSettings(const Jettison::Core::Config &config)
{
	HelmSettings settings;

	// The config warns of a value not of the type asked for itself.
	for (const Range &range : kRanges)
		if (const std::optional<double> value = config.GetNumber(Key(range.name)))
		{
			if (*value >= range.least && *value <= range.most)
				settings.*range.field = *value;
			else
				Warn(
				    Key(range.name),
				    std::format("is {}, outside {} to {}", *value, range.least, range.most));
		}
	for (const Switch &each : kSwitches)
		if (const std::optional<bool> value = config.GetBool(Key(each.name)))
			settings.*each.field = *value;
	if (const std::optional<std::string> mode = config.GetString(Key(kThrottle)))
	{
		if (*mode == kHeld || *mode == kAbsolute)
			settings.absoluteThrottle = *mode == kAbsolute;
		else
			Warn(Key(kThrottle), std::format("is {}, neither {} nor {}", *mode, kHeld, kAbsolute));
	}
	for (std::size_t place = 0; place < kCabinPlaces.size(); ++place)
		if (const std::optional<std::string> page = config.GetString(ScreenKey(kCabinPlaces[place])))
		{
			settings.screens[place] = FindPage(*page);
			if (!settings.screens[place] && *page != kAutomatic)
				Warn(ScreenKey(kCabinPlaces[place]), std::format("is {}, no page", *page));
		}
	return settings;
}


void WriteHelmSettings(Jettison::Core::Config &config, const HelmSettings &settings)
{
	for (const Range &range : kRanges)
		config.SetNumber(Key(range.name), settings.*range.field);
	for (const Switch &each : kSwitches)
		config.Set(Key(each.name), settings.*each.field ? "true" : "false");
	config.Set(Key(kThrottle), std::string{settings.absoluteThrottle ? kAbsolute : kHeld});
	for (std::size_t place = 0; place < kCabinPlaces.size(); ++place)
	{
		const std::optional<CabinPage> page = settings.screens[place];
		config.Set(ScreenKey(kCabinPlaces[place]), std::string{page ? NameOf(*page) : kAutomatic});
	}
}


bool AdjustHelmSetting(HelmSettings &settings, std::string_view name, int direction)
{
	if (name == kThrottle)
	{
		settings.absoluteThrottle = !settings.absoluteThrottle;
		return true;
	}
	if (const auto each = std::ranges::find(kSwitches, name, &Switch::name); each != kSwitches.end())
	{
		settings.*each->field = !(settings.*each->field);
		return true;
	}
	const auto range = std::ranges::find(kRanges, name, &Range::name);
	if (range == kRanges.end())
		return false;

	// On the steps' grid, so hundredths added up stay hundredths.
	double &value = settings.*range->field;
	const double step = std::round(value * range->steps) + (direction > 0 ? 1.0 : -1.0);
	value = std::clamp(step / range->steps, range->least, range->most);
	return true;
}


bool TypeHelmSetting(HelmSettings &settings, std::string_view name, std::string_view typed)
{
	const auto range = std::ranges::find(kRanges, name, &Range::name);
	if (range == kRanges.end())
		return false;

	// French and German write a decimal comma.
	std::string text{typed};
	std::ranges::replace(text, ',', '.');
	const std::optional<double> value = Jettison::Core::ParseNumber<double>(text);
	if (!value || !std::isfinite(*value))
		return false;
	settings.*range->field = std::clamp(*value, range->least, range->most);
	return true;
}
} // namespace Manifest::Client
