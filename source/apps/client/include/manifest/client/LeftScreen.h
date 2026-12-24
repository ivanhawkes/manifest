#pragma once

#include <cstdint>
#include <string>

namespace Manifest::Client
{
struct HelmReadout;

// A figure as the cockpit's left screen shows it: in tenths below ten and whole from there, with how
// many digits that is after the point, so the screen is drawn again only as what can be read of it
// changes.
struct ScreenFigure
{
	double value{0.0};
	std::int64_t digits{1};

	bool operator==(const ScreenFigure &) const = default;
};

// The figure a value reads as, its sign left out.
ScreenFigure FigureOf(double value);

// What the cockpit's left screen shows (docs/client.md, "The left screen"): far off, the ship's speed
// against its station and how fast its berth, or with none the station, nears or, opening, draws away;
// low over what is below it, its height and how fast it comes down or, rising, goes up. And the one
// warning that matters most: hard, oxygen, mass or pellets, empty for none.
struct LeftReadings
{
	bool low{false};
	ScreenFigure speed;
	ScreenFigure closing;
	bool opening{false};
	ScreenFigure height;
	ScreenFigure sinking;
	bool rising{false};
	std::string warning;

	bool operator==(const LeftReadings &) const = default;
};

// The left screen's readings, of the same readout the HUD shows, after those it showed last: low from
// kLowMetres, and far off again only from a little above it, so a ship that hangs there does not turn
// the screen over and back.
LeftReadings ReadLeftScreen(const HelmReadout &readout, const LeftReadings &last);
} // namespace Manifest::Client
