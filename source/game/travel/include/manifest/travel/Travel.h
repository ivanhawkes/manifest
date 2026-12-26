#pragma once

#include <entt/entt.hpp>

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <jettison/physics/Flight.h>
#include <jettison/physics/Parts.h>
#include <jettison/sim/Controller.h>
#include <jettison/sim/SimWorld.h>
#include <jettison/transit/Profile.h>
#include <manifest/space/Cruise.h>

#include <manifest/command/Requests.h>
#include <manifest/content/Content.h>
#include <manifest/content/Definitions.h>
#include <manifest/world/Identities.h>
#include <manifest/world/State.h>

namespace Jettison::Dock
{
class Docks;
}

namespace Jettison::Physics
{
class PhysicsWorld;
}

namespace Manifest::Space
{
class Gates;
}

namespace Manifest::Travel
{
// A journey's burn (D-107): the share of its cruise's time the engines thrust, half at each end, in
// basis points, 100% thrusting to the midpoint; and its acceleration, in thousandths of standard
// gravity, from 0.1 g to the sustained acceleration of its hull's mode (D-090). Never seconds.
inline constexpr std::uint32_t kFullThrustBps = World::kFullThrustBps;
inline constexpr std::uint32_t kMilliGPerG = 1000;
inline constexpr std::uint32_t kLeastAccelerationMilliG = 100;
inline constexpr double kStandardGravity = 9.80665;

// A player's command that sends their company's ship to a venue (D-086): a saved World::Journey on
// the ship, which manifest.travel drives through the pad let go of, the flight out of the station's
// reach, the cruise and the pad asked for at the destination, one leg a step, to the ship docked and
// its Ship::dockedAt the venue. It writes no engine state. Refused, writing nothing, for a ship or a
// venue the world does not have (UnknownTarget), a ship of another company (NotAuthorised), one whose
// journey is under way (Travelling), one docked at the venue already (AlreadyThere), one whose oxygen
// tank is being exchanged (InService, Company::Exchange), a venue no pad of
// which, display ones aside, the hull fits (NoPadFits, Content::PadFits), a private venue that denies
// the company and where the ship holds no open booking (NotAuthorised, World::Admits), and a company
// whose account lacks the venue's docking fee for the ship's fee class (World::Fees, Content::FeeClass)
// and the ship's World::Arrears together
// (InsufficientFunds), or a venue whose account cannot hold what it is paid (InvalidQuantity). A ship
// whose drive has a profile flies the burn (Profile), refused InvalidQuantity for a thrust not above 0
// or past kFullThrustBps or an acceleration outside its bounds, and InsufficientFuel for a leg its
// World::Fuel cannot fly after refuelling (Fleet::Refuel, from a venue; Burned, for the course settled
// as flown from where it is now, Space::SettleCruise, with everything aboard), and InsideRadius or
// NoCourse for such a course refused; one with none, the power law, burns nothing. As it sets out on
// its cruise the fuel is settled against the course it flies, the difference burnt or returned; where
// the tanks are short of it, it flies on what is in them (D-203). As it starts it pays the fee to the
// venue's account and the arrears to the account of the venue it leaves (D-097), and takes the leg's
// fuel from the tanks, adding it to the ship's World::Job while the job's lot is aboard, for the job to
// charge to the lot. A ship booked at the venue (Book) pays no fee then: its booking takes its docking
// fee as it docks.
//
// At a private venue (L04) the docks ask the game's admission (Jettison's Dock::Control): a ship whose
// company the venue's terms deny is refused, its journey failing Denied, unless its booking there is
// honoured. A booked ship asking for its pad in its arrival window begins its visit; past the window
// its booking closes Missed and it asks as any other. Its pad refused it, or its place lost, the
// booking closes Refused; waiting queued past its queue window, it gives its place up, the booking
// closes TimedOut and the journey fails QueueTimeout; docked, its booking takes its docking fee. The
// owner's queue serves a booked ship visiting before any other, the priority class first, then by the
// step each was accepted and the lower ship ID; the rest first come, first served.
//
// With override (W22b's emergency override; docs/ships-plan.md, "The emergency override"), a drive
// that has an override record lights within its radius: no crossing at either end, the ship flown out
// of the station's reach alone; a drive with none is refused InvalidQuantity. For each sphere the drive
// keeps from (ExclusionOf) that either end lies in as it starts, the company is fined a share of the
// record's credits, raised by the health of its planet's sickest region (D-136): a station's sphere's
// to its venue's account, a planet's evenly to the public accounts of the regions on it, the remainder
// to the first by ID. A company that can pays it with the docking fee, refuelling keeping it back; one
// that cannot flies all the same, pays what it has left after the fee, the arrears and the tolls, and
// owes the rest (World::Debts), each polity the AI runs that it owes revoking its licence
// (Fleet::Revoke, D-140). Each region on a planet struck loses the record's health and happiness, held
// at 0. The journey records the override and its fine. It still keeps from the other populated bodies
// its drive does, which it is fined nothing for (D-203).
//
// To a venue of another system (L08) it flies by the stargates of Content::RouteTo, refused NoCourse
// where none lead: a cruise to each gate, its clearance, the ring flown through and the lane's transit,
// then the cruise to the next or to the venue. It pays every lane's toll as it starts, refused
// InsufficientFunds with the fee: each to the public accounts of the regions on the planet its gate
// orbits, the far gate's where there are none, or the venue's account where there are none there
// either. It is refused InsufficientFuel unless its tanks fly every cruise, kLaterFuelShare to spare on
// those after the first, each burnt as it starts; and InvalidQuantity with an override.
//
// Its route takes the stargate pairs open (L10, D-165): across one it is refused Closed while the pair
// is out of service, NotAuthorised where its owner bars the company and the ship holds no return
// through that gate, and InsufficientStock where the owner's store at the pair's origin venue lacks the
// crossing's supplies (expeditions.crossing), and its return's where it ends beyond the pair. As it
// starts it takes those supplies, pays the toll in to the owner, less the regions' tax, and holds the
// return's at the far gate's fare (World::PairReturn); its first journey out of that system uses the
// return, paying the fare held whatever the fare or a ban then, or, leaving another way, is given it
// and its supplies back. One under way waits at the pair's gate while an outage lasts.
//
// From a ship whose helm is held (Helm), to a venue whose station is within its reach, the journey is
// an approach by hand (D-155): no cruise and no fuel, the docking fee paid, and the pad asked for with
// the docks leaving its pilot to fly it in. To anywhere further, the helm is left as the ship clears
// and the journey is flown as any other.
struct Travel
{
	std::string shipId;
	std::string venueId;
	std::uint32_t thrustBps{kFullThrustBps};
	std::uint32_t accelerationMilliG{kMilliGPerG};
	bool override{false};
};

// The command by which the principal directing a gate's operator (World::GateFare's operatorId,
// Organisation::principalId), or for a stargate pair's gate none operates its owning company's
// (World::Company::principalId, L10), scales its fare, in basis points of its lane's toll (D-132), for
// the journeys that start after it, none already paid changed. It checks before it writes: the gate
// (UnknownTarget), a sender who directs its operator, which no one does for an AI-run one or a gate
// with none (NotAuthorised), and a scale at least the tuning's gateFares.minBps (InvalidQuantity) and
// at most its stargateMaxBps or moongateMaxBps (RateTooHigh).
struct SetFareScale
{
	std::string gateId;
	int scaleBps{0};
};

// The command by which the principal directing a region's governing organisation sets what the region
// fines an override (D-154), in basis points of what the tuning fines, for the overrides that start
// after it, none already owed changed; 10,000, the tuning's own, puts every fine back. It checks before
// it writes: the region (UnknownTarget), a sender who directs its governor, which no one does for an
// ungoverned or AI-run one (NotAuthorised), a rate below 0 (InvalidQuantity) and one above the tuning's
// fines.overrideMaxBps (RateTooHigh).
struct SetFines
{
	std::string regionId;
	int overrideBps{0};
};

// The command by which the principal directing a region's governor forgives the whole of what a company
// owes the region of its fines (D-154), at any time. The forgiving is kept on the region (World::Fines)
// and raised as an Activity, "fine-forgiven". Refused for a region or company the world does not hold,
// or a company that owes the region nothing (UnknownTarget), and a sender who does not direct the
// region's governor (NotAuthorised).
struct Forgive
{
	std::string regionId;
	std::string companyId;
};

// The command by which the principal directing a private venue's operator (World::Broker's operatorId,
// Organisation::principalId) sets its booking terms (L04, World::Terms): the premium of a priority
// booking, in basis points of its standard price, and the companies it refuses, by ID, in any order,
// kept each once in name order. The terms' revision rises by one, and the change applies to the
// requests after it alone: a booking accepted earlier keeps its price and its admission (D-041), and a
// Book quoted at the old revision is refused StaleRevision. Fees stay SetFees' (Company). It checks
// before it writes: the venue (UnknownTarget), a sender who directs its operator, which no one does for
// an AI-run one (NotAuthorised), a private venue, since a public one keeps basic access (NotBookable,
// D-048), a premium not below 0 (InvalidQuantity) and at most the tuning's bookings.maxPriorityBps
// (RateTooHigh), companies the world holds (UnknownTarget), and none denied at a region's public port,
// whoever runs it (NotAuthorised, L85).
struct SetTerms
{
	std::string venueId;
	int priorityBps{0};
	std::vector<std::string> denied;
};

// A company's booking of its ship at a private venue (L04, D-158; World::Booking): the services,
// docking with the venue's life support in the berth fee where it offers any, at the price its fees and
// terms make now (World::PriceOf), for the tuning's bookings windows. Accepted, the price's cap is
// taken from the company's account and held, and the booking admits the ship there in its arrival
// window whatever the owner changes after. Refused, writing nothing, for a ship or venue the world does
// not have (UnknownTarget), a ship of another company (NotAuthorised), a public venue (NotBookable), a
// ship with an open booking (AlreadyBooked), terms of another revision than the quote's, so a stale
// quote is shown the new terms before it is judged by them (StaleRevision), a venue that denies the
// company (NotAuthorised), one where the ship is docked (AlreadyThere) or no pad of which the hull fits
// (NoPadFits), a price past the ledger (InvalidQuantity), a cap above most, the quote's, rather than
// accepting a higher price, as fees may have changed at the same revision (StaleRevision), and a cap
// the company's account does not hold (InsufficientFunds). A retried request runs once, so pays once.
struct Book
{
	std::string shipId;
	std::string venueId;
	World::PriorityClass priority{World::PriorityClass::Standard};
	std::uint32_t revision{0};
	std::int64_t most{0};
};

// A company's cancelling of its ship's open booking: it closes Cancelled, what it took kept and the
// rest of its cap returned (World::Close). Refused for a ship the world does not have, or with no open
// booking (UnknownTarget), and one of another company's (NotAuthorised).
struct CancelBooking
{
	std::string shipId;
};

// When a ship's cargo is insured against raiders as it sets out from a venue (L23, D-195): its journeys
// that start after it. Once, on its next one alone, and never after. Refused for a ship the world does
// not have, or in a world with no insurer (UnknownTarget), and one of another company's
// (NotAuthorised).
struct SetInsurance
{
	std::string shipId;
	World::Insure when{World::Insure::Never};
};

// What the insurer owes the ship's company for its raids claimed: paid as far as its account goes, the
// rest still owed. Refused for a ship the world does not have, or that is owed nothing (UnknownTarget),
// one of another company's (NotAuthorised), and an insurer with nothing to pay (InsufficientFunds).
struct ClaimInsurance
{
	std::string shipId;
};

// Fuel brought to a docked ship whose magazine is all but empty (L132, D-224): filled as FuelCallOf has
// it as the command runs, whatever the venue sells. Charged as a rescue is (D-209), but that its
// company keeps its class's docking fee, without which it could not use the fuel; the rest is owed
// (World::Debts). Raised as an Activity, "fuel-call". Refused for a ship the world does not have
// (UnknownTarget), one of another company's (NotAuthorised), one not docked (NotDocked) and one with
// nothing to be brought (CapacityExceeded).
struct CallFuel
{
	std::string shipId;
};

inline constexpr std::string_view kCallFuel = "Manifest.Travel.CallFuel";
inline constexpr std::uint32_t kCallFuelVersion = 1;

// Its company gives up a ship's clearance or place at a stargate (L38, Space::ReleaseTransit), which
// ends a journey waiting there (World::Failure::GateLeft), what it paid staying paid. Refused for a
// ship the world does not have or that is neither cleared nor waiting (UnknownTarget), and one of
// another company's (NotAuthorised).
struct LeaveGate
{
	std::string shipId;
};

inline constexpr std::string_view kLeaveGate = "Manifest.Travel.LeaveGate";
inline constexpr std::uint32_t kLeaveGateVersion = 1;

inline constexpr std::string_view kSetInsurance = "Manifest.Travel.SetInsurance";
inline constexpr std::string_view kClaimInsurance = "Manifest.Travel.ClaimInsurance";
inline constexpr std::uint32_t kInsuranceVersion = 1;

// Why the docks refuse a ship at a private venue whose owner denies its company (Jettison's
// Dock::Control, J35): the game's own reason.
inline constexpr std::string_view kDeniedReason = "reason.manifest.denied";

inline constexpr std::string_view kSetTerms = "Manifest.Travel.SetTerms";
inline constexpr std::string_view kBook = "Manifest.Travel.Book";
inline constexpr std::string_view kCancelBooking = "Manifest.Travel.CancelBooking";
inline constexpr std::uint32_t kBookingVersion = 1;

inline constexpr std::string_view kTravel = "Manifest.Travel.Travel";
inline constexpr std::string_view kSetFareScale = "Manifest.Travel.SetFareScale";
inline constexpr std::string_view kSetFines = "Manifest.Travel.SetFines";
inline constexpr std::string_view kForgive = "Manifest.Travel.Forgive";

// Version 2 added the burn, version 3 the override; an earlier command is refused as one of no
// registered version is.
inline constexpr std::uint32_t kVersion = 3;

// The commands by which a company's player flies its ship by hand (L81, D-155), each refused for a
// ship the world does not have (UnknownTarget) and one of another company's (NotAuthorised).
//
// Helm takes the ship's helm (Jettison::Sim::Helm) for its company's controller (ControllerOf), or
// leaves it. It is taken with the ship docked, in space with no journey under way, or Arriving, its
// berth kept and the landing its pilot's; refused, Travelling, while its journey departs, clears,
// cruises or transits. A company is at one helm at a time, so taking one leaves the one it held. Left
// by its player, by its lease (kHelmLeaseSeconds) or by a journey flown past the station's reach, the
// ship holds where it is and is its standing policy's again, and the docks fly in one that holds a
// berth. Leaving a helm the company does not hold is refused NotAuthorised.
struct Helm
{
	std::string shipId;
	bool take{false};
};

// What the pilot asks of the ship from the next step until the next Fly
// (Jettison::Physics::FlightControls): each demand along or about the ship's axes in 127ths, -128 taken
// as -127, so no value out of range or not a number crosses the wire; flight assist; and the venue
// whose station its velocity is taken against, by ID since an entity differs between worlds, or none
// for the ship's own frame. Refused NotAuthorised from a company not at the ship's helm, and
// UnknownTarget for a venue whose station is not in the ship's frame. Each renews the helm's lease.
struct Fly
{
	std::string shipId;
	std::array<std::int8_t, 3> linear{};
	std::array<std::int8_t, 3> angular{};
	bool assist{true};
	std::string referenceVenueId;
};

// The docked ship let go of its pad and lifted clear of it for its pilot to fly
// (Jettison::Dock::ReleaseBerth with fly false), paying its arrears to the venue as Travel does.
// Refused NotAuthorised from a company not at its helm, NotDocked for a ship not docked, InService
// while its oxygen tank is being exchanged (Company::Exchange), InsufficientFunds for arrears its
// company's account cannot pay, and InvalidQuantity for a venue's account that cannot hold them.
struct Undock
{
	std::string shipId;
};

// The ship's landing gear put out or drawn up by its pilot, turned back part way if it is moving.
// Refused NotAuthorised from a company not at the ship's helm, and for a docked ship, whose gear is the
// docks'; and UnknownTarget for a ship with no gear.
struct Gear
{
	std::string shipId;
	bool out{false};
};

inline constexpr std::string_view kHelm = "Manifest.Travel.Helm";
inline constexpr std::string_view kFly = "Manifest.Travel.Fly";
inline constexpr std::string_view kUndock = "Manifest.Travel.Undock";
inline constexpr std::string_view kGear = "Manifest.Travel.Gear";
inline constexpr std::uint32_t kHelmVersion = 1;

// How long a helm is held with no Fly before manifest.helm leaves it: five of the client's
// once-a-second Fly, so a dropped pilot's ship goes back to its standing policy within seconds and a
// few lost on the way do not (D-155).
inline constexpr double kHelmLeaseSeconds = 5.0;

// The most a drive of the mode's profile can sustain, in thousandths of g, to the nearest.
std::uint32_t MostMilliG(const Jettison::Transit::MotionProfile &mode);

// The profile a journey flies at the burn on its hull's mode profile: the mode's own at its sustained
// acceleration, its boost kept; below it, that acceleration throughout; and a thrust below 100% as the
// profile's thrust share. The burn must be in bounds.
Jettison::Transit::MotionProfile Profile(
    const Jettison::Transit::MotionProfile &mode, std::uint32_t thrustBps,
    std::uint32_t accelerationMilliG);

// The fuel, in kilograms, a cruise's thrust burns for that many tonnes aboard (D-108): the speed change
// of each stretch of it (Space::SettledCruise, Space::CruiseEstimate), its acceleration times its
// seconds, burns reaction mass by the rocket equation to first order and pellets by the drive's rate
// times the acceleration's factor, 1 up to 1 g and its g to the curve's power above;
// each rounded up to the gram, and the pellets, where their item is traded by the unit, up to whole
// units of that many kilograms (Content::KilogramsPerUnit). A drive with no exhaust speed burns no
// reaction mass.
World::Fuel Burned(
    const Content::DriveDefinition &drive, std::span<const Space::CruisePush> pushes, double tonnes,
    double pelletKilogramsPerUnit = 1.0);

// What a drive keeps from on a journey between two bodies of the system, a ship's frame and the
// destination's station (D-108; docs/ships-plan.md, "The radius about populated bodies"). An end's body
// is the one its station orbits, or the body itself; a populated body is a planet or moon a region of
// the scenario with people names. A drive with a body exclusion radius keeps a sphere that far above
// each end's populated body's surface and one of its exclusion radius about each station orbiting the
// end's body, and crosses at each end the ball about the body holding them all, whatever their phase:
// the most of the body's sphere and each such station's farthest orbit plus its radius, and the
// station's own farthest from the body, so any course out leaves it. Any other drive with an exclusion
// radius past a station's reach keeps that sphere about each station orbiting either end's body, and
// crosses its radius less the reach. Any other crosses and keeps nothing. A drive with a body exclusion
// radius keeps that sphere about every other populated body of the system too, which its course goes
// round (L55). An end may be a gate site added to the system in the registry (Space::GateSites).
struct Exclusion
{
	double departureClearance{0.0};
	double arrivalClearance{0.0};
	std::vector<Space::Keepout> keepouts;
};

Exclusion ExclusionOf(
    const entt::registry &registry, const Content::ContentSet &content, const Space::StarSystem &system,
    const Content::DriveDefinition &drive, std::string_view from, std::string_view to);

// Everything the ship carries as a leg starts, in tonnes: its hull's mass, its tanks' and the fuel in
// them, everyone aboard, the freight it carries and its cargo, opened totes included, each unit at its
// item's density and pack factor over its units to the cubic metre.
double TonnesAboard(
    const entt::registry &registry, const World::Identities &identities,
    const Content::ContentSet &content, entt::entity ship);

// What the fuel for a journey's cruises past its first gate is multiplied by as it starts, since the
// planets move before they are flown.
inline constexpr double kLaterFuelShare = 1.05;

// One cruise of a journey: its system, the body it leaves from and the one it goes to, a gate or the
// destination's station, the straight line between them now, in metres, and where it leaves from now.
struct Hop
{
	const Space::StarSystem *pSystem{nullptr};
	std::string from;
	std::string to;
	double metres{0.0};
	glm::dvec3 left{0.0};
};

// The cruise estimated on the drive's profile and clearances were it to set out at that time
// (Space::EstimateCruise), a gate site added to the system in the registry taken to be at its planet;
// none for a drive with no profile or a hop to nowhere.
std::optional<Space::CruiseEstimate> Estimated(
    const entt::registry &registry, const Hop &hop, const Space::CruiseDrive &drive, double now);

// A journey's cruises, and the lanes between them: none within a system.
struct Itinerary
{
	std::vector<Hop> hops;
	std::vector<Content::Jump> jumps;
};

// The way to the venue from a place in a system (Jettison::Sim::FrameId), and the body whose frame it
// is in: by the gates between, the stargate pairs open in the registry among them
// (Content::RouteOver), or the one cruise within a system where none lead or it is direct; none to
// another system where no lanes lead. A moongate takes and costs what its planets' distance now makes
// it, and every toll is scaled as its gate's fare is now (World::GateFare). Given the ship, round the
// pairs that refuse it as Travel would (L11): out of service, or barring its company where it holds no
// return through them (L10); none where only those lead. Given a journey's route
// (World::Journey::route), over its gates' lanes and links alone.
std::optional<Itinerary> Plan(
    const entt::registry &registry, const Content::ContentSet &content, std::uint64_t system,
    const glm::dvec3 &from, std::string_view body, std::string_view venueId, bool direct = false,
    entt::entity ship = entt::null, std::span<const std::string> route = {});

// What the ship's company would be fined for an override to the venue, in its system, starting now;
// none for a ship whose drive may not.
std::optional<std::int64_t> OverrideFine(
    const Jettison::Sim::SimWorld &world, const World::Identities &identities,
    const Content::ContentSet &content, entt::entity ship, std::string_view venueId);

// What the ship's thrusters fired over the last step (Jettison::Physics::Thrust), none for a ship not
// flown: in a cruise or a gate, or on rails, which is how a berth holds one and where what its pilot
// asks moves nothing, though the flight model works out a thrust for it.
Jettison::Physics::Thrust Fired(const entt::registry &registry, entt::entity ship);

// Shares of full along or about a ship's axes, each from -1 to 1, as they cross the wire: in 127ths,
// one out of range taken as full and one that is not a number as none; and back, -128 taken as -127.
std::array<std::int8_t, 3> InSteps(const glm::vec3 &shares);
glm::vec3 OfSteps(const std::array<std::int8_t, 3> &steps);

// The flight controls a Fly asks for, each demand its share of full from its 127ths, against the
// reference given (null for the ship's own frame).
Jettison::Physics::FlightControls ControlsOf(const Fly &fly, entt::entity reference);

// What a rescue costs a ship of the hull, in whole credits, at least 1 (D-209): rescue.dockingFees of
// its fee class's docking fee as the charges author it, whatever any venue posts.
std::int64_t RescueFee(const Content::ContentSet &content, std::string_view hullId);

// What a fuel call (CallFuel) leaves in a ship's tanks, and costs its company, in whole credits.
struct FuelCall
{
	World::Fuel fuel{};
	std::int64_t credits{0};
};

// The call for a ship of the hull with that fuel, and that its tanks hold: the magazine and the tanks
// each filled to the tuning's rescue.fuelShare, for RescueFee and the fuel at its base price. None for
// one whose magazine holds that share, or that has none.
std::optional<FuelCall> FuelCallOf(
    const Content::ContentSet &content, std::string_view hullId, const World::Fuel &fuel,
    const World::Fuel &tanks);

// The systems, by the names the step's table gives them: the journeys'; the one that leaves a helm
// whose lease has run out (World::HelmLease); the one that has a tug take a ship whose oxygen or
// scrubbing is spent to the nearest station (D-209), before manifest.lifeSupport draws the step's air;
// the one that works the landing gear of a ship no pilot flies, out from the way down to a berth until
// it is clear of one and up the rest of the way;
// and the one that bills a hull for the contacts physics
// began that step, after physics and manifest.travel, which a ship's bill (World::Damage) is held for
// until it is docked (D-156).
inline constexpr std::string_view kSystem = "manifest.travel";
inline constexpr std::string_view kHelmSystem = "manifest.helm";
inline constexpr std::string_view kRescueSystem = "manifest.rescue";
inline constexpr std::string_view kGearSystem = "manifest.gear";
inline constexpr std::string_view kDamageSystem = "manifest.damage";

// What a hull of that many kilograms owes for a contact that closed at that speed, in whole credits: 0
// below the tuning's safe speed, and above it the rate for each tonne and each square metre a second
// the speed is past it (D-156). A bill past the credits' range is the most they hold. What
// manifest.damage bills, and what a frontend estimates a contact to come with.
std::int64_t RepairBill(const Content::DamageTuning &tuning, double kilograms, float closingSpeed);

// How long after a hull's last hard contact another is told as the same one (World::HardContact), in
// seconds: a bounce on a pad, not the next landing.
inline constexpr double kOneContactSeconds = 3.0;

// The payloads, with Reflect, and the engine's movement types. Safe to call again.
void RegisterTypes();

// The engine controller a company's ships are commanded by: a player's, by the n of its "Company<n>",
// which is never handed out twice. Throws std::invalid_argument for an ID that is not a company's of
// that form, or an n past a slot.
Jettison::Sim::Controller ControllerOf(std::string_view companyId);

// The venue's station, or null for a venue the content does not have or that has none.
entt::entity StationOf(
    const entt::registry &registry, const Content::ContentSet &content, std::string_view venueId);

// What a refuelling would leave in a ship's tanks, and the tonnes it would add to the ship.
struct Refuelling
{
	World::Fuel fuel{};
	double tonnes{0.0};
};

// How far off a venue is: about the planet the ship is at, elsewhere in its star system, or in another.
enum class Reach
{
	Planet,
	System,
	Beyond
};

inline constexpr std::size_t kReachCount = 3;

// What docking at a venue would risk of a ship setting out now (L120; Travel::RiskAt): the contraband
// aboard there, by item, the chance of a search in basis points, and the fine if there is one, in whole
// credits; and, whatever is aboard, the goods banned there, by item ID.
struct CustomsRisk
{
	std::vector<World::Lot> contraband{};
	int searchBps{0};
	std::int64_t fine{0};
	std::vector<std::string> banned{};

	bool operator==(const CustomsRisk &) const = default;
};

// A venue as a ship would travel to it now (Trips): its star system and planet, the planet empty for
// one in open space, and how far off it is; what Travel would answer, Succeeded for a journey it would
// start; the lanes it takes, and the gates it enters them by, in order; what is paid as it starts, in
// whole credits, but for the fuel; the fuel its tanks must hold, and what is left of them past that
// once refuelled; and the seconds its cruises and lanes last. The last five as far as they were
// reckoned before a refusal.
struct Trip
{
	std::string venueId;
	std::string systemId;
	std::string planetId;
	Reach reach{Reach::Planet};
	Command::Result result{Command::Result::Succeeded};
	std::uint32_t jumps{0};
	std::vector<std::string> gates{};
	std::int64_t charges{0};
	World::Fuel needed{};
	World::Fuel left{};
	double seconds{0.0};

	// The chance raiders take cargo on the way (Travel::Underwrite), in basis points; what insuring the
	// cargo costs, in whole credits, 0 for none to insure; and whether it is, as the ship is set
	// (World::Insurance) and its company can pay.
	int raidBps{0};
	std::int64_t premium{0};
	bool insured{false};

	// What its customs would make of the cargo aboard now (L120): nothing for lawful goods.
	CustomsRisk customs{};

	bool operator==(const Trip &) const = default;
};

// The world's ships in space, as Register attaches them: what provisioning parks a new ship through.
class Fleet
{
  public:
	Fleet(
	    Jettison::Dock::Docks &docks, Jettison::Physics::PhysicsWorld &physics,
	    const Space::Gates &gates, const Space::CruiseTravel &cruises,
	    const Content::ContentSet &content)
	    : m_docks{docks}, m_physics{physics}, m_gates{gates}, m_cruises{cruises}, m_content{content}
	{
	}

	// The venue's station (Travel::StationOf).
	entt::entity StationOf(const entt::registry &registry, std::string_view venueId) const
	{
		return ::Manifest::Travel::StationOf(registry, m_content, venueId);
	}

	// The pad of the venue's station the docks would give an arrival of the hull
	// (Jettison::Dock::Docks::FreeBerth); the hull a Manifest.Hull by ID. Null for none.
	entt::entity FreePad(
	    const entt::registry &registry, std::string_view venueId, std::string_view hullId) const;

	// Makes the ship a body of its hull in space at the station, in its frame, of the hull's mass,
	// with its cruise drive, commanded by its company (ControllerOf): what Park parks, and what a
	// client's predicted world flies.
	void Embody(
	    Jettison::Sim::SimWorld &world, entt::entity ship, entt::entity station,
	    std::string_view hullId, std::string_view companyId) const;

	// Embodies the ship at the pad's station and parks it on the pad, docked. The pad is FreePad's for
	// the hull.
	void Park(
	    Jettison::Sim::SimWorld &world, entt::entity ship, entt::entity pad, std::string_view hullId,
	    std::string_view companyId) const;

	Jettison::Dock::Docks &Docks() const
	{
		return m_docks;
	}

	Jettison::Physics::PhysicsWorld &Physics() const
	{
		return m_physics;
	}

	const Space::Gates &Gates() const
	{
		return m_gates;
	}

	const Space::CruiseTravel &Cruises() const
	{
		return m_cruises;
	}

	// What a journey from a venue first buys for a ship whose drive has a profile, keeping back the
	// credits it still pays as it starts: the company's refuelling, which stays bought though the
	// journey is then refused for its fuel. Unset, nothing.
	using Refueller =
	    std::function<void(Jettison::Sim::SimWorld &, entt::entity ship, std::int64_t reserve)>;

	void SetRefueller(Refueller refueller)
	{
		m_refueller = std::move(refueller);
	}

	void Refuel(Jettison::Sim::SimWorld &world, entt::entity ship, std::int64_t reserve) const
	{
		if (m_refueller)
			m_refueller(world, ship, reserve);
	}

	// What that refuelling would leave aboard, nothing bought. Unset, none.
	using RefuelEstimate = std::function<Refuelling(
	    const Jettison::Sim::SimWorld &, entt::entity ship, std::int64_t reserve)>;

	void SetRefuelEstimate(RefuelEstimate estimate)
	{
		m_refuelEstimate = std::move(estimate);
	}

	std::optional<Refuelling> Refuelled(
	    const Jettison::Sim::SimWorld &world, entt::entity ship, std::int64_t reserve) const
	{
		return m_refuelEstimate ? std::optional{m_refuelEstimate(world, ship, reserve)} : std::nullopt;
	}

	// What that many totes of the item are worth in whole credits: at the venue's best ask, or with
	// none there or no venue named, at its base price. Unset, nothing.
	using Appraiser = std::function<std::int64_t(
	    const Jettison::Sim::SimWorld &, std::string_view venueId, std::string_view itemId,
	    std::uint64_t totes)>;

	void SetAppraiser(Appraiser appraiser)
	{
		m_appraiser = std::move(appraiser);
	}

	std::int64_t Appraise(
	    const Jettison::Sim::SimWorld &world, std::string_view venueId, std::string_view itemId,
	    std::uint64_t totes) const
	{
		return m_appraiser ? m_appraiser(world, venueId, itemId, totes) : 0;
	}

	// What an override's revocation does: the company's, which takes the polity's licence from the
	// company (Company::Revoke). Unset, nothing.
	using Revoker = std::function<void(
	    Jettison::Sim::SimWorld &, const std::string &companyId, const std::string &polityId)>;

	void SetRevoker(Revoker revoker)
	{
		m_revoker = std::move(revoker);
	}

	void Revoke(
	    Jettison::Sim::SimWorld &world, const std::string &companyId, const std::string &polityId) const
	{
		if (m_revoker)
			m_revoker(world, companyId, polityId);
	}

	const Content::ContentSet &Content() const
	{
		return m_content;
	}

  private:
	Jettison::Dock::Docks &m_docks;
	Jettison::Physics::PhysicsWorld &m_physics;
	const Space::Gates &m_gates;
	const Space::CruiseTravel &m_cruises;
	const Content::ContentSet &m_content;
	Refueller m_refueller;
	RefuelEstimate m_refuelEstimate;
	Appraiser m_appraiser;
	Revoker m_revoker;
};

// Gives back the return the ship holds through a stargate pair (World::PairReturn), if it holds one:
// its fare to its company's account, and its supplies to the pair's store. What a journey out another
// way, a tow and a sale (Company::SellShip) do.
void ReleaseReturn(
    entt::registry &registry, const World::Identities &identities, const Content::ContentSet &content,
    entt::entity ship);

// Every open venue but the one where the ship is docked, in the scenario's order, as the actor's Travel
// of that ship at that burn would find it now, its venue ignored: by the same checks, writing nothing,
// the refuelling a journey starts with estimated at the venue's asks; or, given one, that venue alone.
// None for a ship the world does not have or another company's.
std::vector<Trip> Trips(
    const Jettison::Sim::SimWorld &world, const World::Identities &identities, const Fleet &fleet,
    const Command::Actor &actor, const Travel &burn, std::string_view only = {});

// The trip to the venue, which is not where the ship is docked, as fast as its drive can sustain;
// refused UnknownTarget for a venue with no station.
Trip FastestTrip(
    const Jettison::Sim::SimWorld &world, const World::Identities &identities, const Fleet &fleet,
    const Command::Actor &actor, entt::entity ship, const std::string &venueId);

// The ship's landing gear, null for a ship with none; and whether it is locked out, as it must be for
// the docks to clamp it, true for a ship with none.
const Jettison::Physics::Part *GearOf(const entt::registry &registry, entt::entity ship);

bool GearOut(const entt::registry &registry, entt::entity ship);

// Attaches Jettison's helm (Ai::Helm::Attach), physics, vehicles' parts, its spatial index, steering,
// the docks, the lanes and cruising, as the step's table orders them, and defines the content's pad
// classes, dock hulls and their gear, station layouts and the scenario's star systems in them: the
// physical part of Register, which a client's predicted world is made of too. The world and the content
// must outlive the world's last step. Throws std::invalid_argument for a content set with no scenario
// selected.
Fleet AttachSpace(Jettison::Sim::SimWorld &world, const Content::ContentSet &content);

// Attaches space (AttachSpace) and registers the commands and the manifest.travel system, after dock
// and cruise, with manifest.helm, manifest.rescue, manifest.passengers (RegisterPassengers) and
// manifest.damage after it. The world, the identities and the
// content must outlive the world's last step, and the returned fleet lives as long as the world.
// Throws as AttachSpace does.
Fleet &Register(
    Jettison::Sim::SimWorld &world, Command::Requests &requests, World::Identities &identities,
    const Content::ContentSet &content);

// The venue's station, built to its layout on its body's rails, and returned.
entt::entity OpenStation(
    Jettison::Sim::SimWorld &world, const Fleet &fleet, const Content::VenueDefinition &venue);

// The scenario's stations, venue by venue in its order (OpenStation), a port site's left for the
// company that builds it (L05). The initial state's; throws std::invalid_argument for a world that
// already has one.
void OpenStations(Jettison::Sim::SimWorld &world, const Fleet &fleet);
} // namespace Manifest::Travel
