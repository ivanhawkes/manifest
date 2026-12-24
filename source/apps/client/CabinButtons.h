#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include <entt/entt.hpp>
#include <glm/vec3.hpp>

#include <jettison/math/Bounds.h>

#include <manifest/client/CabinPages.h>
#include <manifest/client/ShipLook.h>

namespace Manifest::Client
{
// The model of every button: its cap, its middle at its origin, facing -Z, in metres, with a lens whose
// glow is the draw's own (Scene::MeshComponent::emissiveScale), so that one lights alone.
inline constexpr std::string_view kButtonModel = "models/ships/cabin-button/cabin-button.glb";

// The clip that presses one, and when its button is at the bottom of its travel and when it is back
// out, in seconds: the clip's own cabin.button.down and cabin.button.up.
inline constexpr std::string_view kButtonClips = "animations/cabin-button.clip.yaml";
inline constexpr float kDownSeconds = 0.06f;
inline constexpr float kUpSeconds = 0.19f;

// How far along a ray in the scene's frame, in its lengths, it meets the box about an entity's origin,
// in that entity's axes, by half its sides; none for a miss, a box behind it or an entity not placed.
std::optional<double> Meets(
    const entt::registry &scene, entt::entity socket, const Jettison::Math::DRay &ray,
    const glm::dvec3 &half);

// The buttons of the screens in the cabin of the ship flown (docs/client.md, "The cabin's screens"),
// each an entity that a clip moves and is heard by. A button does what it is for at the bottom of its
// travel, so what presses it takes what it did a little later (Down).
class CabinButtons
{
  public:
	struct Named
	{
		CabinPlace screen{CabinPlace::Left};
		CabinPage page{CabinPage::Flight};

		bool operator==(const Named &) const = default;
	};

	// The buttons made on the ship's proxy, for a ship of the length in metres, and their caps, which
	// have still to be given their rigs. The entities are the caller's to take away, with the sockets
	// the caps are in, which it is given after them.
	struct Made
	{
		std::vector<entt::entity> caps;
		std::vector<entt::entity> sockets;
	};
	Made Make(
	    entt::registry &scene, entt::entity proxy, std::span<const CabinButton> buttons, double length);

	void Forget();

	// The button of the page on the screen pressed, however far a press before had come; false where
	// there is none.
	bool Press(entt::registry &scene, const Named &button);

	// The page of the screen's button that is now down, once for each press. A clip that cannot play
	// counts as down, and one is taken as down now if it is to be let go for another.
	std::optional<CabinPage> Down(const entt::registry &scene, CabinPlace screen, bool now = false);

	// The button a ray in the scene's frame meets, the nearest, none for none.
	std::optional<Named> Under(const entt::registry &scene, const Jettison::Math::DRay &ray) const;

	// Each lit for the page its screen shows, brighter for one the player turned it to than for one it
	// turned to by itself, and a little for the one pointed at.
	void Light(
	    entt::registry &scene, std::span<const CabinPage, kCabinPlaces.size()> shown,
	    const CabinChoice &chosen, const std::optional<Named> &pointed) const;

	// The button's cap, null for none.
	entt::entity Cap(const Named &button) const;

  private:
	struct Shown
	{
		Named name;
		entt::entity socket{entt::null};
		entt::entity cap{entt::null};
	};
	std::vector<Shown> m_buttons;

	// Each screen's button on its way down.
	std::array<std::optional<CabinPage>, kCabinPlaces.size()> m_going;
};
} // namespace Manifest::Client
