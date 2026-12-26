#include <manifest/space/Gates.h>

#include <jettison/ai/Steering.h>
#include <jettison/core/Assert.h>
#include <jettison/physics/Components.h>
#include <jettison/physics/PhysicsWorld.h>
#include <jettison/physics/Shape.h>
#include <jettison/sim/Controller.h>
#include <jettison/sim/Order.h>
#include <jettison/sim/SimWorld.h>
#include <jettison/sim/Snapshot.h>
#include <jettison/time/FixedStep.h>
#include <jettison/transit/Path.h>
#include <jettison/transit/Slot.h>
#include <manifest/space/Cruise.h>
#include <manifest/space/Galaxy.h>
#include <manifest/space/Lanes.h>
#include <manifest/space/Types.h>

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <format>
#include <memory>
#include <stdexcept>
#include <utility>


namespace Manifest::Space
{
using Jettison::Ai::Destination;
using Jettison::Ai::Steered;

namespace
{
// The frame an entity's body is in: its LocalFrame's body, or the system's own (empty).
std::string_view FrameOf(const entt::registry &registry, entt::entity entity)
{
	const auto *frame = registry.try_get<Jettison::Physics::LocalFrame>(entity);
	return frame ? std::string_view{frame->body} : std::string_view{};
}


// Whether the ship is in the gate's system and frame, where its ring can meet it.
bool AtGate(const entt::registry &registry, entt::entity ship, entt::entity gate)
{
	const auto *shipSystem = registry.try_get<Jettison::Sim::InFrame>(ship);
	const auto *gateSystem = registry.try_get<Jettison::Sim::InFrame>(gate);
	return shipSystem && gateSystem && shipSystem->frame == gateSystem->frame &&
	       shipSystem->frame != Jettison::Sim::kNoFrame &&
	       FrameOf(registry, ship) == FrameOf(registry, gate);
}


Jettison::Sim::ReasonArgument Named(const entt::registry &registry, entt::entity gate)
{
	const auto *found = registry.valid(gate) ? registry.try_get<Gate>(gate) : nullptr;
	return Jettison::Sim::ReasonArgument::Identifier(found ? found->jumpPoint : std::string{});
}


// Stands down a ship's flight to the gate or to wait by it, which it no longer has business with.
void StandDown(entt::registry &registry, entt::entity ship, entt::entity gate)
{
	if (const auto *flight = registry.try_get<const Destination>(ship);
	    flight && flight->entity == gate)
		Jettison::Ai::StopSteering(registry, ship);
}
} // namespace


Gates &Gates::Attach(
    Jettison::Sim::SimWorld &world, Jettison::Physics::PhysicsWorld &physics, const LaneTravel &lanes)
{
	RegisterTypes();

	// Shared by the command and the system, which the world keeps for as long as it lives.
	std::shared_ptr<Gates> gates{new Gates{physics, lanes}};
	world.RegisterComponent<Gate>();
	world.RegisterComponent<Transit>();
	world.ShowInSnapshots<Gate>();
	world.ShowInSnapshots<Transit>();
	world.RegisterCommand<RequestTransit>(
	    [gates](Jettison::Sim::SimWorld &target, const RequestTransit &command)
	    { gates->Request(target, command); });
	world.RegisterCommand<ReleaseTransit>(
	    [gates](Jettison::Sim::SimWorld &target, const ReleaseTransit &command)
	    { gates->Release(target, command); });
	world.RegisterSystem(
	    {std::string{kSystemName},
	     Jettison::Ecs::TickPhase::Simulation,
	     // Nothing declared (Ecs::Access): its service rule is the game's (SetServiceRule), reading
	     // what this module cannot name, and a ship it sends enters its lane by LaneTravel's command.
	     {},
	     {std::string{LaneTravel::kSystemName}},
	     [gates, &world](entt::registry & /*registry*/, double /*fixedStep*/) { gates->Step(world); },
	     {},
	     {std::string{CruiseTravel::kSystemName}}},
	    // A ship at a gate is this step's, and the slots' changes are theirs.
	    {.next = [](const Jettison::Sim::SimWorld &target)
	     {
		     return target.Registry().view<const Transit>().empty()
		                ? Jettison::Transit::NextLapse<Gate>(target)
		                : target.Clock().Step();
	     }});
	return *gates;
}


std::string Gates::RingShape(double radius)
{
	return std::format("rings/{}", radius);
}


void Gates::DefineStarSystem(const Space::StarSystem &system)
{
	for (const Space::Body &body : system.bodies)
		if (body.kind == Space::BodyKind::JumpPoint && !(body.radius > 0.0))
			throw std::invalid_argument{std::format(
			    "Ai: jump point '{}' of '{}' has no ring to fly through", body.name, system.name)};
	m_systems.Define(system);
	for (const Space::Body &body : system.bodies)
	{
		if (body.kind != Space::BodyKind::JumpPoint)
			continue;
		if (const std::string shape = RingShape(body.radius); !m_physics.HasShape(shape))
		{
			Jettison::Physics::ShapeDefinition ring;
			ring.kind = Jettison::Physics::ShapeKind::Cylinder;
			ring.radius = static_cast<float>(body.radius);
			ring.halfHeight = static_cast<float>(kRingDepth / 2.0);
			m_physics.DefineShape(shape, ring);
		}
	}
}


void Gates::SetTollRule(TollRule rule)
{
	m_rule = std::move(rule);
}


void Gates::SetServiceRule(ServiceRule rule)
{
	m_inService = std::move(rule);
}


bool Gates::InService(const entt::registry &registry, entt::entity gate) const
{
	return !m_inService || m_inService(registry, gate);
}


std::vector<entt::entity> Gates::MakeGates(Jettison::Sim::SimWorld &world, std::uint64_t system) const
{
	entt::registry &registry = world.Registry();
	const Space::StarSystem *pSystem = m_systems.Defined(system, registry);
	if (!pSystem)
		throw std::invalid_argument{
		    std::format("Ai: gates for system {:#x}, which is not defined", system)};
	for (const auto [entity, gate, inSystem] :
	     registry.view<const Gate, const Jettison::Sim::InFrame>().each())
		if (inSystem.frame == system)
			throw std::logic_error{
			    std::format("Ai: the gates of '{}' are already made", pSystem->name)};

	std::vector<entt::entity> gates;
	for (const Space::Body &body : pSystem->bodies)
		if (body.kind == Space::BodyKind::JumpPoint)
			gates.push_back(MakeGate(world, system, body));
	return gates;
}


entt::entity Gates::MakeGate(
    Jettison::Sim::SimWorld &world, std::uint64_t system, const Space::Body &jumpPoint) const
{
	// The ring lies across the cylinder's Y axis, stood up to face along the jump point's -Z.
	const glm::dquat standUp = glm::angleAxis(-glm::half_pi<double>(), glm::dvec3{1.0, 0.0, 0.0});
	entt::registry &registry = world.Registry();

	// Resolved, and with the jump point in it, as a site's is only there.
	const Space::StarSystem *pSystem = m_systems.Find(system, registry);
	JETTISON_VERIFY(pSystem != nullptr);
	const int body = pSystem->Find(jumpPoint.name);
	JETTISON_VERIFY(body >= 0);
	const std::string &frame =
	    pSystem->bodies[Space::ArrivalFrame(*pSystem, static_cast<std::size_t>(body))].name;
	const Jettison::Physics::OnRails rails{jumpPoint.name, glm::dvec3{0.0}, standUp};
	Jettison::Physics::Body ring{Jettison::Physics::BodyKind::Kinematic, RingShape(jumpPoint.radius)};
	ring.sensor = true;
	const entt::entity gate = registry.create();
	registry.emplace<Gate>(gate, Gate{{}, jumpPoint.name});
	registry.emplace<Jettison::Sim::Transform>(
	    gate, m_physics.RailsPlace(system, rails, world.Clock().Now()));
	registry.emplace<Jettison::Sim::InFrame>(gate, system);
	registry.emplace<Jettison::Physics::OnRails>(gate, rails);
	registry.emplace<Jettison::Physics::LocalFrame>(gate, frame);
	registry.emplace<Jettison::Physics::Body>(gate, std::move(ring));
	return gate;
}


entt::entity Gates::AddSite(
    Jettison::Sim::SimWorld &world, std::uint64_t system, Space::Body site) const
{
	entt::registry &registry = world.Registry();
	const Space::StarSystem *pSystem = m_systems.Defined(system, registry);
	if (!pSystem)
		throw std::invalid_argument{
		    std::format("Ai: a gate site for system {:#x}, which is not defined", system)};
	if (!m_physics.HasShape(RingShape(site.radius)))
		throw std::invalid_argument{
		    std::format("Ai: gate site '{}' has no ring of its radius defined", site.name)};
	entt::entity holder = entt::null;
	for (const auto [entity, held] : registry.view<const Jettison::Physics::RunTimeFrame>().each())
		if (held.frame == system)
			holder = entity;
	const GateSites *pSites = SitesOf(registry, system);
	std::vector<Space::Body> sites = pSites ? pSites->sites : std::vector<Space::Body>{};

	// As a save holds it: Resolve places it in the system.
	site.parentIndex = -1;
	sites.push_back(site);
	(void)WithSites(*pSystem, sites);

	if (holder == entt::null)
	{
		holder = registry.create();
		registry.emplace<Jettison::Physics::RunTimeFrame>(holder, system);
	}
	else
		++registry.get<Jettison::Physics::RunTimeFrame>(holder).revision;
	registry.emplace_or_replace<GateSites>(holder, std::move(sites));
	m_physics.MakeFrames(registry);
	return MakeGate(world, system, site);
}


entt::entity Gates::FindGate(
    const entt::registry &registry, std::uint64_t system, std::string_view jumpPoint)
{
	for (const auto [entity, gate, inSystem] :
	     registry.view<const Gate, const Jettison::Sim::InFrame>().each())
		if (inSystem.frame == system && gate.jumpPoint == jumpPoint)
			return entity;
	return entt::null;
}


const Space::Body *Gates::JumpPointOf(const entt::registry &registry, entt::entity gate) const
{
	const auto *inSystem = registry.try_get<Jettison::Sim::InFrame>(gate);
	const Space::StarSystem *pSystem =
	    inSystem ? m_systems.Defined(inSystem->frame, registry) : nullptr;
	return pSystem ? FindBody(*pSystem, registry, registry.get<Gate>(gate).jumpPoint) : nullptr;
}


std::optional<std::int64_t> Gates::TollThrough(const entt::registry &registry, entt::entity gate) const
{
	const Space::Galaxy *galaxy = m_lanes.Galaxy();
	const auto *inSystem = registry.try_get<Jettison::Sim::InFrame>(gate);
	if (!galaxy || !inSystem)
		return std::nullopt;
	const auto system = std::ranges::find(
	    galaxy->systems, inSystem->frame,
	    [](const Space::GalaxySystem &entry) { return Jettison::Sim::FrameId(entry.name); });
	if (system == galaxy->systems.end())
		return std::nullopt;
	const std::optional<Space::Exit> exit = Space::ExitThrough(
	    *galaxy, registry, static_cast<std::size_t>(system - galaxy->systems.begin()),
	    registry.get<Gate>(gate).jumpPoint);
	if (!exit || !m_lanes.HasStarSystem(
	                 Jettison::Sim::FrameId(galaxy->systems[exit->destination].name), registry))
		return std::nullopt;
	return exit->toll;
}


std::optional<Jettison::Sim::Reason> Gates::Refuses(
    const entt::registry &registry, entt::entity ship, std::int64_t toll) const
{
	return m_rule.refuses ? m_rule.refuses(registry, ship, toll) : std::nullopt;
}


void Gates::Request(Jettison::Sim::SimWorld &world, const RequestTransit &command)
{
	entt::registry &registry = world.Registry();
	const entt::entity ship = command.ship;
	const auto refuse = [&](Jettison::Sim::Reason reason)
	{ world.Events().Emit(TransitRefused{ship, command.gate, std::move(reason)}); };
	const auto because = [](Reason reason, std::vector<Jettison::Sim::ReasonArgument> arguments = {})
	{ return Jettison::Sim::MakeReason(reason, std::move(arguments)); };

	if (!registry.valid(ship))
		return refuse(because(Reason::NoSuchEntity));
	if (!Jettison::Sim::MayCommand(registry, ship, command.sender))
		return refuse(because(Reason::NotController));
	if (!registry.valid(command.gate) || !registry.all_of<Gate>(command.gate))
		return refuse(because(Reason::NotAGate));
	const auto *inSystem = registry.try_get<Jettison::Sim::InFrame>(ship);
	if (!inSystem || inSystem->frame == Jettison::Sim::kNoFrame)
		return refuse(because(registry.all_of<OnLane>(ship) ? Reason::OnLane : Reason::InNoSystem));
	if (registry.all_of<Cruising>(ship))
		return refuse(because(Reason::AlreadyCruising));
	const auto *body = registry.try_get<Jettison::Physics::Body>(ship);
	if (!body || body->kind != Jettison::Physics::BodyKind::Dynamic ||
	    registry.all_of<Jettison::Physics::OnRails>(ship))
		return refuse(because(Reason::CannotTransit));
	const Jettison::Sim::ReasonArgument gateName = Named(registry, command.gate);
	if (!AtGate(registry, ship, command.gate))
		return refuse(because(Reason::NotAtGate, {gateName}));
	if (const auto *held = registry.try_get<Transit>(ship))
		return refuse(because(
		    held->held ? Reason::AlreadyCleared : Reason::AlreadyQueued,
		    {Named(registry, held->slot)}));
	const Space::Body *jumpPoint = JumpPointOf(registry, command.gate);
	if (!jumpPoint)
		return refuse(because(Reason::SystemUndefined));
	const std::optional<std::int64_t> toll = TollThrough(registry, command.gate);
	if (!toll)
		return refuse(because(Reason::LeadsNowhere, {gateName}));
	if (m_physics.ShapeRadius(body->shape) > jumpPoint->radius)
		return refuse(because(
		    Reason::HullTooLarge,
		    {gateName, Jettison::Sim::ReasonArgument::Integer(std::llround(jumpPoint->radius))}));
	if (std::optional<Jettison::Sim::Reason> reason = Refuses(registry, ship, *toll))
		return refuse(std::move(*reason));

	if (Jettison::Transit::Free(registry.get<Gate>(command.gate)) && InService(registry, command.gate))
		return Clear(world, command.gate, ship, *toll);
	world.Events().Emit(
	    TransitQueued{
	        ship, command.gate, Jettison::Transit::Wait<Gate, Transit>(registry, command.gate, ship)});
}


void Gates::Clear(
    Jettison::Sim::SimWorld &world, entt::entity gate, entt::entity ship, std::int64_t toll)
{
	const std::uint64_t lapses = world.Clock().Step() + Jettison::Time::StepsFor(
	                                                        kClearanceSeconds, world.FixedStep(),
	                                                        Jettison::Time::StepRounding::Up, 1)
	                                                        .value();
	entt::registry &registry = world.Registry();
	Jettison::Transit::Hold<Gate, Transit>(registry, gate, ship, lapses);

	// From its waiting place into the ring.
	if (auto *flight = registry.try_get<Destination>(ship);
	    flight && flight->entity == gate && flight->offset != glm::dvec3{0.0})
	{
		Destination ring;
		ring.entity = gate;
		*flight = std::move(ring);
	}
	world.Events().Emit(TransitCleared{ship, gate, toll, lapses});
}


void Gates::Send(Jettison::Sim::SimWorld &world, entt::entity gate, entt::entity ship)
{
	entt::registry &registry = world.Registry();
	const std::string jumpPoint = registry.get<Gate>(gate).jumpPoint;
	const std::int64_t toll = TollThrough(registry, gate).value_or(0);
	Jettison::Transit::GiveUp<Gate, Transit>(registry, ship);
	if (std::optional<Jettison::Sim::Reason> reason = Refuses(registry, ship, toll))
	{
		world.Events().Emit(GatePassed{ship, gate, std::move(*reason)});
		return;
	}

	// The lanes refuse it with a reason of their own, should they.
	world.Apply(EnterLane{{}, ship, jumpPoint});
	if (!registry.all_of<OnLane>(ship))
		return;
	if (m_rule.charge)
		m_rule.charge(registry, ship, toll);
	world.Events().Emit(TransitSent{ship, gate, toll});
}


void Gates::Serve(Jettison::Sim::SimWorld &world, entt::entity gate)
{
	entt::registry &registry = world.Registry();

	// Priced only with a ship to offer it to.
	if (const Gate &state = registry.get<const Gate>(gate);
	    state.holder != entt::null || state.queue.empty() || !InService(registry, gate))
		return;
	const std::optional<std::int64_t> toll = TollThrough(registry, gate);
	Jettison::Transit::Serve<Gate, Transit>(
	    registry, gate,
	    [&](entt::entity ship)
	    {
		    if (std::optional<Jettison::Sim::Reason> reason =
		            toll ? Refuses(registry, ship, *toll)
		                 : Jettison::Sim::MakeReason(Reason::LeadsNowhere, {Named(registry, gate)}))
		    {
			    StandDown(registry, ship, gate);
			    world.Events().Emit(TransitRefused{ship, gate, std::move(*reason)});
		    }
		    else
			    Clear(world, gate, ship, *toll);
	    });
}


void Gates::Release(Jettison::Sim::SimWorld &world, const ReleaseTransit &command)
{
	entt::registry &registry = world.Registry();
	const entt::entity ship = command.ship;
	const auto refuse = [&](Reason reason)
	{ world.Events().Emit(TransitRefused{ship, entt::null, Jettison::Sim::MakeReason(reason, {})}); };
	if (!registry.valid(ship))
		return refuse(Reason::NoSuchEntity);
	if (!Jettison::Sim::MayCommand(registry, ship, command.sender))
		return refuse(Reason::NotController);
	const auto *claim = registry.try_get<Transit>(ship);
	if (!claim)
		return refuse(Reason::NotQueued);
	const entt::entity gate = claim->slot;
	Jettison::Transit::GiveUp<Gate, Transit>(registry, ship);
	StandDown(registry, ship, gate);
	world.Events().Emit(TransitLapsed{ship, gate});
}


void Gates::Place(entt::registry &registry, entt::entity gate) const
{
	const std::vector<entt::entity> &queue = registry.get<const Gate>(gate).queue;
	const Space::Body *jumpPoint = queue.empty() ? nullptr : JumpPointOf(registry, gate);
	if (!jumpPoint)
		return;

	// Out along the ring's X axis, its Y the way it faces (RingShape).
	// shortcut: a place is not checked against what else is there, which steering holds it off; check
	// it (Transit::ClearPlace) once a station or wreck stands beside a gate.
	double out = jumpPoint->radius;
	for (const entt::entity ship : queue)
	{
		const double radius =
		    m_physics.ShapeRadius(registry.get<const Jettison::Physics::Body>(ship).shape);
		out += kWaitingClearance + radius;
		const glm::dvec3 offset{out, -kWaitingStandoff, 0.0};
		out += radius;
		if (!registry.all_of<Steered>(ship) || registry.all_of<Jettison::Sim::Helm>(ship))
			continue;
		if (const auto *flight = registry.try_get<const Destination>(ship);
		    flight && flight->entity == gate && flight->offset == offset)
			continue;
		Destination place;
		place.entity = gate;
		place.offset = offset;
		registry.emplace_or_replace<Destination>(ship, std::move(place));
	}
}


void Gates::Step(Jettison::Sim::SimWorld &world)
{
	entt::registry &registry = world.Registry();
	const std::vector<entt::entity> gates = Jettison::Sim::InEntityOrder<Gate>(registry);

	// 1. What a ship can no longer hold.
	for (const auto [ship, gate] : Jettison::Transit::DropGone<Gate>(registry, gates))
		world.Events().Emit(TransitLapsed{ship, gate});
	for (const entt::entity ship : Jettison::Sim::InEntityOrder<Transit>(registry))
	{
		const entt::entity gate = registry.get<Transit>(ship).slot;
		if (registry.valid(gate) && registry.all_of<Gate>(gate) && AtGate(registry, ship, gate) &&
		    !registry.all_of<Cruising>(ship))
			continue;
		Jettison::Transit::GiveUp<Gate, Transit>(registry, ship);
		world.Events().Emit(TransitLapsed{ship, gate});
	}
	for (const entt::entity gate : gates)
		if (const entt::entity ship = registry.get<const Gate>(gate).holder;
		    ship != entt::null && !InService(registry, gate))
		{
			Jettison::Transit::GiveUp<Gate, Transit>(registry, ship);
			world.Events().Emit(TransitLapsed{ship, gate});
		}

	// 2. Through the rings: each cleared ship touching its gate's sent, and every other body that has
	// begun to touch one passing through.
	const Jettison::Transit::Crossings crossings =
	    Jettison::Transit::Crossed<Gate>(registry, m_physics, gates);
	for (const auto [gate, ship] : crossings.through)
		Send(world, gate, ship);
	for (const auto [gate, ship] : crossings.passed)
		world.Events().Emit(
		    GatePassed{
		        ship, gate, Jettison::Sim::MakeReason(Reason::NotCleared, {Named(registry, gate)})});

	// 3. Clearances lapsed unused, as the step ends.
	for (const auto [ship, gate] :
	     Jettison::Transit::Lapse<Gate, Transit>(registry, gates, world.Clock().Step() + 1))
		world.Events().Emit(TransitLapsed{ship, gate});

	// 4. The next in each free gate's queue.
	for (const entt::entity gate : gates)
		Serve(world, gate);

	// 5. The rest to their places.
	for (const entt::entity gate : gates)
		Place(registry, gate);
}
} // namespace Manifest::Space
