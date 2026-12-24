#pragma once

#include <cstdint>
#include <string>

#include <manifest/client/LeftScreen.h>

namespace Manifest::Client
{
struct HelmReadout;

// One of the clamp's limits as the right screen shows it: the figure, the limit and whether it is met.
struct ScreenLimit
{
	ScreenFigure value;
	double limit{0.0};
	bool met{false};

	bool operator==(const ScreenLimit &) const = default;
};

// What the cockpit's right screen shows (docs/client.md, "The right screen"), which the left does not.
// By its stage, "docked", "flight" or "landing": in flight, what the ship makes for, its berth or with
// none the station, how far off it is, in kilometres from one, and the degrees to turn to it, to a side
// and up or down, no side to one straight over or under it (steep), with the throttle; docked or in
// flight, its stores, reaction mass to ten kilograms; and over its berth, landing, the clamp's five
// limits. And a line with its figures: hard (a landing too fast), damage, owed, docks (they fly the
// ship) or assist (it is off), the most pressing first, empty for none.
struct RightReadings
{
	std::string stage;
	bool berth{false};
	ScreenFigure distance;
	bool kilometres{false};
	bool steep{false};
	std::int64_t aside{0};
	bool left{false};
	std::int64_t rise{0};
	bool down{false};
	std::int64_t throttle{0};

	ScreenLimit across;
	ScreenLimit height;
	ScreenLimit top;
	ScreenLimit nose;
	ScreenLimit closing;

	std::int64_t reactionMass{0};
	std::int64_t pellets{0};
	ScreenFigure airDays;
	bool massLow{false};
	bool pelletsLow{false};
	bool airLow{false};

	std::string warning;
	ScreenFigure descent;
	std::int64_t credits{0};

	bool operator==(const RightReadings &) const = default;
};

// The right screen's readings, of the same readout the HUD shows, after those it showed last: landing
// from kLandingMetres of the berth, and in flight again only from a little further.
RightReadings ReadRightScreen(const HelmReadout &readout, const RightReadings &last);
} // namespace Manifest::Client
