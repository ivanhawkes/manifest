#pragma once

#include <entt/entt.hpp>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <jettison/sim/Controller.h>
#include <jettison/sim/Reason.h>
#include <jettison/transit/Slot.h>
#include <manifest/space/StarSystem.h>

namespace Jettison::Physics
{
class PhysicsWorld;
}

namespace Jettison::Sim
{
class SimWorld;
}

namespace Manifest::Space
{
class LaneTravel;

// A gate flown through (docs/space.md, "Gates": a gate sends the ships it has cleared). A jump point's
// gate is an entity with a ring, a sensor on the jump point's rails, and a ship it has cleared that
// flies through the ring is sent along its lane (Lanes.h), its owner charged the lane's toll as it
// enters. Who holds a gate is authoritative state every player sees the same, so the gate is given by
// commands in the order the queue applies them, as a station's pad is (dock/Docks.h). What a toll is
// drawn from, and whatever else a clearance asks of a ship's owner, are the game's (TollRule); this is
// what any space game's gates would want unchanged. A gate is a gated portal (transit/Slot.h): its
// clearance a slot, and its ring the sensor a ship holding it flies through.

// A jump point's gate: its ring, and its clearance as a slot: the ship it has cleared (the holder)
// and the step that clearance lapses at, and the ships waiting for it, first come first. Free while
// it has cleared none. Its entity is on the jump point's rails, in its frame, a kinematic sensor of
// the ring's shape (Gates::RingShape) turned to face as the jump point does. Registered with
// Reflect, every field Saved ("jumpPoint", and the slot's as "cleared", "lapses" and "queue"), by
// RegisterTypes, and shown in snapshots.
struct Gate : Jettison::Transit::Slot
{
	std::string jumpPoint;

	bool operator==(const Gate &) const = default;
};

// The command that gives up a ship's clearance, freeing its gate for the next in the same step, or its
// place in the queue, those behind it moving up, raising a TransitLapsed. Refused, with a
// TransitRefused, for a ship that is not there, a sender that does not command it, or one neither
// cleared nor waiting. Registered with Reflect, every field Saved, by RegisterTypes.
struct ReleaseTransit
{
	Jettison::Sim::Controller sender;
	entt::entity ship{entt::null};
};

// A ship's business with a gate, its claim on the gate's slot: waiting in its queue, or cleared
// through it (held). Registered with Reflect, every field Saved (the claim's as "gate" and
// "cleared"), by RegisterTypes, and shown in snapshots.
struct Transit : Jettison::Transit::Claim
{
	bool operator==(const Transit &) const = default;
};

// The command that asks a gate to clear a ship through it, applied in the order commands are:
// cleared at once if the gate is free, or else given a place at the back of its queue, cleared as
// the ships before it have gone through or let their clearances lapse. Refused, with a
// TransitRefused, for a sender that does not command the ship (Jettison::Sim::MayCommand); a ship on a
// lane, in no system, cruising, or not a dynamic body off rails; a gate that is not one, or one in
// another system or frame than the ship; a ship already cleared or waiting at a gate; a gate no lane
// leaves through, or whose lane arrives in a system not defined; a hull too large for the ring (its
// shape's radius against the jump point's); and whatever the game's rule refuses (TollRule). Registered
// with Reflect, every field Saved, by RegisterTypes.
struct RequestTransit
{
	Jettison::Sim::Controller sender;
	entt::entity ship{entt::null};
	entt::entity gate{entt::null};
};

// The answers, raised as events (Jettison::Sim::EventQueue): a ship cleared, with the toll it will be
// charged and the step its clearance lapses at; a place in the queue (from 1); a refusal and why; a
// clearance or a place given up unused, as it lapses or as its ship goes, leaves the gate's system or
// frame, or cruises off; a ship sent through, and the toll its owner was charged; and a ship that flew
// through the ring and was not sent, and why, which is charged nothing and flies on. Registered with
// Reflect, every field Saved, by RegisterTypes.
struct TransitCleared
{
	entt::entity ship{entt::null};
	entt::entity gate{entt::null};
	std::int64_t toll{0};
	std::uint64_t lapses{0};
};
struct TransitQueued
{
	entt::entity ship{entt::null};
	entt::entity gate{entt::null};
	std::uint32_t place{0};
};
struct TransitRefused
{
	entt::entity ship{entt::null};
	entt::entity gate{entt::null};
	Jettison::Sim::Reason reason;
};
struct TransitLapsed
{
	entt::entity ship{entt::null};
	entt::entity gate{entt::null};
};
struct TransitSent
{
	entt::entity ship{entt::null};
	entt::entity gate{entt::null};
	std::int64_t toll{0};
};
struct GatePassed
{
	entt::entity ship{entt::null};
	entt::entity gate{entt::null};
	Jettison::Sim::Reason reason;
};

// The game's say in a transit: whether a ship's owner can pay a lane's toll, and the charge. Asked
// to clear a ship, as a RequestTransit finds the gate free or the gate frees with the ship first in
// its queue, refuses gives a reason not to, or nothing; asked again as a cleared ship touches the
// ring, since its owner may have spent the credits since, when a reason lets the ship pass through
// unsent, its clearance given up. charge takes the toll once the ship is on the lane. Either may be
// empty: without a rule, every lane is free.
struct TollRule
{
	std::function<std::optional<Jettison::Sim::Reason>(
	    const entt::registry &registry, entt::entity ship, std::int64_t toll)>
	    refuses;
	std::function<void(entt::registry &registry, entt::entity ship, std::int64_t toll)> charge;
};

// The gates in a simulation world: the components, the command, and the system "gates"
// (kSystemName), after the lanes' ("lanes") and, when it is attached, the cruise's, which each step, in
// entity order:
//   1. Gives up what a ship can no longer hold: a clearance or a place whose ship has gone, is on a
//      lane or cruising, or has left the gate's system or frame, and one at a gate that has gone; and
//      a clearance through a gate out of service (ServiceRule), whose queue keeps its places.
//   2. Sends each gate's cleared ship that touches its ring
//   (Jettison::Physics::PhysicsWorld::Touching), so a
//      ship cleared while already inside it goes too: along the lane (EnterLane, applied then), its
//      owner charged the toll (TollRule) and the gate freed. A body that began to touch a ring in the
//      step and was not sent passes through, saying why (GatePassed), and is charged nothing.
//   3. Lapses each clearance whose step has come, freeing the gate.
//   4. Serves each free gate's queue from the front, if it is in service.
//   5. Flies each waiting ship that is steered (Jettison::Ai::Steered) and at no helm to its place
//      (kWaitingClearance), where it holds; one cleared from there is flown into the ring.
// A ring is placed, not swept, so it is kRingDepth deep along its axis: a ship crossing it at under
// that many metres a step, 3.6 km/s at 60 steps a second, is seen.
//
// The star systems are definitions, the game's start-up as physics' shapes are, and not state: a
// save names a gate's jump point, and a world it is loaded into is given the same systems.
//
// The world holds it from Attach on, through the systems and commands it registers.
class Gates
{
  public:
	static constexpr std::string_view kSystemName = "gates";

	// Metres along a ring's axis that its sensor spans, either side of the jump point.
	static constexpr double kRingDepth = 60.0;

	// Seconds a clearance is held for its ship, which has to fly through the ring by then: a cruise
	// arrives 4.6 km off a gate, which the sample's traders fly through within 34 s of being cleared,
	// and a pilot flying by hand has more than three times that.
	static constexpr double kClearanceSeconds = 120.0;

	// Where ships wait their turn: in a line out from the ring's side, a queue position each, behind
	// the ring (ships come out of a lane ahead of it), this far in metres along its axis, and this far
	// in metres between the ring's edge, one hull and the next. The gap is more than arrivals'
	// clearance (LaneTravel::kArrivalClearance) and steering's separation, which would push them off
	// their places.
	static constexpr double kWaitingStandoff = 300.0;
	static constexpr double kWaitingClearance = 50.0;

	// Registers the components, the command and the "gates" system, ordered after the lanes'
	// (LaneTravel::Attach), which have to be attached first, and given the physics world the rings
	// are shapes and bodies of. Throws std::logic_error as SimWorld's registrations do, for one
	// already made.
	static Gates &Attach(
	    Jettison::Sim::SimWorld &world, Jettison::Physics::PhysicsWorld &physics,
	    const LaneTravel &lanes);

	// The physics shape of a ring of that radius: "rings/<radius>", a cylinder of the radius and
	// kRingDepth along its Y axis.
	static std::string RingShape(double radius);

	// A star system, for its jump points' rings, whose shapes are defined in physics, once each. It
	// has to be resolved; throws std::invalid_argument for a system already defined, and for a jump
	// point of no radius. A RequestTransit in a system not defined is refused.
	void DefineStarSystem(const Space::StarSystem &system);

	// The game's rule for tolls, replacing any given before.
	void SetTollRule(TollRule rule);

	// Whether a gate is in service, replacing any rule given before; without one, every gate is. One
	// out of service clears and sends nobody: a ship that asks for it waits in its queue.
	using ServiceRule = std::function<bool(const entt::registry &registry, entt::entity gate)>;
	void SetServiceRule(ServiceRule rule);

	// A gate for each jump point of the defined system (Jettison::Sim::FrameId), or of one generated in
	// the registry (Space::GeneratedSystem, L12), as a game makes them at its start or as it generates
	// the system, placed where the rails have it now; a save holds them after. Throws
	// std::invalid_argument for a system not defined, and std::logic_error for one whose gates are
	// already made. Returns them, in the jump points' order.
	std::vector<entt::entity> MakeGates(Jettison::Sim::SimWorld &world, std::uint64_t system) const;

	// A gate site added to the defined or generated system while the world runs (L11): the jump point
	// after the system's gate sites (GateSites, on the entity holding its frame as a
	// Jettison::Physics::RunTimeFrame, made if none does, its revision raised if one does), its frame
	// made again (Jettison::Physics::PhysicsWorld::MakeFrames) and its gate made there, in the command
	// that adds it, so a save holds them together or not at all. Its ring's shape has to be defined, as
	// a jump point's of its radius is. Throws std::invalid_argument, changing nothing, for a system not
	// defined, a site that is no jump point, has no ring defined or that the system cannot take
	// (Space::WithSites). Returns the gate. The world has to have gate sites (Space::AttachGateSites).
	entt::entity AddSite(Jettison::Sim::SimWorld &world, std::uint64_t system, Space::Body site) const;

	// The gate of that jump point in the system, or none.
	static entt::entity FindGate(
	    const entt::registry &registry, std::uint64_t system, std::string_view jumpPoint);

  private:
	Gates(Jettison::Physics::PhysicsWorld &physics, const LaneTravel &lanes)
	    : m_physics{physics}, m_lanes{lanes}
	{
	}

	void Request(Jettison::Sim::SimWorld &world, const RequestTransit &command);

	void Release(Jettison::Sim::SimWorld &world, const ReleaseTransit &command);

	void Step(Jettison::Sim::SimWorld &world);

	// Steers the gate's waiting ships to their places.
	void Place(entt::registry &registry, entt::entity gate) const;

	// A gate for the jump point of the system, placed where the rails have it now.
	entt::entity MakeGate(
	    Jettison::Sim::SimWorld &world, std::uint64_t system, const Space::Body &jumpPoint) const;

	bool InService(const entt::registry &registry, entt::entity gate) const;

	// The gate's jump point in its system, its gate sites with it (GateSites), or null.
	const Space::Body *JumpPointOf(const entt::registry &registry, entt::entity gate) const;

	// The lane's toll through the gate, or a joined link's (L10), or none for a gate neither leaves
	// through.
	std::optional<std::int64_t> TollThrough(const entt::registry &registry, entt::entity gate) const;

	// Why the game's rule refuses the ship, or nothing.
	std::optional<Jettison::Sim::Reason> Refuses(
	    const entt::registry &registry, entt::entity ship, std::int64_t toll) const;

	// Clears the ship through the free gate, and says so.
	void Clear(Jettison::Sim::SimWorld &world, entt::entity gate, entt::entity ship, std::int64_t toll);

	// Sends the cleared ship along the gate's lane and charges its owner, or lets it pass through,
	// saying why, its clearance given up.
	void Send(Jettison::Sim::SimWorld &world, entt::entity gate, entt::entity ship);

	// Clears ships from the front of a free gate's queue until one is cleared or none waits; a ship
	// the rule now refuses is told why and leaves the queue.
	void Serve(Jettison::Sim::SimWorld &world, entt::entity gate);

	Jettison::Physics::PhysicsWorld &m_physics;
	const LaneTravel &m_lanes;
	TollRule m_rule;
	ServiceRule m_inService;
	Space::StarSystems m_systems;
};
} // namespace Manifest::Space
