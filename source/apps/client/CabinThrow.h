#pragma once

#include <string_view>

#include <entt/entt.hpp>
#include <glm/vec3.hpp>

#include <jettison/math/Bounds.h>

#include <manifest/client/ShipLook.h>

namespace Manifest::Client
{
// A control in the cabin of the ship flown that is thrown from off to on and back and stays: the lamps'
// switch and the landing gear's lever (docs/client.md, "The cabin's lamps" and "The landing gear"). Its
// model has its pivot at its origin, faces -Z, is in metres, and has a lens as a cabin's button has,
// whose glow is the draw's own.
class CabinThrow
{
  public:
	// The model, the file of its clips "on" and "off", the model's node they turn, when its contact is
	// made in either, in seconds, and half of what the pointer has to meet to be on it, in metres.
	struct Kind
	{
		std::string_view model;
		std::string_view clips;
		std::string_view node;
		float contactSeconds{0.0f};
		glm::dvec3 reach{0.0};
	};

	// Made at its place on the ship's proxy, for a ship of the length in metres, at rest at on. The
	// thrown part has still to be given its rig, and with the socket is the caller's to take away. The
	// kind outlives it.
	struct Made
	{
		entt::entity socket{entt::null};
		entt::entity thrown{entt::null};
	};
	Made Make(
	    entt::registry &scene, entt::entity proxy, const CabinSwitch &at, double length,
	    const Kind &kind);

	// Whether it is made, and its scene still has it.
	bool In(const entt::registry &scene) const;

	// Thrown to on or off, seen and heard to go over.
	void Throw(entt::registry &scene, bool on);

	// At rest at on or off at once, unless it is thrown to it already.
	void Set(entt::registry &scene, bool on) const;

	// Whether it is at on, or thrown to it; and whether its contact is still to be made.
	bool On(const entt::registry &scene) const;

	bool OnItsWay(const entt::registry &scene) const;

	// Its lens lit or not, brighter while it is pointed at.
	void Light(entt::registry &scene, bool lit, bool pointed) const;

	// Whether a ray in the scene's frame meets it.
	bool Under(const entt::registry &scene, const Jettison::Math::DRay &ray) const;

  private:
	const Kind *m_pKind{nullptr};
	Made m_made;
};
} // namespace Manifest::Client
