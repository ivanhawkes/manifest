#pragma once

#include <span>
#include <string_view>

#include <entt/entt.hpp>
#include <glm/vec4.hpp>

#include <manifest/client/ShipLook.h>

namespace Jettison::Physics
{
struct Thrust;
}

namespace Manifest::Client
{
// The model drawn in each nozzle: a bell of mouth radius one at its origin, facing -Z, dark outside and
// glowing within, so that its material's glow is the draw's own (Scene::MeshComponent::emissiveScale)
// and one nozzle warms alone.
inline constexpr std::string_view kNozzleModel = "models/ships/nozzle/nozzle.glb";

// The share of its thrust below which a port is taken as not firing: what flight assist trims a ship
// held still by.
inline constexpr float kIdleFiring = 0.02f;

// A port of a ship's look as the scene shows it: the entity that is its nozzle's glowing part and the
// emitter of its plume or puff, and how warm that nozzle is.
struct ShownPort
{
	ThrusterPort port;
	entt::entity part{entt::null};
	float warmth{0.0f};
};

// The port's part made on the ship's proxy, for a ship of the length in metres, firing nothing: a built
// entity whose model has still to be given its rig, and which the caller takes away.
ShownPort MakePort(entt::registry &scene, entt::entity proxy, const ThrusterPort &port, double length);

// The ports brought to what the ship's thrusters fired: each plume and puff as dense as its port fires,
// its particles at rest in the frame of the scene's entity given; and each nozzle's warmth moved on by
// the seconds.
void ShowThrust(
    entt::registry &scene, std::span<ShownPort> ports, const Jettison::Physics::Thrust &thrust,
    entt::entity frame, double seconds);

// A nozzle's glow at the warmth, on its material's white: dull red when barely warm, near white hot.
glm::vec4 GlowOf(float warmth);

// How warm the main engines show together, from 0 to 1: their mean, 0 for a ship with none.
double EngineWarmth(std::span<const ShownPort> ports);
} // namespace Manifest::Client
