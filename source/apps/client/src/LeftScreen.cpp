#include <manifest/client/LeftScreen.h>

#include <cmath>

#include <manifest/client/HelmReadout.h>

namespace Manifest::Client
{
namespace
{
// The height, in metres, a ship low over what is below it is far off again from.
constexpr double kFarAgainMetres = kLowMetres + 3.0;

// The figure from which tenths are left off, and how many of them there are in one.
constexpr double kWholeFrom = 10.0;
constexpr double kTenths = 10.0;

// Whether a rate shown goes the other way: not one that reads 0.0.
bool Away(double rate, const ScreenFigure &shown)
{
	return rate < 0.0 && shown.value > 0.0;
}
} // namespace


ScreenFigure FigureOf(double value)
{
	const double size = std::abs(value);
	const double tenths = std::round(size * kTenths) / kTenths;
	return tenths < kWholeFrom ? ScreenFigure{tenths, 1} : ScreenFigure{std::round(size), 0};
}


LeftReadings ReadLeftScreen(const HelmReadout &readout, const LeftReadings &last)
{
	LeftReadings shown;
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

	// The soonest to end the flight first.
	if (readout.hard)
		shown.warning = "hard";
	else if (readout.oxygenLow)
		shown.warning = "oxygen";
	else if (readout.massLow)
		shown.warning = "mass";
	else if (readout.pelletsLow)
		shown.warning = "pellets";
	return shown;
}
} // namespace Manifest::Client
