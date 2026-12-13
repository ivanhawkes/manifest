#include <manifest/content/PadPoles.h>

#include <algorithm>
#include <cmath>

#include <glm/gtc/quaternion.hpp>
#include <glm/vec2.hpp>

namespace Manifest::Content
{
namespace
{
namespace Dock = Jettison::Dock;

// How far apart a pad's poles stand along its long sides, at most.
constexpr double kPoleSpacing = 120.0;

// A pole's height over its pad's largest hull, and its width as a share of its height, at least a
// hand's breadth.
constexpr double kPoleHeightShare = 1.25;
constexpr double kPoleHeightMore = 1.0;
constexpr double kPoleWidthShare = 0.02;
constexpr double kLeastPoleWidth = 0.15;

constexpr double kHalf = 0.5;
} // namespace


std::vector<PadPole> PadPoles(const Dock::PlatformLayout &layout, const Dock::BerthClasses &classes)
{
	std::vector<PadPole> poles;

	for (std::size_t index = 0; index < layout.berths.size(); ++index)
	{
		const Dock::BerthLayout &berth = layout.berths[index];
		const Dock::BerthClassDefinition &padClass =
		    Dock::BerthClassOf(classes, berth.berthClass, layout.displayName);
		const glm::dvec2 half = glm::dvec2{padClass.berthSize} * kHalf + kPoleClearance;
		const glm::dquat turn = Dock::BerthOrientation(berth);
		const double height = padClass.largestVehicle.z * kPoleHeightShare + kPoleHeightMore;
		const double width = std::max(height * kPoleWidthShare, kLeastPoleWidth);
		const int spans = static_cast<int>(std::ceil(2.0 * half.y / kPoleSpacing));
		for (const double side : {-1.0, 1.0})
			for (int pole = 0; pole <= spans; ++pole)
			{
				const double along = half.y * (2.0 * pole / spans - 1.0);
				poles.push_back(
				    {index, berth.position + turn * glm::dvec3{side * half.x, 0.0, along}, height,
				     width});
			}
	}
	return poles;
}
} // namespace Manifest::Content
