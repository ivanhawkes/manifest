#include "BuggyView.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>

#include <jettison/scene/Components.h>

#include <manifest/content/PadPoles.h>

#include "SceneParts.h"

namespace Manifest::Client
{
namespace
{
namespace Dock = Jettison::Dock;
namespace Scene = Jettison::Scene;
using Scene::Shape;

constexpr std::string_view kRoadPaint = "materials/stations/pad-paint.material.yaml";

// A buggy's half length and half width, in metres, and the room it is given beside a pole, a pad or a
// drop.
constexpr double kHalfLength = 2.1;
constexpr double kHalfWidth = 1.35;
constexpr double kRoom = 0.5;

// How fast it drives, how fast it turns, and how long it stands at a ship.
constexpr double kMetresPerSecond = 8.0;
constexpr double kTurnPerSecond = 1.8;
constexpr double kCallSeconds = 15.0;

// How many share a road, and how near one on the road keeps another from coming back onto it.
constexpr std::size_t kBuggies = 4;
constexpr double kGap = 10.0;

// The road's line and how high it stands over the deck, over the lines at the deck's drops.
constexpr double kLineWidth = 0.2;
constexpr double kLineTop = 0.02;
constexpr double kLineHalf = 0.005;
constexpr glm::vec3 kLineColour{0.95f, 0.72f, 0.12f};

// The door of the bay, in the wall the pier runs from: half its width and height, and how far it stands
// out.
constexpr double kDoorHalfWidth = 4.0;
constexpr double kDoorHalfHeight = 2.5;
constexpr double kDoorDepth = 0.1;

constexpr glm::vec3 kCrateColour{0.82f, 0.82f, 0.78f};


// The pier's top and the pads on it along its longer side: from the station's middle outwards.
struct Pier
{
	glm::dvec3 middle{0.0};
	glm::dvec3 out{0.0};
	glm::dvec3 right{0.0};
	double halfLength{0.0};
	double halfWidth{0.0};
};


Pier PierOf(const Dock::Box &box)
{
	Pier pier;
	const bool alongX = box.size.x > box.size.z;
	pier.middle = box.centre + glm::dvec3{0.0, box.size.y * kHalf, 0.0};
	pier.out = alongX ? glm::dvec3{box.centre.x < 0.0 ? -1.0 : 1.0, 0.0, 0.0}
	                  : glm::dvec3{0.0, 0.0, box.centre.z < 0.0 ? -1.0 : 1.0};
	pier.right = glm::cross(pier.out, glm::dvec3{0.0, 1.0, 0.0});
	pier.halfLength = (alongX ? box.size.x : box.size.z) * kHalf;
	pier.halfWidth = (alongX ? box.size.z : box.size.x) * kHalf;
	return pier;
}


// Where the buggy is: on its road, or in at its stop and out again.
void Place(const BuggyRoad &road, Buggy &buggy, double turn)
{
	glm::dvec3 ahead{0.0};
	if (buggy.stop)
	{
		const BuggyStop &stop = road.stops[*buggy.stop];
		const double in = glm::distance(stop.from, stop.to) / kMetresPerSecond;
		const double share =
		    std::clamp(std::min(buggy.calling, 2.0 * in + kCallSeconds - buggy.calling) / in, 0.0, 1.0);
		buggy.place = glm::mix(stop.from, stop.to, share);
		ahead = stop.to - stop.from;
	}
	else
	{
		double left = buggy.at;
		for (std::size_t corner = 0; corner < road.corners.size(); ++corner)
		{
			const glm::dvec3 from = road.corners[corner];
			const glm::dvec3 way = road.corners[(corner + 1) % road.corners.size()] - from;
			const double length = glm::length(way);
			buggy.place = from + way * std::min(left / length, 1.0);
			ahead = way;
			if (left < length)
				break;
			left -= length;
		}
	}
	const double off =
	    std::remainder(std::atan2(-ahead.x, -ahead.z) - buggy.heading, 2.0 * glm::pi<double>());
	buggy.heading += std::clamp(off, -turn, turn);
}


void Show(entt::registry &scene, const Buggy &buggy)
{
	scene.replace<Scene::PlacementComponent>(
	    buggy.node, buggy.place, glm::angleAxis(buggy.heading, glm::dvec3{0.0, 1.0, 0.0}));
	for (const entt::entity crate : buggy.crates)
		scene.get<Scene::TransformComponent>(crate).scale = glm::vec3{buggy.laden ? 0.48f : 0.0f};
}


// A buggy, its nose along -Z: after the retired space sample's.
void MakeBuggy(
    entt::registry &scene, entt::entity proxy, Buggy &buggy, std::vector<entt::entity> &parts)
{
	buggy.node = parts.emplace_back(MakeNode(scene, proxy, buggy.place, {1.0, 0.0, 0.0, 0.0}));
	const auto add = [&](const glm::dvec3 &centre, const glm::vec3 &half, Shape shape,
	                     const glm::vec3 &colour, const glm::vec3 &rotation = glm::vec3{0.0f})
	{
		return parts.emplace_back(
		    MakePart(scene, buggy.node, centre, half, ShapeOf(shape, colour), rotation));
	};
	add({0.0, 0.55, 0.0}, {1.2f, 0.2f, 2.0f}, Shape::Box, kFrameColour);
	add({0.0, 1.2, -1.45}, {1.1f, 0.45f, 0.55f}, Shape::Box, kArmColour);
	add({0.0, 1.35, -1.98}, {0.9f, 0.2f, 0.05f}, Shape::Box, kJawColour);
	for (const double side : {-1.15, 1.15})
		for (const double along : {-1.3, 1.3})
			add({side, 0.35, along}, {0.35f, 0.15f, 0.35f}, Shape::Cylinder, kJawColour,
			    {0.0f, 0.0f, glm::half_pi<float>()});
	for (const double side : {-0.55, 0.55})
		for (const double along : {-0.15, 1.0})
			buggy.crates.push_back(add({side, 1.23, along}, glm::vec3{0.0f}, Shape::Box, kCrateColour));
}
} // namespace


std::vector<BuggyRoad> BuggyRoads(const Dock::PlatformLayout &layout, const Dock::BerthClasses &classes)
{
	const std::vector<Content::PadPole> poles = Content::PadPoles(layout, classes);
	std::vector<BuggyRoad> roads;
	for (const Dock::Box &box : layout.piers)
	{
		const Pier pier = PierOf(box);

		// The pads on it, and how far its pads' poles reach along it and to a side.
		std::vector<std::size_t> pads;
		double nearest = pier.halfLength;
		double farthest = -pier.halfLength;
		double widest = 0.0;
		const auto on = [&](const glm::dvec3 &place)
		{
			const glm::dvec3 off = place - pier.middle;
			return std::abs(off.y) < kLineTop && std::abs(glm::dot(off, pier.out)) < pier.halfLength &&
			       std::abs(glm::dot(off, pier.right)) < pier.halfWidth;
		};
		for (std::size_t pad = 0; pad < layout.berths.size(); ++pad)
			if (on(layout.berths[pad].position))
				pads.push_back(pad);
		for (const Content::PadPole &pole : poles)
			if (on(pole.foot))
			{
				const glm::dvec3 off = pole.foot - pier.middle;
				const double half = pole.width * kHalf;
				nearest = std::min(nearest, glm::dot(off, pier.out) - half);
				farthest = std::max(farthest, glm::dot(off, pier.out) + half);
				widest = std::max(widest, std::abs(glm::dot(off, pier.right)) + half);
			}

		// Round them midway between the poles and the pier's sides and ends.
		const double needed = 2.0 * (kHalfWidth + kRoom);
		if (pads.empty() || pier.halfWidth - widest < needed || pier.halfLength - farthest < needed ||
		    nearest + pier.halfLength < needed)
			continue;
		const double across = (widest + pier.halfWidth) * kHalf;
		const double inner = (nearest - pier.halfLength) * kHalf;
		const double outer = (farthest + pier.halfLength) * kHalf;
		const auto at = [&](double out, double right)
		{ return pier.middle + pier.out * out + pier.right * right; };
		BuggyRoad &road = roads.emplace_back();
		road.corners = {at(inner, across), at(outer, across), at(outer, -across), at(inner, -across)};
		road.length = 2.0 * (outer - inner) + 4.0 * across;
		road.bay = road.length - across;
		for (const std::size_t pad : pads)
		{
			const Dock::BerthLayout &berth = layout.berths[pad];
			const glm::dvec2 size{
			    Dock::BerthClassOf(classes, berth.berthClass, layout.displayName).berthSize};
			const double beside = size.x * kHalf + kRoom + kHalfLength;

			// Between two poles, or beside the one in the middle of the pad's side.
			double along = glm::dot(berth.position - pier.middle, pier.out);
			const auto blocked = [&](const Content::PadPole &pole)
			{
				const double off = std::abs(glm::dot(pole.foot - pier.middle, pier.out) - along);
				return on(pole.foot) && off < pole.width * kHalf + kHalfWidth + kRoom;
			};
			for (const Content::PadPole &pole : poles)
				if (blocked(pole))
				{
					along = glm::dot(pole.foot - pier.middle, pier.out) + pole.width * kHalf +
					        kHalfWidth + 2.0 * kRoom;
					break;
				}
			road.stops.push_back({pad, along - inner, at(along, across), at(along, beside)});
			road.stops.push_back(
			    {pad, (outer - inner) + 2.0 * across + (outer - along), at(along, -across),
			     at(along, -beside)});
		}
		std::ranges::sort(road.stops, {}, &BuggyStop::at);
	}
	return roads;
}


ShownBuggies MakeBuggies(
    entt::registry &scene, entt::entity proxy, const Dock::PlatformLayout &layout,
    const Dock::BerthClasses &classes, double now)
{
	ShownBuggies shown;
	shown.roads = BuggyRoads(layout, classes);
	for (std::size_t index = 0; index < shown.roads.size(); ++index)
	{
		const BuggyRoad &road = shown.roads[index];
		for (std::size_t corner = 0; corner < road.corners.size(); ++corner)
		{
			const glm::dvec3 from = road.corners[corner];
			const glm::dvec3 way = road.corners[(corner + 1) % road.corners.size()] - from;
			Scene::MeshComponent line = ShapeOf(Shape::Box, kLineColour, kRoadPaint);
			line.emissiveScale = {kLineColour, 1.0f};
			shown.parts.push_back(MakePart(
			    scene, proxy, from + way * kHalf + glm::dvec3{0.0, kLineTop - kLineHalf, 0.0},
			    glm::vec3{kLineWidth * kHalf, kLineHalf, glm::length(way) * kHalf}, std::move(line),
			    {0.0f, static_cast<float>(std::atan2(way.x, way.z)), 0.0f}));
		}

		// The bay's door, in the wall of whatever stands at the pier's inner end.
		const glm::dvec3 bay = (road.corners[0] + road.corners[3]) * kHalf;
		const glm::dvec3 in = glm::normalize(road.corners[0] - road.corners[1]);
		const auto wall = std::ranges::find_if(
		    layout.decks,
		    [&](const Dock::Box &box)
		    {
			    const glm::dvec3 off =
			        glm::abs(bay + glm::dvec3{0.0, 2.0 * kDoorHalfHeight, 0.0} - box.centre) -
			        box.size * kHalf;
			    const glm::dvec3 side = glm::abs(glm::cross(in, glm::dvec3{0.0, 1.0, 0.0}));
			    return off.y < 0.0 && glm::dot(off, side) < -kDoorHalfWidth;
		    });
		if (wall != layout.decks.end())
		{
			const double face = glm::dot(wall->centre, in) - glm::dot(wall->size, glm::abs(in)) * kHalf;
			shown.parts.push_back(MakePart(
			    scene, proxy,
			    bay + in * (face - glm::dot(bay, in)) + glm::dvec3{0.0, kDoorHalfHeight, 0.0},
			    glm::vec3{
			        std::abs(in.x) > kHalf ? kDoorDepth : kDoorHalfWidth, kDoorHalfHeight,
			        std::abs(in.z) > kHalf ? kDoorDepth : kDoorHalfWidth},
			    ShapeOf(Shape::Box, kJawColour)));
		}

		for (std::size_t number = 0; number < kBuggies; ++number)
		{
			Buggy &buggy = shown.buggies.emplace_back();
			buggy.road = index;
			buggy.at = std::fmod(
			    now * kMetresPerSecond +
			        road.length * static_cast<double>(number) / static_cast<double>(kBuggies),
			    road.length);
			Place(road, buggy, glm::pi<double>());
			MakeBuggy(scene, proxy, buggy, shown.parts);
			Show(scene, buggy);
		}
	}
	return shown;
}


void DriveBuggies(
    entt::registry &scene, ShownBuggies &shown, std::span<const PadWork> work, double seconds)
{
	const auto at = [&](std::size_t pad) { return pad < work.size() ? work[pad] : PadWork::None; };
	for (Buggy &buggy : shown.buggies)
	{
		const BuggyRoad &road = shown.roads[buggy.road];
		const auto others = [&](const auto &test)
		{
			return std::ranges::any_of(
			    shown.buggies, [&](const Buggy &other)
			    { return &other != &buggy && other.road == buggy.road && test(other); });
		};
		if (buggy.stop)
		{
			const BuggyStop &stop = road.stops[*buggy.stop];
			const double in = glm::distance(stop.from, stop.to) / kMetresPerSecond;
			const double leaves = in + kCallSeconds;
			const bool stood = buggy.calling < leaves;

			// The ship let go: straight back to the road.
			if (stood && at(stop.pad) == PadWork::None)
				buggy.calling = leaves + in - std::min(buggy.calling, in);
			buggy.calling += seconds;
			if (stood && buggy.calling >= leaves && at(stop.pad) == PadWork::Load)
				buggy.laden = false;
			if (stood && buggy.calling >= leaves && at(stop.pad) == PadWork::Unload)
				buggy.laden = true;
			if (buggy.calling >= leaves + in)
			{
				buggy.calling = leaves + in;
				if (!others(
				        [&](const Buggy &other)
				        {
					        return !other.stop &&
					               std::abs(std::remainder(other.at - buggy.at, road.length)) < kGap;
				        }))
					buggy.stop.reset();
			}
		}
		else
		{
			const double to = buggy.at + seconds * kMetresPerSecond;
			if (buggy.at < road.bay && to >= road.bay)
				buggy.laden = std::ranges::any_of(
				    road.stops, [&](const BuggyStop &stop) { return at(stop.pad) == PadWork::Load; });
			const auto stop = std::ranges::find_if(
			    road.stops,
			    [&](const BuggyStop &candidate)
			    {
				    const auto index = static_cast<std::size_t>(&candidate - road.stops.data());
				    return candidate.at > buggy.at && candidate.at <= to &&
				           at(candidate.pad) != PadWork::None &&
				           !others([&](const Buggy &other) { return other.stop == index; });
			    });
			if (stop != road.stops.end())
			{
				buggy.at = stop->at;
				buggy.stop = static_cast<std::size_t>(stop - road.stops.begin());
				buggy.calling = 0.0;
			}
			else
				buggy.at = std::fmod(to, road.length);
		}
		Place(road, buggy, seconds * kTurnPerSecond);
		Show(scene, buggy);
	}
}
} // namespace Manifest::Client
