#include <manifest/client/CabinPages.h>

#include <algorithm>
#include <cmath>
#include <utility>

#include <manifest/client/HelmReadout.h>

namespace Manifest::Client
{
namespace
{
// The height, in metres, a ship low over what is below it is far off again from.
constexpr double kFarAgainMetres = kLowMetres + 3.0;

// How near its berth a ship is landing on it, in metres, and how far off it no longer is.
constexpr double kLandingMetres = 50.0;
constexpr double kFlightAgainMetres = 60.0;

constexpr double kMetresPerKilometre = 1000.0;

// How far over or under the ship its target is for the side it lies to to be noise.
constexpr std::int64_t kSteepDegrees = 80;

// What the reaction mass is told to, in kilograms, and the thrust and the heat, in percent: a burn is
// not to draw a screen again each frame.
constexpr std::int64_t kMassStep = 10;
constexpr std::int64_t kThrustStep = 2;

constexpr double kPercent = 100.0;

// The figure from which tenths are left off, and how many of them there are in one.
constexpr double kWholeFrom = 10.0;
constexpr double kTenths = 10.0;

constexpr std::string_view kDocked = "docked";
constexpr std::string_view kLanding = "landing";
constexpr std::string_view kFlight = "flight";

template <typename Named, std::size_t N>
std::optional<Named> Find(const std::array<std::string_view, N> &names, std::string_view name)
{
	const auto found = std::ranges::find(names, name);
	return found == names.end() ? std::nullopt
	                            : std::optional{static_cast<Named>(found - names.begin())};
}


// Whether a rate shown goes the other way: not one that reads 0.0.
bool Away(double rate, const ScreenFigure &shown)
{
	return rate < 0.0 && shown.value > 0.0;
}


ScreenLimit LimitOf(const ClampReading &reading)
{
	return {FigureOf(reading.value), reading.limit, reading.met};
}


std::int64_t Stepped(std::int64_t value, std::int64_t step)
{
	return value / step * step;
}


TargetReadings ReadTarget(const HelmReadout &readout, std::string_view stage)
{
	TargetReadings target;
	target.stage = stage;
	target.berth = readout.berth;
	if (stage == kDocked)
		return target;
	const double distance = readout.berth ? readout.distance : readout.stationDistance;
	target.kilometres = distance >= kMetresPerKilometre;
	target.distance = FigureOf(target.kilometres ? distance / kMetresPerKilometre : distance);
	if (stage == kLanding)
		return target;
	const std::int64_t aside = readout.berth ? readout.bearing : readout.stationBearing;
	const std::int64_t rise = readout.berth ? readout.elevation : readout.stationElevation;
	target.rise = std::abs(rise);
	target.steep = target.rise >= kSteepDegrees;
	target.aside = target.steep ? 0 : std::abs(aside);
	target.left = !target.steep && aside < 0;
	target.down = rise < 0;
	target.throttle = readout.throttle;
	return target;
}
} // namespace


std::string_view NameOf(CabinPlace place)
{
	return kCabinPlaces.at(static_cast<std::size_t>(place));
}


std::string_view NameOf(CabinPage page)
{
	return kCabinPages.at(static_cast<std::size_t>(page));
}


std::optional<CabinPlace> FindPlace(std::string_view name)
{
	return Find<CabinPlace>(kCabinPlaces, name);
}


std::optional<CabinPage> FindPage(std::string_view name)
{
	return Find<CabinPage>(kCabinPages, name);
}


std::optional<CabinPage> Pressed(std::optional<CabinPage> chosen, CabinPage page)
{
	return chosen == page ? std::nullopt : std::optional{page};
}


CabinPage NextButton(std::optional<CabinPage> chosen, CabinPage shown)
{
	if (!chosen)
		return shown == CabinPage::Flight ? CabinPage::Docking : CabinPage::Flight;
	const std::size_t next = static_cast<std::size_t>(*chosen) + 1;
	return next < kCabinPages.size() ? static_cast<CabinPage>(next) : *chosen;
}


std::string StageOf(const HelmReadout &readout, std::string_view last)
{
	if (readout.berth && !readout.flown)
		return std::string{kDocked};
	const double landing = last == kLanding ? kFlightAgainMetres : kLandingMetres;
	return std::string{readout.berth && readout.distance < landing ? kLanding : kFlight};
}


CabinPage AutomaticPage(CabinPlace place, std::string_view stage, bool nearStation)
{
	switch (place)
	{
		case CabinPlace::Left: return CabinPage::Flight;
		case CabinPlace::Centre: return nearStation ? CabinPage::Scope : CabinPage::Map;
		case CabinPlace::Right: return stage == kLanding ? CabinPage::Docking : CabinPage::Stores;
	}
	return CabinPage::Flight;
}


ScreenFigure FigureOf(double value)
{
	const double size = std::abs(value);
	const double tenths = std::round(size * kTenths) / kTenths;
	return tenths < kWholeFrom ? ScreenFigure{tenths, 1} : ScreenFigure{std::round(size), 0};
}


FlightReadings ReadFlight(const HelmReadout &readout, const FlightReadings &last)
{
	FlightReadings shown;
	shown.low = readout.over && (readout.low || (last.low && readout.above < kFarAgainMetres));
	if (shown.low)
	{
		shown.height = FigureOf(readout.above);
		shown.sinking = FigureOf(readout.sinking);
		shown.rising = Away(readout.sinking, shown.sinking);
	}
	else
	{
		shown.speed = FigureOf(readout.speed);
		shown.closing = FigureOf(readout.approach);
		shown.opening = Away(readout.approach, shown.closing);
	}
	return shown;
}


DockingReadings ReadDocking(const HelmReadout &readout, std::string_view stage)
{
	DockingReadings shown;
	shown.target = ReadTarget(readout, stage);
	if (stage == kLanding)
	{
		shown.across = LimitOf(readout.across);
		shown.height = LimitOf(readout.height);
		shown.top = LimitOf(readout.top);
		shown.nose = LimitOf(readout.nose);
		shown.match = LimitOf(readout.closing);
		shown.gear = readout.gear;
	}
	else if (stage == kFlight)
	{
		shown.speed = FigureOf(readout.speed);
		shown.closing = FigureOf(readout.approach);
		shown.opening = Away(readout.approach, shown.closing);
	}
	return shown;
}


ThrustReadings ReadThrust(const HelmReadout &readout)
{
	ThrustReadings shown;
	shown.ahead = Stepped(readout.thrustAhead, kThrustStep);
	shown.right = Stepped(readout.thrustRight, kThrustStep);
	shown.up = Stepped(readout.thrustUp, kThrustStep);
	shown.throttle = readout.throttle;
	shown.heat = Stepped(std::llround(readout.engineWarmth * kPercent), kThrustStep);
	shown.gravity = FigureOf(readout.gravity);
	shown.pressed = readout.pressed;
	shown.assist = readout.assist;
	return shown;
}


StoresReadings ReadStoresPage(const HelmReadout &readout, std::string_view stage)
{
	StoresReadings shown;
	shown.target = ReadTarget(readout, stage == kLanding ? kFlight : stage);
	shown.reactionMass = Stepped(readout.reactionMass, kMassStep);
	shown.pellets = readout.pellets;
	shown.airDays = FigureOf(readout.oxygenDays);
	shown.massLow = readout.massLow;
	shown.pelletsLow = readout.pelletsLow;
	shown.airLow = readout.oxygenLow;
	return shown;
}


std::vector<CabinWarning> ReadWarnings(const HelmReadout &readout)
{
	std::vector<CabinWarning> warnings;
	const auto warn = [&warnings](bool when, std::string_view name, std::int64_t credits = 0)
	{
		if (when)
			warnings.push_back({std::string{name}, {}, credits});
	};
	warn(readout.hard, "hard");
	if (readout.hard)
		warnings.back().descent = FigureOf(readout.descent);
	warn(readout.contact, "damage", readout.contactBill);
	warn(readout.gearWarning && !readout.autoDocking, "gear");
	warn(readout.oxygenLow, "oxygen");
	warn(readout.massLow, "mass");
	warn(readout.pelletsLow, "pellets");
	warn(readout.autoDocking, "docks");
	warn(!readout.assist && !readout.autoDocking, "assist");
	warn(readout.owed > 0, "owed", readout.owed);
	warn(readout.repairs > 0 && !readout.contact, "damage", readout.repairs);
	return warnings;
}


CabinWarning WarningAt(std::span<const CabinWarning> warnings, CabinPlace place, std::size_t turn)
{
	if (warnings.empty())
		return {};
	if (warnings.front().name == "hard")
		return warnings.front();
	const auto at = static_cast<std::size_t>(place);
	constexpr std::size_t kLast = kPlaces.size() - 1;
	if (at == kLast && warnings.size() > kPlaces.size())
		return warnings[kLast + turn % (warnings.size() - kLast)];
	return warnings[at % warnings.size()];
}
} // namespace Manifest::Client
