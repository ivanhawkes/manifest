#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include <manifest/client/ClientModel.h>
#include <manifest/content/Content.h>
#include <manifest/query/Query.h>

namespace Manifest::Client
{
// The fleet screen's rows (docs/client.md, "The fleet screen"), with nothing of the UI in them: every
// ship of the company, made from the player's snapshot.

// A freight contract a ship is bound by: where to, its totes and those delivered.
struct FleetLoad
{
	std::string destinationId;
	std::uint64_t totes{0};
	std::uint64_t delivered{0};

	bool operator==(const FleetLoad &) const = default;
};

// What a ship is doing, FleetRow::state: at its pad; in space with nowhere to go; on a journey; or on a
// tug's (D-209).
inline constexpr std::string_view kDocked = "docked";
inline constexpr std::string_view kHolding = "holding";
inline constexpr std::string_view kUnderWay = "underWay";
inline constexpr std::string_view kTowed = "towed";

// What a standing policy has a ship do, FleetRow::duty.
inline constexpr std::string_view kTrading = "trading";
inline constexpr std::string_view kOnRoute = "route";
inline constexpr std::string_view kScouting = "scouting";

// What of a ship needs the player, FleetRow::needs, the most pressing first: under kLowOxygenDays of
// air; a tank under kLowShare, but on a journey, whose fuel is burnt as it starts; a bill; passengers
// due soon or late (L121), but on a journey; and a hold full at its pad with nothing to take it
// anywhere, no standing policy, no freight and no passengers.
inline constexpr std::string_view kNeedsAir = "air";
inline constexpr std::string_view kNeedsFuel = "fuel";
inline constexpr std::string_view kNeedsPaying = "bill";
inline constexpr std::string_view kNeedsLanding = "passengers";
inline constexpr std::string_view kNeedsOrders = "idle";

// The share of a hold taken as full, a best guess.
inline constexpr double kFullHold = 0.9;

// A ship: whether the player is with it; what it is doing, and the station it is at or makes for; on a
// journey, its leg (Manifest.World.Leg's name), the lanes still to cross, one being crossed among them,
// and, where it is known (timed), the day and minute its cruise or lane ends, which with no lane left
// is when it is there; its hold and tanks; its days of air, for a hull that carries people; what it
// must pay to leave; whether its standing policy runs it, as the world has it, and then what it does,
// trading as it chooses, flying its standing route or scouting a market (L46), empty for off; and the
// private venue it is booked at, empty for none, and the freight and the passengers it is bound by.
struct FleetRow
{
	std::string shipId;
	std::string displayName;
	std::string hullId;
	bool chosen{false};
	std::string state;
	std::string placeId;
	std::string leg;
	std::uint64_t lanes{0};
	bool timed{false};
	std::uint64_t endsDay{0};
	std::int64_t endsMinutes{0};
	std::uint64_t aboard{0};
	std::uint64_t hold{0};
	std::int64_t reactionPercent{0};
	std::int64_t pelletsPercent{0};
	bool peopled{false};
	double airDays{0.0};
	std::int64_t bill{0};
	bool policy{false};
	std::string duty;
	std::string bookedAt;
	std::vector<FleetLoad> freight;
	std::vector<PassengerRow> passengers;
	std::vector<std::string> needs;

	bool operator==(const FleetRow &) const = default;
};

struct FleetScreen
{
	std::vector<FleetRow> ships;

	// Whether the frame has room for larger words, which the client fills in.
	bool large{false};

	bool operator==(const FleetScreen &) const = default;
};

// Every ship of the snapshot's company, in its order, the screens' rows of them beside it; with no
// content, their air is not known. A step lasts the seconds given.
FleetScreen MakeFleet(
    const Query::Snapshot &snapshot, std::span<const ShipRow> rows, const Content::ContentSet *pContent,
    double step);

// Their registration (RegisterTypes).
void RegisterFleetTypes();
} // namespace Manifest::Client
