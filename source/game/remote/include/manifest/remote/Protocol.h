#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <glm/vec3.hpp>

#include <jettison/core/Bytes.h>
#include <jettison/dock/Docks.h>
#include <jettison/net/Protocol.h>
#include <jettison/physics/Components.h>
#include <jettison/sim/Snapshot.h>

#include <manifest/command/Request.h>
#include <manifest/query/Query.h>
#include <manifest/remote/Tokens.h>

namespace Manifest::Remote
{
// Manifest's protocol on Jettison::Net (docs/server.md, "The messages"). Each body is the binary
// archive's, at the protocol's version, so a message's shape changing is a new version, unless it
// changes in place as formats do until player testing (D-109): the welcome's world content came so, at
// 5 (L53). A snapshot's body is a Query::Snapshot, the session's own view.
inline constexpr std::string_view kProtocol = "manifest";

// 2: a snapshot holds its ships' journeys and its company's orders (W15).
// 3: and its ships' life support and opened totes (W06).
// 4: and its player's market reports (W07).
// 5: and its ships' holds and systems (W08). In place at 5, as formats change until player testing
// (D-109): the welcome's scenario and the Flight (L81), the Flight's berth (L84) and its steering; and
// a ship's repairs, debt and last hard contact (L102).
inline constexpr std::uint32_t kVersion = 5;

// The longest message either end sends or takes, as it expands, a snapshot being the longest: about
// 7.5 KB for each market its player knows (2026-12-07), so twice what the trading scenario's 24 make. A
// view crosses packed or as a delta (Jettison's J108 and J109), well under
// the 256 KiB at which an unreliable message still crosses whole. A longer view is logged and not
// sent; a view holds only its player's own tenders and freight contracts and those open at one venue,
// so the galaxy's do not grow it (L75, L92).
inline constexpr std::size_t kMaxMessageBytes = 512 * Jettison::Core::kKibibyte;

enum class Kind : Jettison::Net::MessageKind
{
	// Server to client, once admitted: who the token named, the sequence to send next and the world
	// content the server runs on, which the client checks against its own.
	Welcome = 1,
	// Client to server: a request, its actor the session's.
	Submit,
	// Server to client: a request's receipt at admission, then Completed once it has run.
	Reply,
	// Client to server: the venue whose tenders and open freight contracts the session's snapshots also
	// hold from now on, and the burn of the trips they do.
	Watch,
	// Client to server: an admin's account command (L01, D-148).
	Account,
	// Server to client: its answer.
	Accounts,
	// Server to client, on the unreliable channel: the ship the session's actor flies and the ships
	// about it, while it holds a helm (L81).
	Flight
};

// The longest venue ID a Watch may name, as its session's every snapshot repeats it.
inline constexpr std::size_t kMaxVenueIdBytes = 256;

struct Welcome
{
	Command::ActorKind actorKind{Command::ActorKind::Principal};
	std::string actorId;
	std::uint64_t nextSequence{1};

	// Jettison::Host::EncodeWorldContent's bytes, of the server's session.
	std::vector<std::uint8_t> content;

	// Its account's role, a player's for an administrator: an admin's client shows its admin panel.
	Role role{Role::Player};

	// The scenario its world runs, which a client flying a ship makes its predicted world from.
	std::string scenario;
};

struct Submit
{
	std::uint64_t sequence{0};
	std::string command;
	std::uint32_t version{1};
	std::vector<std::uint8_t> payload;
};

struct Reply
{
	std::uint64_t sequence{0};
	Command::Receipt receipt;

	// The actor's next sequence after this: a refusal consumes none, so the client sends it again.
	std::uint64_t nextSequence{1};
};

// A venue's ID, in place of the last one watched; empty for none, and one the world does not have has
// no tenders. And the burn the snapshots' trips are quoted at (Query::Snapshot::trips) and the ship
// they are for, none for no trips.
struct Watch
{
	std::string venueId;
	std::optional<Query::Burn> trips{};
};

// An admin's account command (D-148), which the server runs on its token file as manifest-token does,
// for a session whose account is an admin's or an administrator's, on a player's account: its verb,
// issue, revoke, lock, unlock, role, delete or list (AccountCommand); never on an admin's account and
// never making one, which are the server's alone. Its id is the client's own count, which the answer
// names.
struct AccountRequest
{
	std::uint64_t id{0};
	std::string verb;
	std::string accountId;
	std::optional<std::string> email;
	std::optional<Role> role;
	bool ban{false};
};

// A player's account as an admin sees it: never its token or digest.
struct AccountView
{
	std::string id;
	std::string email;
	Role role{Role::Player};
	bool locked{false};
	bool token{false};

	bool operator==(const AccountView &) const = default;
};

// The answer to an AccountRequest: why it was refused, empty when it was done; the token it issued,
// once, for the admin to hand over; and every player's account after it, by ID, for an admin.
struct AccountReply
{
	std::uint64_t id{0};
	std::string refusal;
	std::string token;
	std::vector<AccountView> accounts;

	bool operator==(const AccountReply &) const = default;
};

// A ship as a Flight shows it, by its ID: where it is and how it moves, in its frame; the dock hull it
// is drawn as (Jettison::Dock::Vehicle), empty for a ship with none; and what its thrusters fired
// (Jettison::Physics::Thrust), each share in 127ths (Travel::InSteps), so none that is not a number or
// is out of range crosses the wire, all 0 for a ship that fires nothing.
struct ShipMotion
{
	std::string shipId;
	std::string hull;
	Jettison::Sim::Transform transform;
	Jettison::Physics::Velocity velocity;
	std::array<std::int8_t, 3> thrust{};
	std::array<std::int8_t, 3> turn{};

	// Its landing gear (Travel::GearOf), from 0 to 1, out, and whether it is driven out; out for a ship
	// with none.
	float gear{1.0f};
	bool gearOut{true};
};

// The flown ship's business with the docks of the station it flies at (Jettison::Dock::Docking), its
// berth by number, none (0) while it is queued, and that berth's state (Jettison::Dock::Berth): what
// the client's prediction puts on its own ship and berth (L84).
struct FlightDocking
{
	Jettison::Dock::Stage stage{Jettison::Dock::Stage::Queued};
	std::uint32_t berth{0};
	bool fly{true};
	std::string feature;
	Jettison::Dock::BerthState state{Jettison::Dock::BerthState::Free};
	std::uint64_t lapses{0};
	double nearest{0.0};
};

// What a session whose actor holds a helm is sent about twenty times a second (D-082, L81): the
// server's world at a step, as its clock read once the step had run. The flown ship's motion, the
// physics frame it flies in (Jettison::Physics::LocalFrame's body), its controls as the server last
// took them, its reference by its venue's ID, and its business with a berth, if it has any; the
// state of every berth of its station, by their numbers; and the ships within kNearMetres of it,
// nearest first, at most kMostNearShips. Every entity by its ID, since one differs between worlds.
// Steers holds for the session sent it when it steers the ship, or may, no other session of its actor
// steering it: a watching frontend shows the ship without flying it.
struct Flight
{
	std::uint64_t step{0};
	ShipMotion ship;
	std::string frame;
	glm::vec3 linear{0.0f};
	glm::vec3 angular{0.0f};
	bool assist{true};
	std::string referenceVenueId;
	std::optional<FlightDocking> docking;
	std::vector<Jettison::Dock::BerthState> berths;
	std::vector<ShipMotion> near;
	bool steers{true};
};

// How near a Flight's other ships are, and how many it holds: those a pilot may meet within a few
// minutes of flying about a station, which keep a Flight about 4 KB.
inline constexpr double kNearMetres = 10'000.0;
inline constexpr std::size_t kMostNearShips = 16;

// The messages, the receipt and the snapshot, with Reflect. Safe to call again.
void RegisterTypes();
} // namespace Manifest::Remote
