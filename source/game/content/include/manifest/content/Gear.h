#pragma once

#include <string>
#include <string_view>

#include <jettison/dock/Definitions.h>
#include <jettison/physics/Parts.h>

namespace Manifest::Content
{
// The one part a hull's gear record has (defs/parts/<hull>.yaml, Physics::PartsDefinition), which its
// model has a clip of: the legs it lands on, out at 1 and up at 0. A hull with no record has no gear.
inline constexpr std::string_view kGearPart = "gear";

// The name a hull's gear record gives its shape with the gear up.
std::string BellyShape(std::string_view hull);

// The hull's box with its gear up: its size's, but for its underside, which is at the top of its feet.
Jettison::Physics::ShapeDefinition HullWithoutGear(
    const Jettison::Dock::VehicleDefinition &hull, const Jettison::Physics::PartsDefinition &gear);

// Throws Serialise::FormatError, saying why, for a record that is not a hull's gear: any part but the
// one, a shape of another name, no time to move in, or a foot that is not a box, not as high as the
// rest, out of the hull's box, or whose sole is not on the box's underside, where the docks rest it.
void CheckGear(
    std::string_view name, const Jettison::Physics::PartsDefinition &gear,
    const Jettison::Dock::VehicleDefinition &hull);
} // namespace Manifest::Content
