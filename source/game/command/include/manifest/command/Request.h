#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace Manifest::Command
{
// Every outcome a request can have: Succeeded, or why it was refused at admission or rejected when
// it ran. A rejection is an expected answer, not an error; the frontend owns the words for it.
enum class Result
{
	Succeeded,
	// At admission, consuming no sequence.
	NotAuthorised,
	UnsupportedCommand,
	MalformedPayload,
	PayloadTooLarge,
	QueueFull,
	SequenceGap,
	SequenceExhausted,
	// At admission, for a sequence already used.
	RequestConflict,
	RequestTooOld,
	// When it runs, from its command's rules.
	UnknownTarget,
	InsufficientFunds,
	// Provisioning a principal that already has a company.
	AlreadyProvisioned,
	NotDocked,
	WrongVenue,
	// Too little available at the venue, or aboard, for the quantity.
	InsufficientStock,
	CapacityExceeded,
	// Not finite, not above 0, or one whose arithmetic would not be.
	InvalidQuantity,
	// An order's limit not above 0, or one whose cost the ledger cannot hold.
	InvalidPrice,
	// The side of the venue's book an order would rest on holds kMaxRestingOrders.
	BookFull,
	// Provisioning at a starter venue with no free pad the starter hull fits.
	NoPadFree,
	// Travel for a ship whose journey is still under way, or to the venue it is docked at.
	Travelling,
	AlreadyThere,
	// Provisioning at a starter venue whose life support has no connection free (D-047).
	NoServiceFree,
	// A system's tier bought for a ship that has it already.
	AlreadyFitted,
	// A system the ship cannot take: no slot for it, a prerequisite it lacks, or a tier beyond its
	// next or the offer's.
	NotFittable,
	// A venue's fees whose arrears rate is above the tuning's usury limit (D-100).
	RateTooHigh,
	// Travel for a leg the ship's fuel cannot fly at the burn chosen (D-107).
	InsufficientFuel,
	// A tender closed, or past the close its command must come before (W12).
	Closed,
	// A bound of procurement's reached: a region's tenders not yet closed, or a tender's bids (W12).
	LimitReached,
	// A bid replaced at other than its current revision (W12).
	StaleRevision,
	// Founding in a region that has a governor, or by a principal who directs one's already (D-110).
	Governed,
	AlreadyFounded,
	// A project queued in a region that has it queued, under way or done (D-110).
	AlreadyQueued,
	// Travel whose drive would still thrust within its exclusion radius once its course is settled, or
	// that has no course round the bodies in the way (W22b).
	InsideRadius,
	NoCourse,
	// Travel to a venue no pad of which the ship's hull fits (W22b).
	NoPadFits,
	// A licence applied for that the company holds already, or a grant it has claimed (W22b).
	AlreadyLicensed,
	AlreadyClaimed,
	// A company's or a ship's name empty once trimmed, longer than its bound, or not printable: bytes
	// that are not UTF-8, or a control character (D-123).
	NameEmpty,
	NameTooLong,
	NameNotPrintable,
	// A region bought that no one governs or a player governs: only an AI-run region is for sale
	// (D-147). A hull no dry dock sells or buys, or a company's last ship sold (D-208).
	NotForSale,
	// A booking asked for a ship that holds an open one, or of a venue that takes none: a public one
	// (L04).
	AlreadyBooked,
	NotBookable,
	// A port started on a site a company holds or has built on already: one opportunity a region (L05).
	SiteTaken,
	// Travel or the helm for a ship whose oxygen tank is being exchanged (L07).
	InService,
	// A ship sold with cargo aboard, or with a debt, a booking, a freight contract or an insurance
	// claim of its own still open (D-208).
	Encumbered,
	// A company's or a ship's name a server's word filter does not allow, told at admission; and a ship
	// renamed by its company once an administrator has named it (D-213).
	NameNotAllowed,
	NameLocked,

	// The polity may not ban that good (L120): people or ships live on it, or it is licensed.
	NotBannable,

	// Passengers and a ship's standing policy (L121): a party taken by a ship flying itself, or a ship
	// with passengers aboard set to; and a party the ship's air would not last with.
	OnPolicy,
	InsufficientAir,

	// Not a result: the number of them, which its registration and the ledger's test are held to.
	Count
};

enum class ActorKind
{
	// A player, by their Principal's ID, which must exist in the world.
	Principal,
	// The host itself, with the administrative capability. Only a trusted caller makes one.
	Administrator,

	// Not a kind: the number of them, as Result's.
	Count
};

// Who sends a request, as the trusted local harness resolved it. Never read from a payload.
struct Actor
{
	ActorKind kind{ActorKind::Principal};
	std::string id;
};

// A request as the world queues, saves, records and replays it: the command's name and version and
// its payload in the binary archive's canonical bytes, under the identity (actor, sequence) and the
// global order admission assigned. The bytes are what an identical retry is compared on.
struct Request
{
	ActorKind actorKind{ActorKind::Principal};
	std::string actorId;
	std::uint64_t sequence{0};
	std::uint64_t order{0};
	std::string command;
	std::uint32_t version{1};
	std::vector<std::uint8_t> payload;
};

// What admission answers: queued, with its global order; completed, for a retry of one that has
// run; or refused, with why. Neither is a durable acknowledgement: a server's crash loses what ran
// since its journal's last flush (Host::Journal), and the request's sequence is then free again.
struct Receipt
{
	enum class Status
	{
		Queued,
		Completed,
		Refused,

		// Not a status: the number of them, as Result's.
		Count
	};

	Status status{Status::Refused};
	Result result{Result::Succeeded};
	std::uint64_t order{0};

	// For a completed request, the step it ran at.
	std::uint64_t step{0};
};

// A command as it is registered: what a world's identity holds a build to (D-111).
struct Registered
{
	std::string name;
	std::uint32_t version{1};

	bool operator==(const Registered &) const = default;
};

// The limits are part of the command-state contract: a save made under one set is checked against it.
inline constexpr std::size_t kRetainedResults = 256;
inline constexpr std::size_t kPendingPerActor = 32;
inline constexpr std::size_t kQueueCapacity = 1024;
inline constexpr std::size_t kMaxPayloadBytes = 4096;

// The administrator as whom a host observes its world's running time and launches a new world's
// regions. The queue's last place is kept for it, so a queue full of others' requests never holds the
// clock up.
inline constexpr std::string_view kClockActor = "Clock";

// An actor's ID, so a journal batch of the most requests stays under what a start reads.
inline constexpr std::size_t kMaxActorIdBytes = 256;

// The types above, with Reflect. Safe to call again.
void RegisterTypes();
} // namespace Manifest::Command
