#include "CabinThrow.h"

#include <string>
#include <utility>

#include <glm/vec4.hpp>

#include <jettison/scene/CameraRigs.h>
#include <jettison/scene/Components.h>

#include "CabinButtons.h"
#include "SceneParts.h"

namespace Manifest::Client
{
namespace
{
namespace Scene = Jettison::Scene;

constexpr std::string_view kOnClip = "on";
constexpr std::string_view kOffClip = "off";

// Past the clips' ends, where the control is at rest and nothing is heard.
constexpr float kThrownSeconds = 1.0f;

// The lens: lit, and enough to be found by when it is not or pointed at.
constexpr float kLensOn = 0.5f;
constexpr float kLensOff = 0.12f;
constexpr float kLensPointed = 0.4f;
} // namespace


CabinThrow::Made CabinThrow::Make(
    entt::registry &scene, entt::entity proxy, const CabinSwitch &at, double length, const Kind &kind)
{
	m_pKind = &kind;
	m_made.socket = MakeNode(scene, proxy, at.at * length, Scene::LookRotation(at.facing));
	Scene::MeshComponent mesh;
	mesh.model = kind.model;
	m_made.thrown = MakePart(scene, m_made.socket, glm::dvec3{0.0}, glm::vec3{1.0f}, std::move(mesh));
	Scene::ClipPlayerComponent player;
	player.file = kind.clips;
	player.clip = kOnClip;
	player.nodes.push_back({std::string{kind.node}, m_made.thrown});
	player.time = kThrownSeconds;
	scene.emplace<Scene::ClipPlayerComponent>(m_made.thrown, std::move(player));
	return m_made;
}


bool CabinThrow::In(const entt::registry &scene) const
{
	return scene.valid(m_made.thrown);
}


void CabinThrow::Throw(entt::registry &scene, bool on)
{
	auto &player = scene.get<Scene::ClipPlayerComponent>(m_made.thrown);
	player.clip = on ? kOnClip : kOffClip;
	player.time = 0.0f;
}


void CabinThrow::Set(entt::registry &scene, bool on) const
{
	if (On(scene) == on)
		return;
	auto &player = scene.get<Scene::ClipPlayerComponent>(m_made.thrown);
	player.clip = on ? kOnClip : kOffClip;
	player.time = kThrownSeconds;
}


bool CabinThrow::On(const entt::registry &scene) const
{
	return scene.get<Scene::ClipPlayerComponent>(m_made.thrown).clip == kOnClip;
}


bool CabinThrow::OnItsWay(const entt::registry &scene) const
{
	const auto &player = scene.get<Scene::ClipPlayerComponent>(m_made.thrown);
	return player.playing && player.problem.empty() && player.time < m_pKind->contactSeconds;
}


void CabinThrow::Light(entt::registry &scene, bool lit, bool pointed) const
{
	scene.get<Scene::MeshComponent>(m_made.thrown).emissiveScale =
	    glm::vec4{glm::vec3{1.0f}, (lit ? kLensOn : kLensOff) + (pointed ? kLensPointed : 0.0f)};
}


bool CabinThrow::Under(const entt::registry &scene, const Jettison::Math::DRay &ray) const
{
	return In(scene) && Meets(scene, m_made.socket, ray, m_pKind->reach).has_value();
}
} // namespace Manifest::Client
