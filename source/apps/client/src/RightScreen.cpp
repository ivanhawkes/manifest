#include <manifest/client/RightScreen.h>

#include <cmath>

#include <manifest/client/HelmReadout.h>

namespace Manifest::Client
{
namespace
{
// How near its berth a ship is landing on it, in metres, and how far off it no longer is.
constexpr double kLandingMetres = 50.0;
constexpr double kFlightAgainMetres = 60.0;

constexpr double kMetresPerKilometre = 1000.0;

// How far over or under the ship its mark is for the side it lies to to be noise.
constexpr std::int64_t kSteepDegrees = 80;

// What the reaction mass is told to, in kilograms: a burn is not to draw the screen again each frame.
constexpr std::int64_t kMassStep = 10;

ScreenLimit LimitOf(const ClampReading &reading)
{
	return {FigureOf(reading.value), reading.limit, reading.met};
}
} // namespace


RightReadings ReadRightScreen(const HelmReadout &readout, const RightReadings &last)
{
	RightReadings shown;
	shown.berth = readout.berth;
	if (readout.berth && !readout.flown)
		shown.stage = "docked";
	else if (
	    readout.berth &&
	    readout.distance < (last.stage == "landing" ? kFlightAgainMetres : kLandingMetres))
		shown.stage = "landing";
	else
		shown.stage = "flight";

	if (shown.stage != "docked")
	{
		const double distance = readout.berth ? readout.distance : readout.stationDistance;
		shown.kilometres = distance >= kMetresPerKilometre;
		shown.distance = FigureOf(shown.kilometres ? distance / kMetresPerKilometre : distance);
	}
	if (shown.stage == "landing")
	{
		shown.across = LimitOf(readout.across);
		shown.height = LimitOf(readout.height);
		shown.top = LimitOf(readout.top);
		shown.nose = LimitOf(readout.nose);
		shown.closing = LimitOf(readout.closing);
	}
	else
	{
		shown.reactionMass = readout.reactionMass / kMassStep * kMassStep;
		shown.pellets = readout.pellets;
		shown.airDays = FigureOf(readout.oxygenDays);
		shown.massLow = readout.massLow;
		shown.pelletsLow = readout.pelletsLow;
		shown.airLow = readout.oxygenLow;
	}
	if (shown.stage == "flight")
	{
		const std::int64_t aside = readout.berth ? readout.bearing : readout.stationBearing;
		const std::int64_t rise = readout.berth ? readout.elevation : readout.stationElevation;
		shown.rise = std::abs(rise);
		shown.steep = shown.rise >= kSteepDegrees;
		shown.aside = shown.steep ? 0 : std::abs(aside);
		shown.left = !shown.steep && aside < 0;
		shown.down = rise < 0;
		shown.throttle = readout.throttle;
	}

	// The left screen names a store that is low; here its row is marked.
	if (readout.hard)
	{
		shown.warning = "hard";
		shown.descent = FigureOf(readout.descent);
	}
	else if (readout.contact)
	{
		shown.warning = "damage";
		shown.credits = readout.contactBill;
	}
	else if (readout.owed > 0)
	{
		shown.warning = "owed";
		shown.credits = readout.owed;
	}
	else if (readout.repairs > 0)
	{
		shown.warning = "damage";
		shown.credits = readout.repairs;
	}
	else if (readout.autoDocking)
		shown.warning = "docks";
	else if (!readout.assist)
		shown.warning = "assist";
	return shown;
}
} // namespace Manifest::Client
