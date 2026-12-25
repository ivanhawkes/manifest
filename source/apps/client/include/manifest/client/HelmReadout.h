#pragma once

#include <cstdint>
#include <span>
#include <string>

#include <entt/entt.hpp>
#include <glm/vec3.hpp>

#include <jettison/sim/SimWorld.h>

#include <manifest/content/Content.h>
#include <manifest/query/Query.h>
#include <manifest/remote/Protocol.h>
#include <manifest/travel/Travel.h>

namespace Manifest::Client
{
// One of the clamp's limits (Jettison's docs/docks.md, "The clamp") as the helm's HUD shows it: how
// far the ship is from where it would rest on its berth in that, the limit, and whether it is within
// it. Distances are in metres, angles in degrees and the speed in metres a second.
struct ClampReading
{
	double value{0.0};
	double limit{0.0};
	bool met{false};

	bool operator==(const ClampReading &) const = default;
};

// What the helm's HUD shows of the ship its player flies (docs/client.md, "The helm"): the flight
// assist as last sent; the venue whose station its speed is taken against, and that speed; and, while
// it holds a berth, its distance and bearing to where it would rest there, in whole degrees to the
// right of its nose and above it, and each of the clamp's limits: across the berth, above or below its
// resting height, its top from the berth's normal, its nose from the berth's heading, and its speed
// against the berth, which moves on a turning deck. The ship clamps once every one is met. Whether the
// docks are flying the ship in for its pilot (ClientModel::AutoDock); and, which are the client's, the
// throttle's setpoint in whole percent (PilotInput::Throttle) and how warm its main engines show, from
// 0 to 1 (HelmView::EngineWarmth).
//
// What else its instruments read (docs/client.md, "The HUD"): the HUD, the panel and the cabin to come
// work nothing out for themselves.
struct HelmReadout
{
	bool held{false};
	bool assist{true};
	std::string reference;
	double speed{0.0};

	// Its landing gear: down, up or moving, empty for a ship with none; whether it is driven down,
	// which is where its lever is; and whether it is up, or on its way up, close to the ship's berth.
	std::string gear;
	bool gearOut{true};
	bool gearWarning{false};
	bool berth{false};
	double distance{0.0};
	std::int64_t bearing{0};
	std::int64_t elevation{0};
	ClampReading across;
	ClampReading height;
	ClampReading top;
	ClampReading nose;
	ClampReading closing;
	bool autoDocking{false};
	std::int64_t throttle{0};
	double engineWarmth{0.0};

	// How fast it nears where it would rest on its berth or, with none, the station's centre, negative
	// as it draws away; its velocity against the station, in the world's axes, and that resting place
	// in the station's, which the marks in the view are placed by.
	double approach{0.0};
	glm::dvec3 drift{0.0};
	glm::dvec3 berthAt{0.0};

	// How far off the station's centre is, whether there is one, and its bearing as the berth's is.
	bool station{false};
	double stationDistance{0.0};
	std::int64_t stationBearing{0};
	std::int64_t stationElevation{0};

	// What its thrusters fire (Travel::Fired), in whole percent of each way's thrust: to
	// its right, up and ahead, less than 0 the other way; and whether it flies by them, which a ship
	// clamped to its berth does not.
	bool flown{false};
	std::int64_t thrustRight{0};
	std::int64_t thrustUp{0};
	std::int64_t thrustAhead{0};

	// What the pilot feels of that thrust, in g, and which way it presses them, opposite the way it
	// pushes the ship: back, forward, left, right, down or up, the most of it, empty for none. Not its
	// turning, and not felt of a ship that rests on a deck, which holds it against its thrust.
	bool felt{false};
	double gravity{0.0};
	std::string pressed;

	// The height of its underside over what is below it, along its own down axis, within kHeightMetres;
	// how fast it comes down on that, along the surface's normal, negative as it rises; and whether it
	// is in the last kLowMetres.
	bool over{false};
	double above{0.0};
	double sinking{0.0};
	bool low{false};

	// Its stores: reaction mass and fuel pellets in whole kilograms, and the days its occupants can
	// breathe, on the less of its oxygen and its scrubbing, each with whether it is low (kLowShare,
	// kLowOxygenDays). Its hull's shields, each way's rating in MW, shown for a hull that has any:
	// nothing drains them.
	std::int64_t reactionMass{0};
	std::int64_t pellets{0};
	double oxygenDays{0.0};
	bool massLow{false};
	bool pelletsLow{false};
	bool oxygenLow{false};
	bool shielded{false};
	double shieldFront{0.0};
	double shieldSide{0.0};
	double shieldRear{0.0};

	// The contact it is heading for (kContactSoonSeconds): whether it is coming down fast enough to be
	// billed for (DamageTuning::safeSpeed) on what is below it or, further off than its height is
	// read, on its berth; how fast along that surface's normal, which a contact with it is judged by,
	// so sinking where there is a height; and what the repairs would cost at that speed
	// (Travel::RepairBill).
	bool hard{false};
	double descent{0.0};
	std::int64_t estimate{0};

	// Its last hard contact, told for kContactShownSeconds: its speed and its repairs; the repairs it
	// carries to its next dock, 0 for none; and what it must pay where it is docked to leave. Read at
	// the helm or away from it.
	bool contact{false};
	double contactSpeed{0.0};
	std::int64_t contactBill{0};
	std::int64_t repairs{0};
	std::int64_t owed{0};

	// Its air and what running out of it costs (D-209), read at the helm or away from it: "low" under
	// kLowOxygenDays of it, with the days left; "tow" under tow, with the station it is towed to;
	// "paid" docked after one, until it next sets out; and each with the rescue's credits. Empty for
	// none.
	std::string rescue;
	double airDays{0.0};
	std::string towedTo;
	std::int64_t rescueFee{0};

	bool operator==(const HelmReadout &) const = default;
};

// How soon a ship would reach its berth's height, at the speed it comes down at, for a hard landing to
// be warned of: time enough to brake from any speed the assist holds, and not a warning the whole way
// in.
inline constexpr double kContactSoonSeconds = 10.0;

// How near its berth, in metres, a ship with its landing gear up is warned of it: where its screens
// turn to the landing, with time to put out the slowest there is.
inline constexpr double kGearWarnMetres = 50.0;

// The furthest off that what is below a ship is read, in metres, a station's decks and the approach to
// them; and the last of them, where the height matters most.
inline constexpr double kHeightMetres = 250.0;
inline constexpr double kLowMetres = 30.0;

// The share of its tanks a ship's reaction mass or pellets are low at, and the days of air.
inline constexpr double kLowShare = 0.2;
inline constexpr double kLowOxygenDays = 5.0;

// How long a hard contact is told of after it.
inline constexpr double kContactShownSeconds = 10.0;

// The readout of a ship in the world, its speed taken against the station (null for the world's
// frame), and its berth's measures if it holds one. The ships near it that are not in the world, as a
// server's client has them (Prediction::Near: placed in the station's axes, their velocities in the
// world's, against the station's local frame as the ship's own is), may be what is below it too, given
// the station. Held, the assist and the reference are the caller's to fill in.
HelmReadout ReadHelm(
    const Jettison::Sim::SimWorld &world, const Manifest::Travel::Fleet &fleet, entt::entity ship,
    entt::entity station, std::span<const Remote::ShipMotion> near = {});

// The ship's stores and its hull's shields, from the snapshot and the content, put in the readout: a
// hull the content has not has no days of oxygen and no shields.
void ReadStores(const Query::ShipView &ship, const Content::ContentSet &content, HelmReadout &readout);

// What the ship owes and its last hard contact, from the snapshot at its step, which lasts fixedStep
// seconds, put in the readout: the same over a connection, whose server's numbers are kept to what one
// could be, so a contact still to come, or one with no speed or no bill, is not told.
void ReadHull(const Query::ShipView &ship, std::uint64_t step, double fixedStep, HelmReadout &readout);

// The ship's rescue (HelmReadout::rescue), from the snapshot and the content: none for a hull the
// content has not.
void ReadRescue(const Query::ShipView &ship, const Content::ContentSet &content, HelmReadout &readout);
} // namespace Manifest::Client
