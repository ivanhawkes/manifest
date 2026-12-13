#pragma once

#include <cstddef>
#include <vector>

#include <glm/vec3.hpp>

#include <jettison/dock/Definitions.h>

namespace Manifest::Content
{
// A light pole beside a landing pad, square to the pad: the pad by its place in the layout's berths,
// the middle of the pole's foot on the deck, in the station's axes, how far it stands up from the pad's
// face, and the width of its sides; and the box of it, the length of its foot and height along the
// station's axes.
struct PadPole
{
	std::size_t berth{0};
	glm::dvec3 foot{0.0};
	double height{0.0};
	double width{0.0};
	Jettison::Dock::Box box;
};

// How far out from a pad's edges its poles stand: past what its largest hull sweeps as the docks land
// it (Jettison's dock suite lands one between poles there).
inline constexpr double kPoleClearance = 3.0;

// The poles of a layout's pads, pad by pad, with or without its poles among its decks: at each pad's
// corners and, along the long sides of a large one, between them, each a little taller than the largest
// hull the pad takes. A layout leaves room for them round each pad. Throws Serialise::FormatError for a
// pad of a class not among those given.
std::vector<PadPole> PadPoles(
    const Jettison::Dock::PlatformLayout &layout, const Jettison::Dock::BerthClasses &classes);

// The layout with its poles' boxes among its decks, as the docks are given it: ships are stopped by
// them and flown round them.
Jettison::Dock::PlatformLayout WithPoles(
    Jettison::Dock::PlatformLayout layout, const Jettison::Dock::BerthClasses &classes);
} // namespace Manifest::Content
