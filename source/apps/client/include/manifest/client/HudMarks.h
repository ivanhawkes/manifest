#pragma once

#include <glm/gtc/quaternion.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

namespace Manifest::Client
{
// A mark the HUD lays over the view (docs/client.md, "The HUD"): where it stands, in whole pixels from
// the frame's top left; and for what is out of sight, at the edge, the degrees its arrow is turned
// clockwise from up.
struct HudMark
{
	bool shown{false};
	bool edge{false};
	double x{0.0};
	double y{0.0};
	double angle{0.0};

	bool operator==(const HudMark &) const = default;
};

// The marks the HUD shows, and whether it is shown or the cabin's screens are in view, to either of
// which the helm's panel gives its readings up. From a cabin with screens the marks are all of it but
// for critical warnings: the drift, the berth held or with none the station the ship flies by (the
// waypoint) and, there alone, where the ship's nose points.
struct HudView
{
	bool on{false};
	bool cabin{false};
	HudMark drift;
	HudMark berth;
	HudMark waypoint;
	HudMark nose;

	bool operator==(const HudView &) const = default;
};

// The frame marks are placed in: its size in pixels and the tangent of half its vertical field of
// view; how near its edge a mark in sight may stand; and the oval the arrows ride, as far in from the
// frame's sides, top and bottom, clear of the HUD's readings; and how much of its foot the dash under a
// windscreen takes, where no mark stands and over which the arrows ride. All in pixels.
struct HudFrame
{
	glm::dvec2 size{0.0};
	double tanHalfFov{0.0};
	double margin{0.0};
	double side{0.0};
	double top{0.0};
	double bottom{0.0};
	double dash{0.0};
};

// What lies that way in the camera's axes (right, up and behind it, as it looks down -Z), marked from
// where its mark was. A mark goes to the edge as it leaves the frame and comes back only from well
// inside it, so it does not flicker between the two. None is drawn for no direction, nor for one
// within a few degrees of straight behind, which is towards no edge.
HudMark PlaceMark(const glm::dvec3 &toward, const HudFrame &frame, const HudMark &last);

// How much of the frame's foot is under a windscreen's sill, that many degrees over the ship's level
// and below it negative, seen by a camera turned so in the ship's axes: none with the sill out of the
// frame under it, and never more than leaves the marks half the frame.
double DashUnder(double sillDegrees, const glm::dquat &camera, const HudFrame &frame);

// Whether a ship drifting at that speed, in metres a second, has a mark: not one near rest, whose way
// is noise, and once it has one, until it is nearer rest still.
bool MarksDrift(double speed, bool shown);
} // namespace Manifest::Client
