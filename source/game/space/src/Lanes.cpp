#include <manifest/space/Lanes.h>

#include <glm/geometric.hpp>

#include <jettison/core/Assert.h>

#include <jettison/ai/Steering.h>
#include <manifest/space/Cruise.h>
#include <manifest/space/Gates.h>
#include <manifest/space/Types.h>

#include <jettison/physics/Components.h>
#include <jettison/physics/Flight.h>
#include <jettison/physics/PhysicsWorld.h>
#include <jettison/sim/SimWorld.h>
#include <jettison/sim/Snapshot.h>
#include <jettison/time/FixedStep.h>
#include <jettison/transit/Link.h>
#include <jettison/transit/Path.h>
#include <jettison/transit/Portal.h>

#include <algorithm>
#include <format>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>


namespace Manifest::Space
{
using Jettison::Ai::Destination;
using Jettison::Ai::Steered;


LaneTravel &LaneTravel::Attach(
    Jettison::Sim::SimWorld &world, const Jettison::Physics::PhysicsWorld &physics)
{
	RegisterTypes();

	// Shared by the command and the system, which the world keeps for as long as it lives.
	std::shared_ptr<LaneTravel> lanes{new LaneTravel{physics}};
	world.RegisterComponent<OnLane>();
	// The stargate pairs joined while the world runs (L09), saved with it: ExitThrough's links.
	world.RegisterComponent<Jettison::Transit::Link>();
	world.RegisterCommand<EnterLane>([lanes](Jettison::Sim::SimWorld &target, const EnterLane &command)
	                                 { lanes->Enter(target, command); });
	world.RegisterSystem(
	    {std::string{kSystemName},
	     Jettison::Ecs::TickPhase::Simulation,
	     Jettison::Ecs::Access::Of<Jettison::Physics::Body>()
	         .Writing<
	             OnLane, Jettison::Sim::InFrame, Jettison::Sim::Transform,
	             Jettison::Physics::LocalFrame, Jettison::Physics::FlightControls>(),
	     {std::string{Jettison::Physics::PhysicsWorld::kSystemName}},
	     [lanes, &world](entt::registry & /*registry*/, double /*fixedStep*/) { lanes->Arrive(world); },
	     {},
	     // Jettison::Dock::Docks::kSystemName: space does not depend on dock, nor dock on space.
	     {"dock"}},
	    // Until the step an arrival ends at, nothing on a lane changes.
	    {.next = Jettison::Transit::NextArrival<OnLane>});
	return *lanes;
}


void LaneTravel::SetGalaxy(Space::Galaxy galaxy)
{
	m_galaxy = std::move(galaxy);
}


void LaneTravel::DefineStarSystem(Space::StarSystem system)
{
	m_systems.Define(std::move(system));
}


bool LaneTravel::HasStarSystem(std::uint64_t system) const
{
	return m_systems.Find(system) != nullptr;
}


void LaneTravel::Enter(Jettison::Sim::SimWorld &world, const EnterLane &command) const
{
	entt::registry &registry = world.Registry();
	const auto refuse = [&](Reason reason, std::vector<Jettison::Sim::ReasonArgument> arguments = {})
	{
		world.Events().Emit(
		    LaneRefused{
		        command.entity, command.jumpPoint,
		        Jettison::Sim::MakeReason(reason, std::move(arguments))});
	};
	if (const std::optional<Reason> reason = TravellerRefusal(registry, command.entity, command.sender))
		return refuse(*reason);
	const auto *inSystem = registry.try_get<const Jettison::Sim::InFrame>(command.entity);
	if (!m_galaxy)
		return refuse(Reason::NoGalaxy);
	const auto system = std::ranges::find(
	    m_galaxy->systems, inSystem->frame,
	    [](const Space::GalaxySystem &entry) { return Jettison::Sim::FrameId(entry.name); });
	if (system == m_galaxy->systems.end())
		return refuse(Reason::SystemNotInGalaxy);
	const std::optional<Space::Exit> exit = Space::ExitThrough(
	    *m_galaxy, registry, static_cast<std::size_t>(system - m_galaxy->systems.begin()),
	    command.jumpPoint);
	if (!exit)
		return refuse(
		    Reason::NoLane, {Jettison::Sim::ReasonArgument::Identifier(system->name),
		                     Jettison::Sim::ReasonArgument::Identifier(command.jumpPoint)});
	const std::uint64_t destination = Jettison::Sim::FrameId(m_galaxy->systems[exit->destination].name);
	const Space::StarSystem *pDestination = m_systems.Find(destination, registry);
	if (!pDestination)
		return refuse(
		    Reason::ArrivalUndefined,
		    {Jettison::Sim::ReasonArgument::Identifier(m_galaxy->systems[exit->destination].name)});

	// As far apart as the two ends are now, for a lane within the system.
	double metres = 0.0;
	if (destination == inSystem->frame)
	{
		const Space::StarSystem &within = *pDestination;
		const auto place = [&](std::string_view jumpPoint)
		{
			const int body = within.Find(jumpPoint);
			JETTISON_VERIFY(body >= 0);
			return Space::EvaluateBody(within, static_cast<std::size_t>(body), world.Clock().Now());
		};
		metres = glm::distance(place(command.jumpPoint), place(exit->arrival));
	}
	// A joined pair's are its link's own.
	const double seconds =
	    exit->lane == Space::kJoinedLink
	        ? exit->transitSeconds
	        : Space::PassageOf(*m_galaxy, m_galaxy->lanes[exit->lane], metres).seconds;
	const OnLane lane{
	    inSystem->frame, command.jumpPoint, destination, std::string{exit->arrival},
	    world.Clock().Step() +
	        Jettison::Time::StepsFor(seconds, world.FixedStep(), Jettison::Time::StepRounding::Up, 1)
	            .value()};
	registry.emplace_or_replace<OnLane>(command.entity, lane);

	// Where it was going is in the system it left.
	Jettison::Transit::Depart(registry, command.entity);
	world.Events().Emit(LaneEntered{command.entity, lane, seconds});
}


void LaneTravel::Arrive(Jettison::Sim::SimWorld &world) const
{
	entt::registry &registry = world.Registry();

	// The step being run ends at the next count.
	const std::vector<entt::entity> arriving =
	    Jettison::Transit::Arriving<OnLane>(registry, world.Clock().Step() + 1);
	if (arriving.empty())
		return;

	// Every arrival is placed before any is made, so a step that cannot place one changes nothing.
	const double endsAt = world.Clock().TimeAt(world.Clock().Step() + 1);
	std::vector<std::uint64_t> destinations;
	std::vector<Jettison::Transit::Exit> exits;
	for (const entt::entity entity : arriving)
	{
		const OnLane &lane = registry.get<const OnLane>(entity);
		const Space::StarSystem *pSystem = m_systems.Find(lane.to, registry);
		const int found = pSystem ? pSystem->Find(lane.arrival) : -1;
		if (found < 0 ||
		    pSystem->bodies[static_cast<std::size_t>(found)].kind != Space::BodyKind::JumpPoint)
			throw std::invalid_argument{std::format(
			    "Ai: entity {:#x} arrives at '{}' in a system {}", entt::to_integral(entity),
			    lane.arrival, pSystem ? "without that jump point" : "not defined")};
		const Space::StarSystem &starSystem = *pSystem;
		const auto body = static_cast<std::size_t>(found);
		const int parent = starSystem.bodies[body].parentIndex;
		const bool atStation =
		    parent >= 0 &&
		    starSystem.bodies[static_cast<std::size_t>(parent)].kind == Space::BodyKind::Station;
		const glm::dquat facing = Space::JumpPointFacing(starSystem, body, endsAt);
		destinations.push_back(lane.to);

		// Out ahead of the ring, clear of its sensor, so the gate does not see it pass through.
		exits.push_back(
		    {{Space::EvaluateBody(starSystem, body, endsAt), facing},
		     atStation ? starSystem.bodies[static_cast<std::size_t>(parent)].name : lane.arrival,
		     Gates::kRingDepth / 2.0});
	}
	Jettison::Transit::ComeOut(registry, m_physics, arriving, destinations, exits, kArrivalClearance);

	for (const entt::entity entity : arriving)
	{
		const OnLane lane = registry.get<const OnLane>(entity);
		registry.remove<OnLane>(entity);
		world.Events().Emit(LaneLeft{entity, lane.to, lane.arrival});
	}
}
} // namespace Manifest::Space
