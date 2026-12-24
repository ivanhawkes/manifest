#pragma once

#include <string_view>
#include <vector>

#include <entt/entt.hpp>
#include <glm/vec3.hpp>

#include <jettison/math/Bounds.h>

#include <manifest/client/ShipLook.h>

namespace Manifest::Client
{
// The model of the switch's rocker: its middle at its origin, facing -Z, in metres, with a lens as a
// cabin's button has, whose glow is the draw's own.
inline constexpr std::string_view kSwitchModel = "models/ships/cabin-switch/cabin-switch.glb";

// The clips that throw it, on and off, and when its contact is made in either, in seconds: the clips'
// own cabin.switch.
inline constexpr std::string_view kSwitchClips = "animations/cabin-switch.clip.yaml";
inline constexpr float kContactSeconds = 0.05f;

// What glows of a cabin's lamps, an entity for each that has a fitting, lit: every ship's, since a lit
// window is seen from outside, and with no light of its own, which only the ship flown is given.
std::vector<entt::entity> MakeFittings(
    entt::registry &scene, entt::entity proxy, const std::vector<CabinLamp> &lamps, double length);

// The lights of the cabin of the ship flown and the switch that turns them on and off (docs/client.md,
// "The cabin's lamps"): its lamps', and the faint one its screens give, which is always there.
class CabinLamps
{
  public:
	// The lights and the switch made on the ship's proxy, for a ship of the length in metres, whose
	// lamps' fittings are made already. The rocker has still to be given its rig, and with the other
	// parts is the caller's to take away.
	struct Made
	{
		entt::entity rocker{entt::null};
		std::vector<entt::entity> parts;
	};
	Made Make(
	    entt::registry &scene, entt::entity proxy, const ShipLook &look,
	    std::vector<entt::entity> fittings, double length);

	void Forget();

	// The switch thrown to on or off, seen and heard to go over; the lamps follow at its contact.
	void Throw(entt::registry &scene, bool on);

	// The lamps lit or not and the switch the way it is for it, at once unless it is on its way; its
	// lens brighter while it is pointed at.
	void Light(entt::registry &scene, bool on, bool pointed) const;

	// Whether a ray in the scene's frame meets the switch.
	bool Under(const entt::registry &scene, const Jettison::Math::DRay &ray) const;

  private:
	// How brightly each fitting glows when lit is kept as it was made.
	struct Fitting
	{
		entt::entity entity{entt::null};
		float glow{0.0f};
	};
	std::vector<Fitting> m_fittings;
	std::vector<entt::entity> m_lights;
	entt::entity m_socket{entt::null};
	entt::entity m_rocker{entt::null};
};
} // namespace Manifest::Client
