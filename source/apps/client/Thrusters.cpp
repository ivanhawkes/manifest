#include "Thrusters.h"

#include <cstdint>
#include <utility>

#include <glm/common.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <jettison/physics/Flight.h>
#include <jettison/scene/CameraRigs.h>
#include <jettison/scene/Components.h>

namespace Manifest::Client
{
namespace
{
namespace Scene = Jettison::Scene;

// The share of its thrust below which a port is taken as not firing: what flight assist trims a ship
// held still by.
constexpr float kIdleFiring = 0.02f;

// A nozzle's glow at rest, as a share of its full glow.
constexpr float kIdleGlow = 0.03f;
constexpr glm::vec3 kDullGlow{1.0f, 0.22f, 0.05f};
constexpr glm::vec3 kHotGlow{1.0f, 0.66f, 0.34f};

// A plume or a puff at full, its lengths in radii of the nozzle's mouth so every size of ship has the
// same: its births a second and its brightness at birth in the HDR target's units, the share of that
// brightness left as it barely fires; its particles' seconds and speed, the cone they leave in, and
// their diameters as they are born and die. No drag and no stretch: both follow a particle's speed in
// the station's frame, the ship's own in it, and would sweep the exhaust of a fast ship back over it.
struct Exhaust
{
	float rate;
	float intensity;
	float lifetime;
	float speed;
	float spread;
	glm::vec2 size;
	glm::vec3 colour;
	glm::vec3 colourEnd;
	std::uint32_t capacity;
};
constexpr float kFaintest = 0.4f;
constexpr float kLifetimeJitter = 0.4f;
constexpr float kSpeedJitter = 0.3f;

// Born within half the mouth's radius of its middle, so none shows through the nozzle's wall.
constexpr float kBirthRadius = 0.5f;

// Hot gas: its core, of a hundred-odd overlapping, white, its edges the engine's blue.
constexpr Exhaust kPlume{
    480.0f, 0.3f, 0.35f, 75.0f, 0.06f, {1.6f, 4.0f}, {0.55f, 0.75f, 1.0f}, {0.25f, 0.35f, 1.0f}, 192};

// Cold gas, short and faint beside a plume.
constexpr Exhaust kPuff{
    240.0f, 0.16f, 0.25f, 95.0f, 0.2f, {1.6f, 9.0f}, {0.9f, 0.93f, 1.0f}, {0.7f, 0.75f, 0.85f}, 64};

const Exhaust &ExhaustOf(const ThrusterPort &port)
{
	return port.kind == PortKind::Engine ? kPlume : kPuff;
}

} // namespace


ShownPort MakePort(entt::registry &scene, entt::entity proxy, const ThrusterPort &port, double length)
{
	const auto radius = static_cast<float>(port.radius * length);
	const entt::entity part = scene.create();
	scene.emplace<Scene::BuiltComponent>(part);
	scene.emplace<Scene::TransformComponent>(part, glm::dvec3{0.0}, glm::vec3{0.0f}, glm::vec3{radius});
	scene.emplace<Scene::PlacementComponent>(part, port.at * length, Scene::LookRotation(port.exhaust));
	scene.emplace<Scene::ParentComponent>(part, proxy);
	Scene::MeshComponent mesh;
	mesh.model = kNozzleModel;
	mesh.emissiveScale = GlowOf(0.0f);
	scene.emplace<Scene::MeshComponent>(part, std::move(mesh));

	const Exhaust &exhaust = ExhaustOf(port);
	Scene::ParticleEmitterComponent emitter;
	emitter.active = false;
	emitter.lifetime = exhaust.lifetime;
	emitter.lifetimeJitter = kLifetimeJitter;
	emitter.speed = exhaust.speed * radius;
	emitter.speedJitter = kSpeedJitter;
	emitter.spread = exhaust.spread;
	emitter.radius = kBirthRadius * radius;
	emitter.size = exhaust.size * radius;
	emitter.color = {exhaust.colour, exhaust.intensity};
	emitter.colorEnd = {exhaust.colourEnd, 0.0f};
	emitter.capacity = exhaust.capacity;
	emitter.seed = entt::to_integral(part) + 1u;
	scene.emplace<Scene::ParticleEmitterComponent>(part, emitter);
	return {port, part, 0.0f};
}


void ShowThrust(
    entt::registry &scene, std::span<ShownPort> ports, const Jettison::Physics::Thrust &thrust,
    entt::entity frame, double seconds)
{
	for (ShownPort &shown : ports)
	{
		const float firing = PortFiring(shown.port, thrust);
		const Exhaust &exhaust = ExhaustOf(shown.port);
		auto &emitter = scene.get<Scene::ParticleEmitterComponent>(shown.part);
		emitter.active = firing > kIdleFiring;
		emitter.rate = exhaust.rate * firing;
		emitter.color.a = exhaust.intensity * glm::mix(kFaintest, 1.0f, firing);
		emitter.frame = frame;
		shown.warmth = Warmed(shown.warmth, firing, seconds);
		scene.get<Scene::MeshComponent>(shown.part).emissiveScale = GlowOf(shown.warmth);
	}
}


glm::vec4 GlowOf(float warmth)
{
	// Metal's glow rises steeply with its heat, and it is red until it is nearly at its hottest.
	const float glow = warmth * warmth;
	return {glm::mix(kDullGlow, kHotGlow, glow), glm::mix(kIdleGlow, 1.0f, glow)};
}


double EngineWarmth(std::span<const ShownPort> ports)
{
	double warmth = 0.0;
	int engines = 0;
	for (const ShownPort &shown : ports)
		if (shown.port.kind == PortKind::Engine)
		{
			warmth += shown.warmth;
			++engines;
		}
	return engines > 0 ? warmth / engines : 0.0;
}
} // namespace Manifest::Client
