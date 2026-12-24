#include <manifest/client/HudMarks.h>

#include <algorithm>
#include <cmath>

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/trigonometric.hpp>

namespace Manifest::Client
{
namespace
{
constexpr double kHalf = 0.5;

// The degrees from straight behind that a mark is dropped within, and the more it comes back past.
constexpr double kAsternDegrees = 2.0;
constexpr double kAsternBackDegrees = 3.0;

// How far inside the frame's margin, in shares of its height, a mark at the edge comes back from it.
constexpr double kReturnShare = 0.02;

// The most of the frame a dash is taken to hide.
constexpr double kMostDash = 0.5;

// The drift's speeds, in metres a second, that its mark comes at and goes at.
constexpr double kDriftShown = 0.5;
constexpr double kDriftHidden = 0.3;
} // namespace


HudMark PlaceMark(const glm::dvec3 &toward, const HudFrame &frame, const HudMark &last)
{
	const double ahead = -toward.z;
	const double aside = std::hypot(toward.x, toward.y);
	const double astern = glm::radians(last.shown ? kAsternDegrees : kAsternBackDegrees);
	if (glm::length(toward) <= 0.0 || frame.tanHalfFov <= 0.0 ||
	    (ahead < 0.0 && std::atan2(aside, -ahead) < astern))
		return {};

	// In sight: from the frame's middle, right and down.
	const glm::dvec2 half = frame.size * kHalf;
	if (ahead > 0.0)
	{
		const double scale = half.y / (frame.tanHalfFov * ahead);
		const glm::dvec2 at{toward.x * scale, -toward.y * scale};
		const double margin = frame.margin + (last.edge ? frame.size.y * kReturnShare : 0.0);
		if (std::abs(at.x) <= half.x - margin && at.y >= margin - half.y &&
		    at.y <= half.y - margin - frame.dash)
			return {true, false, std::round(half.x + at.x), std::round(half.y + at.y), 0.0};
	}

	// Out of sight: the way to turn, as far as the oval the arrows ride.
	const glm::dvec2 way = glm::dvec2{toward.x, -toward.y} / aside;
	const glm::dvec2 radii = glm::max(
	    half - glm::dvec2{frame.side, way.y < 0.0 ? frame.top : frame.bottom + frame.dash},
	    glm::dvec2{1.0});
	const double reach = 1.0 / glm::length(way / radii);
	return {
	    true, true, std::round(half.x + way.x * reach), std::round(half.y + way.y * reach),
	    std::round(glm::degrees(std::atan2(way.x, -way.y)))};
}


double DashUnder(double sillDegrees, const glm::dquat &camera, const HudFrame &frame)
{
	// The sill where the camera looks, to whichever side that is.
	glm::dvec3 way = camera * glm::dvec3{0.0, 0.0, -1.0};
	const double level = std::hypot(way.x, way.z);
	if (level <= 0.0 || frame.tanHalfFov <= 0.0)
		return 0.0;
	const double sill = glm::radians(sillDegrees);
	way = {way.x / level * std::cos(sill), std::sin(sill), way.z / level * std::cos(sill)};
	const glm::dvec3 seen = glm::conjugate(camera) * way;
	const double half = frame.size.y * kHalf;
	const double most = frame.size.y * kMostDash;
	if (seen.z >= 0.0)
		return seen.y > 0.0 ? most : 0.0;
	return std::clamp(half + (half * seen.y / (frame.tanHalfFov * -seen.z)), 0.0, most);
}


bool MarksDrift(double speed, bool shown)
{
	return speed >= (shown ? kDriftHidden : kDriftShown);
}
} // namespace Manifest::Client
