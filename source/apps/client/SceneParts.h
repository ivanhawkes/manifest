#pragma once

#include <string_view>
#include <utility>

#include <entt/entt.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/vec3.hpp>

#include <jettison/scene/Components.h>
#include <jettison/scene/Shape.h>

namespace Manifest::Client
{
// Half of a box's sides: the scale of the engine's unit box, which runs from -1 to 1.
inline constexpr double kHalf = 0.5;

// The colours of a station's machinery, few, since each is a draw of its own: its frames, what moves on
// them, and what grips and rolls.
inline constexpr glm::vec3 kFrameColour{0.36f, 0.37f, 0.4f};
inline constexpr glm::vec3 kArmColour{0.86f, 0.62f, 0.1f};
inline constexpr glm::vec3 kJawColour{0.07f, 0.07f, 0.08f};

// A built entity with nothing drawn, at the place and turned the way given in its parent's axes.
inline entt::entity MakeNode(
    entt::registry &scene, entt::entity parent, const glm::dvec3 &place, const glm::dquat &turn)
{
	const entt::entity node = scene.create();
	scene.emplace<Jettison::Scene::BuiltComponent>(node);
	scene.emplace<Jettison::Scene::TransformComponent>(node);
	scene.emplace<Jettison::Scene::PlacementComponent>(node, place, turn);
	scene.emplace<Jettison::Scene::ParentComponent>(node, parent);
	return node;
}


// A built entity on a parent: a shape of that centre and half its size in the parent's axes, turned by
// the radians given about them, or a model.
inline entt::entity MakePart(
    entt::registry &scene, entt::entity parent, const glm::dvec3 &centre, const glm::vec3 &scale,
    Jettison::Scene::MeshComponent mesh, const glm::vec3 &rotation = glm::vec3{0.0f})
{
	const entt::entity part = scene.create();
	scene.emplace<Jettison::Scene::BuiltComponent>(part);
	scene.emplace<Jettison::Scene::TransformComponent>(part, centre, rotation, scale);
	scene.emplace<Jettison::Scene::ParentComponent>(part, parent);
	scene.emplace<Jettison::Scene::MeshComponent>(part, std::move(mesh));
	return part;
}


// A shape in the colour, or in the material's look tinted by it.
inline Jettison::Scene::MeshComponent ShapeOf(
    Jettison::Scene::Shape shape, const glm::vec3 &colour, std::string_view material = {})
{
	Jettison::Scene::MeshComponent mesh;
	mesh.shape = shape;
	mesh.color = colour;
	mesh.material = material;
	return mesh;
}
} // namespace Manifest::Client
