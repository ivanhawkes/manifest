#include "CabinButtons.h"

#include <algorithm>
#include <limits>
#include <string>
#include <utility>

#include <glm/common.hpp>
#include <glm/matrix.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <jettison/scene/CameraRigs.h>
#include <jettison/scene/Components.h>

#include "SceneParts.h"

namespace Manifest::Client
{
namespace
{
namespace Scene = Jettison::Scene;

constexpr std::string_view kPressClip = "press";
constexpr std::string_view kCapNode = "cap";

// Half of what the pointer has to meet to be on a button, in metres: a little more than the cap each
// way, up to its neighbour's, since it is few pixels across from the seat.
constexpr glm::dvec3 kReach{0.0208, 0.0125, 0.012};

// A lens's glow: with its screen on another page, pointed at, on the page its screen turned to by
// itself, on the one the player turned it to, and pressed.
constexpr float kDim = 0.05f;
constexpr float kPointed = 0.4f;
constexpr float kOwn = 0.55f;
constexpr float kChosen = 1.0f;
constexpr float kPressed = 2.0f;

// Where along the ray, in its lengths, it enters the box about the origin; none for a miss or a box
// behind it. A ray along a side divides by zero, whose infinities come out right.
std::optional<double> Enters(const glm::dvec3 &from, const glm::dvec3 &along, const glm::dvec3 &half)
{
	const glm::dvec3 a = (-half - from) / along;
	const glm::dvec3 b = (half - from) / along;
	const glm::dvec3 near = glm::min(a, b);
	const glm::dvec3 far = glm::max(a, b);
	const double enters = std::max({near.x, near.y, near.z});
	const double leaves = std::min({far.x, far.y, far.z});
	return enters <= leaves && leaves >= 0.0 ? std::optional{enters} : std::nullopt;
}


bool GoingDown(const Scene::ClipPlayerComponent &press)
{
	return press.playing && press.problem.empty() && press.time < kDownSeconds;
}


bool HeldDown(const Scene::ClipPlayerComponent &press)
{
	return press.playing && press.time >= kDownSeconds && press.time < kUpSeconds;
}
} // namespace


std::optional<double> Meets(
    const entt::registry &scene, entt::entity socket, const Jettison::Math::DRay &ray,
    const glm::dvec3 &half)
{
	const auto *pAt =
	    scene.valid(socket) ? scene.try_get<Scene::WorldTransformComponent>(socket) : nullptr;
	if (pAt == nullptr)
		return std::nullopt;
	const glm::dmat4 into = glm::inverse(pAt->matrix);
	return Enters(
	    glm::dvec3{into * glm::dvec4{ray.origin, 1.0}},
	    glm::dvec3{into * glm::dvec4{ray.direction, 0.0}}, half);
}


CabinButtons::Made CabinButtons::Make(
    entt::registry &scene, entt::entity proxy, std::span<const CabinButton> buttons, double length)
{
	Made made;
	for (const CabinButton &button : buttons)
	{
		const entt::entity socket =
		    MakeNode(scene, proxy, button.at * length, Scene::LookRotation(button.facing));
		Scene::MeshComponent mesh;
		mesh.model = kButtonModel;
		const entt::entity cap =
		    MakePart(scene, socket, glm::dvec3{0.0}, glm::vec3{1.0f}, std::move(mesh));
		Scene::ClipPlayerComponent press;
		press.file = kButtonClips;
		press.clip = kPressClip;
		press.nodes.push_back({std::string{kCapNode}, cap});
		press.playing = false;
		scene.emplace<Scene::ClipPlayerComponent>(cap, std::move(press));
		m_buttons.push_back({{button.screen, button.page}, socket, cap});
		made.caps.push_back(cap);
		made.sockets.push_back(socket);
	}
	return made;
}


void CabinButtons::Forget()
{
	*this = {};
}


entt::entity CabinButtons::Cap(const Named &button) const
{
	const auto found = std::ranges::find(m_buttons, button, &Shown::name);
	return found != m_buttons.end() ? found->cap : entt::null;
}


bool CabinButtons::Press(entt::registry &scene, const Named &button)
{
	const entt::entity cap = Cap(button);
	if (!scene.valid(cap))
		return false;
	auto &press = scene.get<Scene::ClipPlayerComponent>(cap);
	press.time = 0.0f;
	press.playing = true;
	m_going.at(static_cast<std::size_t>(button.screen)) = button.page;
	return true;
}


std::optional<CabinPage> CabinButtons::Down(const entt::registry &scene, CabinPlace screen, bool now)
{
	auto &going = m_going.at(static_cast<std::size_t>(screen));
	if (!going)
		return std::nullopt;
	const entt::entity cap = Cap({screen, *going});
	if (!now && scene.valid(cap) && GoingDown(scene.get<Scene::ClipPlayerComponent>(cap)))
		return std::nullopt;
	return std::exchange(going, std::nullopt);
}


std::optional<CabinButtons::Named> CabinButtons::Under(
    const entt::registry &scene, const Jettison::Math::DRay &ray) const
{
	std::optional<Named> under;
	double nearest = std::numeric_limits<double>::infinity();
	for (const Shown &button : m_buttons)
	{
		const std::optional<double> enters = Meets(scene, button.socket, ray, kReach);
		if (enters && *enters < nearest)
		{
			nearest = *enters;
			under = button.name;
		}
	}
	return under;
}


void CabinButtons::Light(
    entt::registry &scene, std::span<const CabinPage, kCabinPlaces.size()> shown,
    const CabinChoice &chosen, const std::optional<Named> &pointed) const
{
	for (const Shown &button : m_buttons)
	{
		if (!scene.valid(button.cap))
			continue;
		const auto screen = static_cast<std::size_t>(button.name.screen);
		float glow = kDim;
		if (shown[screen] == button.name.page)
			glow = chosen.at(screen) ? kChosen : kOwn;
		if (pointed == button.name)
			glow = std::max(glow + kDim, kPointed);
		if (HeldDown(scene.get<Scene::ClipPlayerComponent>(button.cap)))
			glow = kPressed;
		scene.get<Scene::MeshComponent>(button.cap).emissiveScale = glm::vec4{1.0f, 1.0f, 1.0f, glow};
	}
}
} // namespace Manifest::Client
