#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Manifest::Client
{
struct HelmReadout;

// What the screens in a ship's cabin show (docs/client.md, "The cabin's screens"): each stands in a
// place of the dash and shows one page at a time, any of them. The names are those of a model's
// materials, of the settings and, a page's, of its document, ui/manifest/cabin-<page>.rml.
enum class CabinPlace : std::uint8_t
{
	Left,
	Centre,
	Right
};
inline constexpr std::array<std::string_view, 3> kCabinPlaces{"left", "centre", "right"};
inline constexpr std::array kPlaces{CabinPlace::Left, CabinPlace::Centre, CabinPlace::Right};

// In the order of a screen's buttons, and of what flips it to the next.
enum class CabinPage : std::uint8_t
{
	Flight,
	Docking,
	Thrust,
	Stores,
	Scope,
	Map
};
inline constexpr std::array<std::string_view, 6> kCabinPages{"flight", "docking", "thrust",
                                                             "stores", "scope",   "map"};

std::string_view NameOf(CabinPlace place);

std::string_view NameOf(CabinPage page);

std::optional<CabinPlace> FindPlace(std::string_view name);

std::optional<CabinPage> FindPage(std::string_view name);

// The page the player has turned each screen to, none for one left on automatic, which turns itself
// (AutomaticPage).
using CabinChoice = std::array<std::optional<CabinPage>, kCabinPlaces.size()>;

// What a press of the page's button leaves a screen on: the page or, pressed again on the page the
// player has it on, automatic.
std::optional<CabinPage> Pressed(std::optional<CabinPage> chosen, CabinPage page);

// Whose button the next-page input presses on a screen that shows a page: each in turn and, after the
// last, that one's again, which leaves the screen on automatic. From there it begins at the first page
// that the screen does not show already.
CabinPage NextButton(std::optional<CabinPage> chosen, CabinPage shown);

// How far a flight has come, as the pages tell it: docked; landing, from kLandingMetres of the berth
// held until a little further off again; or flight. The last is what this returned before.
std::string StageOf(const HelmReadout &readout, std::string_view last);

// The page an automatic screen shows: the left the flight; the centre the scope while the ship flies
// near its station (NearStation), else the map; and the right the stores, with the way to where the
// ship makes for, or the docking page once it is landing.
CabinPage AutomaticPage(CabinPlace place, std::string_view stage, bool nearStation);

// A figure as a screen shows it: in tenths below ten and whole from there, with how many digits that is
// after the point, so a screen is drawn again only as what can be read of it changes.
struct ScreenFigure
{
	double value{0.0};
	std::int64_t digits{1};

	bool operator==(const ScreenFigure &) const = default;
};

// The figure a value reads as, its sign left out.
ScreenFigure FigureOf(double value);

// One of the clamp's limits: the figure, the limit and whether it is met.
struct ScreenLimit
{
	ScreenFigure value;
	double limit{0.0};
	bool met{false};

	bool operator==(const ScreenLimit &) const = default;
};

// The flight page: far off, the ship's speed against its station and how fast its berth, or with none
// the station, nears or, opening, draws away; low over what is below it, its height and how fast it
// comes down or, rising, goes up.
struct FlightReadings
{
	bool low{false};
	ScreenFigure speed;
	ScreenFigure closing;
	bool opening{false};
	ScreenFigure height;
	ScreenFigure sinking;
	bool rising{false};

	bool operator==(const FlightReadings &) const = default;
};

// What the ship makes for, its berth or with none the station: how far off it is, in kilometres from
// one, and the degrees to turn to it, to a side and up or down, no side to one straight over or under
// it (steep), with the throttle.
struct TargetReadings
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

	bool operator==(const TargetReadings &) const = default;
};

// The docking page: the target, with the speed and how fast the ship nears it until it is landing, and
// from there the clamp's five limits and the landing gear.
struct DockingReadings
{
	TargetReadings target;
	ScreenFigure speed;
	ScreenFigure closing;
	bool opening{false};
	ScreenLimit across;
	ScreenLimit height;
	ScreenLimit top;
	ScreenLimit nose;
	ScreenLimit match;

	// HelmReadout::gear, while landing.
	std::string gear;

	bool operator==(const DockingReadings &) const = default;
};

// The thrust page, all in whole percent: what is fired to the ship's front, right and top, the other
// way below 0, the throttle asked for and the engines' heat; what the pilot feels of it, in g, and
// which way it presses them (HelmReadout::pressed); and whether the flight assist is on.
struct ThrustReadings
{
	std::int64_t ahead{0};
	std::int64_t right{0};
	std::int64_t up{0};
	std::int64_t throttle{0};
	std::int64_t heat{0};
	ScreenFigure gravity;
	std::string pressed;
	bool assist{true};

	bool operator==(const ThrustReadings &) const = default;
};

// The stores page: the target, and the ship's stores, its reaction mass to ten kilograms.
struct StoresReadings
{
	TargetReadings target;
	std::int64_t reactionMass{0};
	std::int64_t pellets{0};
	ScreenFigure airDays;
	bool massLow{false};
	bool pelletsLow{false};
	bool airLow{false};

	bool operator==(const StoresReadings &) const = default;
};

// The pages' readings, of the same readout the HUD shows. The flight page follows what it showed last:
// low from kLowMetres, and far off again only from a little above it.
FlightReadings ReadFlight(const HelmReadout &readout, const FlightReadings &last);

DockingReadings ReadDocking(const HelmReadout &readout, std::string_view stage);

ThrustReadings ReadThrust(const HelmReadout &readout);

StoresReadings ReadStoresPage(const HelmReadout &readout, std::string_view stage);

// A line every page has at its foot: hard (a landing too fast, with its speed), damage and owed (with
// their credits), gear (up by its berth), oxygen, mass or pellets (low), docks (they fly the ship) or
// assist (it is off); empty for none.
struct CabinWarning
{
	std::string name;
	ScreenFigure descent;
	std::int64_t credits{0};

	bool operator==(const CabinWarning &) const = default;
};

// All there are, the most pressing first.
std::vector<CabinWarning> ReadWarnings(const HelmReadout &readout);

// The one a place's screen gives: a landing too fast on them all; else the most pressing from the left,
// one after another, so that two or three are read at once, and each screen has one while there is any.
// Where there are more than screens, the last screen has those left over in turn, by the turn counted.
CabinWarning WarningAt(std::span<const CabinWarning> warnings, CabinPlace place, std::size_t turn);

// What is about every page: the page's name, whether the screen turned to it by itself, and the
// warning.
struct EdgeReadings
{
	std::string page;
	bool automatic{false};
	CabinWarning warning;

	bool operator==(const EdgeReadings &) const = default;
};
} // namespace Manifest::Client
