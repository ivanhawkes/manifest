#include "CabinLamps.h"

#include <string_view>
#include <utility>

#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/vec4.hpp>

#include <jettison/scene/CameraRigs.h>
#include <jettison/scene/Components.h>

#include "SceneParts.h"

namespace Manifest::Client
{
namespace
{
namespace Scene = Jettison::Scene;

constexpr std::string_view kFittingMaterial = "materials/ships/ship-cabin-light.material.yaml";

// How far a fitting stands out of what it is on, in metres.
constexpr float kFittingDepth = 0.005f;

// The lamps are a warm white, low as a cabin's are at night, and the screens the blue grey of their
// words (cabin.rcss).
constexpr glm::vec3 kLampColour{1.0f, 0.78f, 0.55f};
constexpr glm::vec3 kScreenColour{0.5f, 0.68f, 0.9f};

// What each would light a surface facing it by, as far off as its light reaches were it not cut off
// there: with the reach a share of the ship's length, a cabin of any size is lit alike.
constexpr double kLampLevel = 1.5;
constexpr double kScreenLevel = 0.25;

// A lamp's light leaves it in a cone, by its half-angles in radians, so that none is on what the lamp
// is fixed to.
constexpr float kInnerCone = 1.0f;
constexpr float kOuterCone = 1.5f;

glm::dquat TurnOf(const CabinLamp &lamp)
{
	return Scene::LookRotation(lamp.facing, glm::cross(lamp.along, lamp.facing));
}


std::vector<entt::entity> MakeFittingsIn(
    entt::registry &scene, entt::entity proxy, const std::vector<CabinLamp> &lamps, double length,
    const glm::vec3 &colour)
{
	std::vector<entt::entity> fittings;
	for (const CabinLamp &lamp : lamps)
	{
		if (lamp.width <= 0.0)
			continue;
		const entt::entity fitting =
		    fittings.emplace_back(MakeNode(scene, proxy, lamp.at * length, TurnOf(lamp)));
		scene.get<Scene::TransformComponent>(fitting).scale =
		    glm::vec3{
		        glm::dvec3{glm::length(lamp.along) * length, lamp.width * length, kFittingDepth}} *
		    static_cast<float>(kHalf);
		Scene::MeshComponent mesh = ShapeOf(Scene::Shape::Box, glm::vec3{1.0f}, kFittingMaterial);
		mesh.emissiveScale = glm::vec4{colour, lamp.glow};
		scene.emplace<Scene::MeshComponent>(fitting, std::move(mesh));
	}
	return fittings;
}


std::vector<entt::entity> MakeLights(
    entt::registry &scene, entt::entity proxy, const std::vector<CabinLamp> &lamps, double length,
    const glm::vec3 &colour, double level, bool castsShadows)
{
	std::vector<entt::entity> lights;
	for (const CabinLamp &lamp : lamps)
	{
		if (lamp.reach <= 0.0)
			continue;
		const double reach = lamp.reach * length;
		Scene::LightComponent light;
		light.type = Scene::LightType::Spot;
		light.color = colour;
		light.intensity = static_cast<float>(level * reach * reach);
		light.range = static_cast<float>(reach);
		light.innerConeAngle = kInnerCone;
		light.outerConeAngle = kOuterCone;
		light.castsShadows = castsShadows;
		scene.emplace<Scene::LightComponent>(
		    lights.emplace_back(MakeNode(scene, proxy, lamp.at * length, TurnOf(lamp))), light);
	}
	return lights;
}
} // namespace


std::vector<entt::entity> MakeFittings(
    entt::registry &scene, entt::entity proxy, const std::vector<CabinLamp> &lamps, double length)
{
	return MakeFittingsIn(scene, proxy, lamps, length, kLampColour);
}


CabinLamps::Made CabinLamps::Make(
    entt::registry &scene, entt::entity proxy, const ShipLook &look, std::vector<entt::entity> fittings,
    double length)
{
	Made made;
	for (const entt::entity fitting : fittings)
		m_fittings.push_back({fitting, scene.get<Scene::MeshComponent>(fitting).emissiveScale.a});
	m_lights = MakeLights(scene, proxy, look.lamps, length, kLampColour, kLampLevel, true);
	made.parts = MakeFittingsIn(scene, proxy, look.glows, length, kScreenColour);
	const std::vector<entt::entity> screens =
	    MakeLights(scene, proxy, look.glows, length, kScreenColour, kScreenLevel, false);
	made.parts.insert(made.parts.end(), screens.begin(), screens.end());
	made.parts.insert(made.parts.end(), m_lights.begin(), m_lights.end());

	const CabinThrow::Made thrown = m_switch.Make(scene, proxy, look.lampSwitch, length, kLampSwitch);
	made.parts.push_back(thrown.socket);
	made.rocker = thrown.thrown;
	return made;
}


void CabinLamps::Forget()
{
	*this = {};
}


void CabinLamps::Throw(entt::registry &scene, bool on)
{
	if (m_switch.In(scene))
		m_switch.Throw(scene, on);
}


void CabinLamps::Light(entt::registry &scene, bool on, bool pointed) const
{
	if (!m_switch.In(scene))
		return;
	m_switch.Set(scene, on);
	const bool lit = on != m_switch.OnItsWay(scene);
	for (const entt::entity light : m_lights)
		scene.get<Scene::LightComponent>(light).active = lit;
	for (const Fitting &fitting : m_fittings)
		scene.get<Scene::MeshComponent>(fitting.entity).emissiveScale.a = lit ? fitting.glow : 0.0f;
	m_switch.Light(scene, lit, pointed);
}


bool CabinLamps::Under(const entt::registry &scene, const Jettison::Math::DRay &ray) const
{
	return m_switch.Under(scene, ray);
}
} // namespace Manifest::Client
