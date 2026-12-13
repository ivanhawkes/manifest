#pragma once

#include <cstdint>
#include <string>

#include <entt/entt.hpp>

#include <jettison/sim/SimWorld.h>

#include <manifest/query/Query.h>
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
struct HelmReadout
{
	bool held{false};
	bool assist{true};
	std::string reference;
	double speed{0.0};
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

	// The contact it is heading for (kContactSoonSeconds): whether it is coming down on its berth fast
	// enough to be billed for (DamageTuning::safeSpeed), how fast along the berth's normal, which a
	// contact with it is judged by, and what the repairs would cost at that speed (Travel::RepairBill).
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

	bool operator==(const HelmReadout &) const = default;
};

// How soon a ship would reach its berth's height, at the speed it comes down at, for a hard landing to
// be warned of: time enough to brake from any speed the assist holds, and not a warning the whole way
// in.
inline constexpr double kContactSoonSeconds = 10.0;

// How long a hard contact is told of after it.
inline constexpr double kContactShownSeconds = 10.0;

// The readout of a ship in the world, its speed taken against the station (null for the world's
// frame), and its berth's measures if it holds one. Held, the assist and the reference are the
// caller's to fill in.
HelmReadout ReadHelm(
    const Jettison::Sim::SimWorld &world, const Manifest::Travel::Fleet &fleet, entt::entity ship,
    entt::entity station);

// What the ship owes and its last hard contact, from the snapshot at its step, which lasts fixedStep
// seconds, put in the readout: the same over a connection, whose server's numbers are kept to what one
// could be, so a contact still to come, or one with no speed or no bill, is not told.
void ReadHull(const Query::ShipView &ship, std::uint64_t step, double fixedStep, HelmReadout &readout);
} // namespace Manifest::Client
