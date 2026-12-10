#pragma once

#include "Systems.h"

#include <jettison/physics/Shape.h>
#include <jettison/sim/Snapshot.h>
#include <manifest/space/StarSystem.h>

#include <glm/vec3.hpp>

#include <cstdint>
#include <string>
#include <string_view>

// What the space suite's station runs share: Halcyon, and a station's hull as a mesh.
namespace Manifest::SpaceTests
{
inline const std::uint64_t kHalcyon = Jettison::Sim::FrameId("Halcyon");
inline constexpr std::string_view kStation = "Ostra Highport";

// The routes suite's Halcyon (Systems.h) without its moon and gate: a Sun-like star, an Earth-like
// planet a hundred and fifty million kilometres out, and a station in low orbit over it, so the
// station moves at 7.7 km/s about the planet and 30 km/s about the star.
inline Manifest::Space::StarSystem Halcyon()
{
	using enum Manifest::Space::BodyKind;
	Manifest::Space::StarSystem system = Jettison::AiTests::Halcyon();
	std::erase_if(
	    system.bodies,
	    [](const Manifest::Space::Body &body) { return body.kind == Moon || body.kind == JumpPoint; });
	Manifest::Space::Resolve(system);
	return system;
}

// A closed box of twelve triangles facing out, a station's hull as a mesh: what a kinematic body
// on rails is made of.
inline Jettison::Physics::ShapeDefinition MeshBox(const glm::vec3 &half)
{
	Jettison::Physics::ShapeDefinition shape;
	shape.kind = Jettison::Physics::ShapeKind::Mesh;
	for (const float x : {-half.x, half.x})
		for (const float y : {-half.y, half.y})
			for (const float z : {-half.z, half.z})
				shape.vertices.emplace_back(x, y, z);

	// Vertex index bits: 4 is x, 2 is y, 1 is z. Counter-clockwise seen from outside.
	shape.indices = {0, 3, 2, 0, 1, 3, 4, 7, 5, 4, 6, 7, 0, 5, 1, 0, 4, 5,
	                 2, 7, 6, 2, 3, 7, 0, 6, 4, 0, 2, 6, 1, 7, 3, 1, 5, 7};
	return shape;
}
} // namespace Manifest::SpaceTests
