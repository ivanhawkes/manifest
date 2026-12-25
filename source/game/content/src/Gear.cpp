#include <manifest/content/Gear.h>

#include <cmath>
#include <format>

#include <jettison/serialise/Archive.h>

namespace Manifest::Content
{
namespace
{
namespace Dock = Jettison::Dock;
namespace Physics = Jettison::Physics;

constexpr float kHalf = 0.5f;

// How far a foot may be off where it should be, in metres: a rounded number's worth.
constexpr float kFootTolerance = 0.001f;


float TopOf(const Physics::ShapeDefinition &foot)
{
	return foot.offset.y + foot.halfExtents.y;
}
} // namespace


std::string BellyShape(std::string_view hull)
{
	return std::format("{}-belly", hull);
}


Physics::ShapeDefinition HullWithoutGear(
    const Dock::VehicleDefinition &hull, const Physics::PartsDefinition &gear)
{
	const float top = hull.height * kHalf;
	const float belly = TopOf(gear.parts.front().shapes.front());
	Physics::ShapeDefinition box;
	box.offset = {0.0f, (top + belly) * kHalf, 0.0f};
	box.halfExtents = glm::vec3{hull.beam, top - belly, hull.length} * kHalf;
	return box;
}


void CheckGear(
    std::string_view name, const Physics::PartsDefinition &gear, const Dock::VehicleDefinition &hull)
{
	const auto require = [name](bool holds, std::string_view problem)
	{
		if (!holds)
			throw Jettison::Serialise::FormatError{std::format("Gear '{}' {}", name, problem)};
	};
	require(gear.shape == BellyShape(name), "names a shape other than its hull's belly");
	require(gear.parts.size() == 1 && gear.parts.front().name == kGearPart, "has parts but the gear");
	const Physics::PartDefinition &part = gear.parts.front();
	require(part.seconds > 0.0f && std::isfinite(part.seconds), "takes no time to move in");
	require(!part.shapes.empty(), "has no feet");
	const glm::vec3 half = glm::vec3{hull.beam, hull.height, hull.length} * kHalf;
	const float belly = TopOf(part.shapes.front());
	require(belly > -half.y && belly < half.y, "has feet no lower than its hull");
	for (const Physics::ShapeDefinition &foot : part.shapes)
	{
		require(
		    foot.kind == Physics::ShapeKind::Box && foot.turn == glm::quat{1.0f, 0.0f, 0.0f, 0.0f},
		    "has a foot that is not a box square to its hull");
		require(std::abs(TopOf(foot) - belly) <= kFootTolerance, "has feet of different heights");
		require(
		    std::abs(foot.offset.y - foot.halfExtents.y + half.y) <= kFootTolerance,
		    "has a foot whose sole is not at the bottom of its hull's box");
		require(
		    foot.halfExtents.x > 0.0f && foot.halfExtents.z > 0.0f &&
		        std::abs(foot.offset.x) + foot.halfExtents.x <= half.x + kFootTolerance &&
		        std::abs(foot.offset.z) + foot.halfExtents.z <= half.z + kFootTolerance,
		    "has a foot of no size or out of its hull's box");
	}
}
} // namespace Manifest::Content
