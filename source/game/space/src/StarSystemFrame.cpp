#include <manifest/space/StarSystemFrame.h>

#include <glm/geometric.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

#include <jettison/physics/Components.h>
#include <jettison/physics/PhysicsWorld.h>
#include <jettison/sim/SimWorld.h>
#include <jettison/sim/Snapshot.h>

namespace Manifest::Space
{
namespace
{
// A body that pulls, where it is at a time.
struct Well
{
	glm::dvec3 position;
	double gravitationalParameter;
	double radius;
};


class StarSystemFrame final : public Jettison::Physics::FrameModel
{
  public:
	explicit StarSystemFrame(Space::StarSystem system) : m_system{std::move(system)}
	{
		for (std::size_t body = 0; body < m_system.bodies.size(); ++body)
			if (m_system.bodies[body].gravitationalParameter > 0.0)
				m_pulling.push_back(body);
	}


	bool HasBody(std::string_view body) const override
	{
		return m_system.Find(body) >= 0;
	}


	Jettison::Sim::Transform BodyAt(std::string_view body, double simSeconds) const override
	{
		const auto index = static_cast<std::size_t>(m_system.Find(body));
		Placed &placed = At(simSeconds);
		std::optional<Jettison::Sim::Transform> &transform = placed.bodies[index];
		if (!transform)
			transform.emplace(
			    Position(placed, index),
			    Space::BodyOrientation(
			        m_system, index, simSeconds, [&](std::size_t of) { return Position(placed, of); }));
		return *transform;
	}


	std::function<glm::dvec3(const glm::dvec3 &)> GravityAt(double simSeconds) const override
	{
		std::vector<Well> wells;
		wells.reserve(m_pulling.size());
		Placed &placed = At(simSeconds);
		for (const std::size_t body : m_pulling)
			wells.push_back(
			    {Position(placed, body), m_system.bodies[body].gravitationalParameter,
			     m_system.bodies[body].radius});
		return [wells = std::move(wells)](const glm::dvec3 &position)
		{
			glm::dvec3 acceleration{0.0};
			for (const Well &well : wells)
			{
				const glm::dvec3 towards = well.position - position;
				const double distance = glm::length(towards);
				if (distance <= 0.0)
					continue;

				// Inside the body, the mass within the distance pulls, as a uniform sphere's does, so
				// the pull falls to nothing at the centre rather than growing without bound.
				const double reach = std::max(distance, well.radius);
				acceleration += towards * (well.gravitationalParameter / (reach * reach * reach));
			}
			return acceleration;
		};
	}

  private:
	// The bodies placed at a time, each the first time physics asks for it or for a body it orbits or
	// a gate faces: a step asks for each station and gate several times, at its start and its end, for
	// the bodies that pull, and for no other.
	struct Placed
	{
		double simSeconds{0.0};
		std::vector<std::optional<glm::dvec3>> positions;
		std::vector<std::optional<Jettison::Sim::Transform>> bodies;
	};


	// The body's position, its parent's and the orbit's summed as EvaluateSystem and EvaluateBody sum
	// them, so to the bit theirs.
	glm::dvec3 Position(Placed &placed, std::size_t body) const
	{
		std::optional<glm::dvec3> &position = placed.positions[body];
		if (!position)
		{
			const int parent = m_system.bodies[body].parentIndex;
			const glm::dvec3 from =
			    parent < 0 ? glm::dvec3{0.0} : Position(placed, static_cast<std::size_t>(parent));
			position = from + Space::Evaluate(m_system.bodies[body].orbit, placed.simSeconds);
		}
		return *position;
	}


	Placed &At(double simSeconds) const
	{
		for (Placed &placed : m_placed)
			if (!placed.bodies.empty() && placed.simSeconds == simSeconds)
				return placed;
		std::ranges::rotate(m_placed, m_placed.begin() + 1);
		Placed &placed = m_placed.back();
		placed.simSeconds = simSeconds;
		placed.positions.assign(m_system.bodies.size(), std::nullopt);
		placed.bodies.assign(m_system.bodies.size(), std::nullopt);
		return placed;
	}


	Space::StarSystem m_system;

	// The bodies that pull, in the system's order, which their pulls are summed in.
	std::vector<std::size_t> m_pulling;

	// The last times asked for, the newest last; physics asks on the thread that steps its world.
	mutable std::array<Placed, 2> m_placed;
};
} // namespace


void DefineStarSystem(Jettison::Physics::PhysicsWorld &physics, Space::StarSystem system)
{
	if (system.name.empty() || system.bodies.empty())
		throw std::invalid_argument{"Space: a star system needs a name and bodies"};
	for (std::size_t body = 1; body < system.bodies.size(); ++body)
		if (system.bodies[body].parentIndex < 0)
			throw std::invalid_argument{std::format(
			    "Space: star system '{}' is not resolved: '{}' has no parent", system.name,
			    system.bodies[body].name)};
	const std::uint64_t frame = Jettison::Sim::FrameId(system.name);
	if (physics.HasFrame(frame))
		throw std::invalid_argument{
		    std::format("Space: star system '{}' is already defined", system.name)};
	physics.DefineFrame(frame, std::make_unique<StarSystemFrame>(std::move(system)));
}


void AttachGateSites(
    Jettison::Sim::SimWorld &world, Jettison::Physics::PhysicsWorld &physics,
    Space::StarSystems systems)
{
	Space::RegisterSystemTypes();
	physics.AttachRunTimeFrames(
	    world,
	    [systems = std::move(systems)](const entt::registry &registry, entt::entity holder)
	        -> std::unique_ptr<const Jettison::Physics::FrameModel>
	    {
		    const std::uint64_t frame =
		        registry.get<const Jettison::Physics::RunTimeFrame>(holder).frame;
		    const Space::StarSystem *pDefinition = systems.Find(frame);
		    const auto *pSites = registry.try_get<const GateSites>(holder);
		    const auto *pGenerated = registry.try_get<const GeneratedSystem>(holder);

		    // A defined system with its sites, or one generated (L12) with any added to it.
		    if (pDefinition ? !pSites || pGenerated : !pGenerated)
			    throw std::invalid_argument{std::format(
			        "Space: frame {:#x} is held as no star system's with its gate sites", frame)};
		    return std::make_unique<StarSystemFrame>(WithSites(
		        pDefinition ? *pDefinition : pGenerated->system,
		        pSites ? pSites->sites : std::vector<Body>{}));
	    });
	world.RegisterComponent<GateSites>();
	world.RegisterComponent<GeneratedSystem>();
}
} // namespace Manifest::Space
