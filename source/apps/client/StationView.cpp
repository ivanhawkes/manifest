#include "StationView.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <string_view>

#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>

#include <jettison/scene/CameraRigs.h>
#include <jettison/scene/Components.h>
#include <jettison/scene/Shape.h>

#include <manifest/content/PadPoles.h>

#include "SceneParts.h"

namespace Manifest::Client
{
namespace
{
namespace Dock = Jettison::Dock;
namespace Scene = Jettison::Scene;
using Scene::Shape;

constexpr std::string_view kDeck = "materials/stations/station-deck.material.yaml";
constexpr std::string_view kWall = "materials/stations/station-wall.material.yaml";
constexpr std::string_view kEdge = "materials/stations/station-edge.material.yaml";
constexpr std::string_view kPlate = "materials/stations/station-pad.material.yaml";
constexpr std::string_view kPaint = "materials/stations/pad-paint.material.yaml";
constexpr std::string_view kLamp = "materials/stations/pad-lamp.material.yaml";
constexpr std::string_view kBlinking = "materials/stations/pad-lamp-blinking.material.yaml";

// The deck's plating is the top of each deck and pier, this deep, over its walls.
constexpr double kDeckDepth = 0.25;

// The line along a drop: its width, and how far it and a pad's layers stand over the deck, in metres.
// Millimetres would fight with the deck's face at a few kilometres, and a hull at rest is seen in
// more than these.
constexpr double kEdgeWidth = 1.0;
constexpr double kPlateTop = 0.01;
constexpr double kPaintTop = 0.02;
constexpr double kMarkTop = 0.03;
constexpr float kHalfLayer = 0.005f;

constexpr glm::vec3 kWhite{1.0f};
constexpr glm::vec3 kLineColour{0.95f, 0.72f, 0.12f};

// A pad's markings as shares of its width: its lines, at least as wide as a hand is long; its number's
// height; its corner marks' size; and half its arrow's width.
constexpr float kLineShare = 0.012f;
constexpr float kLeastLine = 0.1f;
constexpr float kNumberShare = 0.2f;
constexpr float kMarkShare = 0.1f;
constexpr float kArrowShare = 0.14f;

// And where they are: its line's ends and its number's middle in shares of its length towards the nose,
// its number's middle in shares of its width to the right.
constexpr float kLineFrom = -0.46f;
constexpr float kLineTo = 0.46f;
constexpr glm::vec2 kNumberAt{0.275f, 0.28f};

// The rings about a pad's middle, in metres: one as wide as the clamps reach across, so a ship whose
// middle is in it is held, and one still in sight from under a hull about to touch; and their inner
// radius as a share of it.
constexpr std::array<double, 2> kTouchdownRings{Dock::kClampAcross, 0.5};
constexpr float kRingInner = 0.95f;

// A digit as seven bars, read with the nose's way up: as wide as this share of its height, its bars
// this thick, the next digit this far on.
constexpr float kDigitWidth = 0.55f;
constexpr float kDigitLine = 0.16f;
constexpr float kDigitStep = 0.8f;

// Each bar's two ends in half-widths and half-heights of the digit: top, upper right, lower right,
// bottom, lower left, upper left, middle; and the bars each digit is made of, by those bits.
struct Bar
{
	glm::vec2 from;
	glm::vec2 to;
};
constexpr std::array<Bar, 7> kBars{{
    {{-1, 1}, {1, 1}},
    {{1, 1}, {1, 0}},
    {{1, 0}, {1, -1}},
    {{-1, -1}, {1, -1}},
    {{-1, 0}, {-1, -1}},
    {{-1, 1}, {-1, 0}},
    {{-1, 0}, {1, 0}},
}};
constexpr std::array<unsigned, 10> kDigitBars{0b0111111, 0b0000110, 0b1011011, 0b1001111, 0b1100110,
                                              0b1101101, 0b1111101, 0b0000111, 0b1111111, 0b1101111};

// A ring mark's inner radius, and a bar mark's thickness, as shares of the mark.
constexpr float kMarkRing = 0.6f;
constexpr float kMarkBar = 0.3f;

// A pole's head and the lamp on top of it, in widths of the pole; and an own pad's lamp's least radius
// as a share of its distance, about four pixels of a 1080-line picture.
constexpr float kHeadWidths = 3.0f;
constexpr float kLampWidths = 1.5f;
constexpr float kLeastLampShare = 0.004f;

// A floodlight: the light it gives the middle of its pad, about half the sun's; its colour; its reach
// in shares of the way there; and its cone's half-angles in radians. It is aimed this share of the way
// along from the pad's middle to abreast of its pole.
constexpr float kFloodIrradiance = 1.6f;
constexpr glm::vec3 kFloodColour{0.92f, 0.95f, 1.0f};
constexpr float kFloodReach = 2.5f;
constexpr float kFloodInner = 0.45f;
constexpr float kFloodOuter = 0.85f;
constexpr double kFloodAlong = 0.6;

// A clamp, in its own units, its root on the deck and +X towards the hull: a post that rises out of the
// deck, an arm hinged on its top that swings over, and a jaw that slides out of the arm, biting this
// high and with its face this far out (after the retired space sample's). The size of one is the
// height it bites at over that.
constexpr double kJawHeight = 0.85;
constexpr double kJawReach = 0.94;
constexpr glm::dvec3 kPostHalf{0.14, 0.5, 0.22};
constexpr glm::dvec3 kArmHalf{0.07, 0.35, 0.12};
constexpr glm::dvec3 kJawHalf{0.12, 0.08, 0.3};
constexpr double kHingeSunk = -0.8;
constexpr double kHingeRaised = 1.0;
constexpr double kJawIn = 0.7;
constexpr double kJawOut = 0.85;
constexpr double kArmSwing = 1.75;
constexpr std::size_t kClampParts = 3;

// Open, a clamp stands this much raised, where one for the pad's largest hull would. Closing, it sinks,
// rises where it fits the hull, swings and bites, each done at this share of the way; in this many
// seconds, and in fewer opening, since the ship lifts at once.
constexpr double kStanding = 0.3;
constexpr double kSunk = 0.2;
constexpr double kRaised = 0.6;
constexpr double kSwung = 0.9;
constexpr double kCloseSeconds = 2.5;
constexpr double kOpenSeconds = 1.2;

// How far fore and aft of its middle, as a share of its length, the pad's largest hull would be held.
constexpr double kOpenAlong = 0.15;

// How far from a ship a pad's edge is floodlit, and from its own ship.
constexpr double kFloodMetres = 150.0;
constexpr double kOwnFloodMetres = 2000.0;

// The landing light: the light it gives the plate at any height, about the sun's; the heights over the
// pad it is lit between, in metres; and its cone's half-angles in radians, its edge sharp and as far
// out as the ship is high.
constexpr float kLandingIrradiance = 3.0f;
constexpr double kLeastLandingHeight = 0.2;
constexpr double kMostLandingHeight = 60.0;
constexpr float kLandingInner = 0.74f;
constexpr float kLandingOuter = 0.79f;

// What a pad's lamps and marks are coloured for its sign.
glm::vec4 SignColour(PadSign sign)
{
	switch (sign)
	{
		case PadSign::Free: return {0.1f, 1.0f, 0.25f, 1.0f};
		case PadSign::Held: return {1.0f, 0.55f, 0.02f, 1.0f};
		case PadSign::Taken: return {1.0f, 0.06f, 0.03f, 1.0f};
		case PadSign::Own: return {0.2f, 0.65f, 1.0f, 1.0f};
		case PadSign::Unknown: break;
	}
	return glm::vec4{0.0f};
}


Scene::MeshComponent LampOf(Shape shape, PadSign sign)
{
	Scene::MeshComponent lamp = ShapeOf(shape, kWhite, sign == PadSign::Own ? kBlinking : kLamp);
	lamp.emissiveScale = SignColour(sign);
	return lamp;
}


// A flat bar of the width on a pad, its top that high, between two points of it: to the right, and
// towards the nose.
entt::entity Bar2d(
    entt::registry &scene, entt::entity pad, const glm::vec2 &from, const glm::vec2 &to, float width,
    double top, Scene::MeshComponent mesh)
{
	const glm::vec2 middle = (from + to) * 0.5f;
	const glm::vec2 along = to - from;
	return MakePart(
	    scene, pad, {middle.x, top - kHalfLayer, -middle.y},
	    {width * 0.5f, kHalfLayer, glm::length(along) * 0.5f}, std::move(mesh),
	    {0.0f, std::atan2(along.x, -along.y), 0.0f});
}


// Boxes on the station's proxy: a deck's or a pier's walls under its plating, and the lines along its
// drops.
void MakeDeck(
    entt::registry &scene, entt::entity proxy, const Dock::Box &box, std::vector<entt::entity> &parts)
{
	const glm::dvec3 half = box.size * kHalf;
	const double top = box.centre.y + half.y;
	const auto add = [&](const glm::dvec3 &centre, const glm::dvec3 &size, std::string_view material)
	{
		parts.push_back(MakePart(
		    scene, proxy, centre, glm::vec3{size * kHalf}, ShapeOf(Shape::Box, kWhite, material)));
	};
	add({box.centre.x, box.centre.y - kDeckDepth * kHalf, box.centre.z},
	    {box.size.x, box.size.y - kDeckDepth, box.size.z}, kWall);
	add({box.centre.x, top - kDeckDepth * kHalf, box.centre.z}, {box.size.x, kDeckDepth, box.size.z},
	    kDeck);
	constexpr double kThick = 2.0 * kHalfLayer;
	const double height = top + kPlateTop - kHalfLayer;
	const double inset = kEdgeWidth * kHalf;
	for (const double side : {-1.0, 1.0})
	{
		add({box.centre.x, height, box.centre.z + side * (half.z - inset)},
		    {box.size.x, kThick, kEdgeWidth}, kEdge);
		add({box.centre.x + side * (half.x - inset), height, box.centre.z},
		    {kEdgeWidth, kThick, box.size.z - 2.0 * kEdgeWidth}, kEdge);
	}
}


// A pad's plate and its paint, on its node.
void PaintPad(
    entt::registry &scene, const ShownPad &pad, std::size_t number, std::vector<entt::entity> &parts)
{
	const glm::vec2 size = pad.size;
	const float line = std::max(size.x * kLineShare, kLeastLine);
	const auto paint =
	    [&](const glm::vec2 &from, const glm::vec2 &to, float width, const glm::vec3 &colour)
	{
		Scene::MeshComponent mesh = ShapeOf(Shape::Box, colour, kPaint);
		mesh.emissiveScale = {colour, 1.0f};
		parts.push_back(Bar2d(scene, pad.node, from, to, width, kPaintTop, std::move(mesh)));
	};
	parts.push_back(Bar2d(
	    scene, pad.node, {0.0f, -size.y * 0.5f}, {0.0f, size.y * 0.5f}, size.x, kPlateTop,
	    ShapeOf(Shape::Box, kWhite, kPlate)));

	const glm::vec2 edge = (size - line) * 0.5f;
	for (const float side : {-1.0f, 1.0f})
	{
		paint({side * edge.x, -size.y * 0.5f}, {side * edge.x, size.y * 0.5f}, line, kWhite);
		paint(
		    {line - size.x * 0.5f, side * edge.y}, {size.x * 0.5f - line, side * edge.y}, line, kWhite);
	}

	// The line the ship lies along, to the arrow its nose goes by.
	const glm::vec2 tip{0.0f, size.y * kLineTo};
	const float arrow = size.x * kArrowShare;
	paint({0.0f, size.y * kLineFrom}, tip, line, kLineColour);
	for (const float side : {-1.0f, 1.0f})
		paint({side * arrow, tip.y - arrow}, tip, line * 2.0f, kLineColour);

	for (const double radius : kTouchdownRings)
	{
		Scene::MeshComponent ring = ShapeOf(Shape::Ring, kWhite, kPaint);
		ring.emissiveScale = {kWhite, 1.0f};
		ring.innerRadius = kRingInner;
		parts.push_back(MakePart(
		    scene, pad.node, {0.0, kMarkTop, 0.0}, glm::vec3{static_cast<float>(radius)},
		    std::move(ring)));
	}

	const float height = size.x * kNumberShare;
	const glm::vec2 half = glm::vec2{height * kDigitWidth, height} * 0.5f;
	const std::string digits = std::to_string(number);
	glm::vec2 middle = kNumberAt * size;
	middle.x -= height * kDigitStep * 0.5f * static_cast<float>(digits.size() - 1);
	for (const char digit : digits)
	{
		for (std::size_t bar = 0; bar < kBars.size(); ++bar)
			if ((kDigitBars[static_cast<std::size_t>(digit - '0')] >> bar & 1u) != 0)
				paint(
				    middle + kBars[bar].from * half, middle + kBars[bar].to * half, height * kDigitLine,
				    kWhite);
		middle.x += height * kDigitStep;
	}
}


// A pole beside a pad: the post, its head leaning over the pad, its floodlight and the lamp on top.
void MakePole(
    entt::registry &scene, entt::entity proxy, const Manifest::Content::PadPole &pole, ShownPad &pad,
    std::vector<entt::entity> &parts)
{
	const glm::dquat turn = scene.get<Scene::PlacementComponent>(pad.node).orientation;
	const glm::dvec3 foot = glm::conjugate(turn) * (pole.foot - pad.at);
	const entt::entity node = parts.emplace_back(MakeNode(scene, proxy, pole.foot, turn));
	const auto width = static_cast<float>(pole.width);
	const double half = pole.height * kHalf;
	parts.push_back(MakePart(
	    scene, node, {0.0, half, 0.0}, {width * 0.5f, static_cast<float>(half), width * 0.5f},
	    ShapeOf(Shape::Box, kFrameColour)));
	const glm::dvec3 head{0.0, pole.height, 0.0};
	parts.push_back(MakePart(
	    scene, node, head, glm::vec3{width * kHeadWidths, width, width * kHeadWidths} * 0.5f,
	    ShapeOf(Shape::Box, kFrameColour)));
	pad.lampRadius = width * kLampWidths * 0.5f;
	pad.lamps.push_back(parts.emplace_back(MakePart(
	    scene, node, head + glm::dvec3{0.0, width, 0.0}, glm::vec3{pad.lampRadius},
	    LampOf(Shape::IcoSphere, PadSign::Unknown))));

	// Across the pad, no pole in the light's way, since the light asks for no shadows.
	const glm::dvec3 towards = glm::dvec3{0.0, 0.0, foot.z * kFloodAlong} - (foot + head);
	const auto distance = static_cast<float>(glm::length(towards));
	const entt::entity flood =
	    parts.emplace_back(MakeNode(scene, node, head, Scene::LookRotation(towards)));
	Scene::LightComponent light;
	light.type = Scene::LightType::Spot;
	light.color = kFloodColour;
	light.intensity = kFloodIrradiance * distance * distance;
	light.range = distance * kFloodReach;
	light.innerConeAngle = kFloodInner;
	light.outerConeAngle = kFloodOuter;
	light.active = false;
	scene.emplace<Scene::LightComponent>(flood, light);
	pad.floodlights.push_back(flood);
}


// A pad's clamps placed for how far closed they are.
void PoseClamps(entt::registry &scene, const ShownPad &pad)
{
	const double closed = pad.closed.value_or(0.0);
	const auto share = [&](double from, double to)
	{ return std::clamp((closed - from) / (to - from), 0.0, 1.0); };
	const ClampFit &fit = closed < kSunk ? pad.open : pad.held;
	const double raised =
	    closed < kSunk ? kStanding * (1.0 - share(0.0, kSunk)) : share(kSunk, kRaised);
	const double hinge = glm::mix(kHingeSunk, kHingeRaised, raised);
	const double swing = kArmSwing * share(kRaised, kSwung);
	const double jaw = glm::mix(kJawIn, kJawOut, share(kSwung, 1.0));
	const glm::dvec2 arm{std::sin(swing), std::cos(swing)};
	for (std::size_t index = 0; index < pad.clamps.size(); ++index)
	{
		const std::size_t clamp = index / kClampParts;
		const double side = clamp < 2 ? 1.0 : -1.0;
		const double end = clamp % 2 == 0 ? -1.0 : 1.0;
		glm::dvec2 middle{0.0, raised * kHalf};
		glm::dvec3 half{kPostHalf.x, kPostHalf.y * raised, kPostHalf.z};
		double turn = 0.0;
		if (const std::size_t part = index % kClampParts; part != 0)
		{
			middle = glm::dvec2{0.0, hinge} + arm * (part == 1 ? kArmHalf.y : jaw);
			half = part == 1 ? kArmHalf : kJawHalf;
			turn = swing;
		}
		auto &transform = scene.get<Scene::TransformComponent>(pad.clamps[index]);
		transform.translation = {
		    side * (fit.out + (kJawReach - middle.x) * fit.size), middle.y * fit.size, end * fit.along};
		transform.rotation = {0.0f, 0.0f, static_cast<float>(side * turn)};
		transform.scale = glm::vec3{half * fit.size};
	}
}


// The marks at a pad's corners, inside its outline.
void MarkPad(Scene::Scene &shown, ShownPad &pad)
{
	entt::registry &scene = shown.Registry();
	for (const entt::entity mark : pad.marks)
		shown.Destroy(mark);
	pad.marks.clear();
	if (pad.sign == PadSign::Unknown)
		return;
	const float half = pad.size.x * kMarkShare * 0.5f;
	const float line = std::max(pad.size.x * kLineShare, kLeastLine);
	const glm::vec2 corner = pad.size * 0.5f - 2.0f * line - half;
	const auto bar = [&](const glm::vec2 &from, const glm::vec2 &to)
	{
		pad.marks.push_back(Bar2d(
		    scene, pad.node, from, to, half * 2.0f * kMarkBar, kMarkTop, LampOf(Shape::Box, pad.sign)));
	};
	for (const float side : {-1.0f, 1.0f})
		for (const float end : {-1.0f, 1.0f})
		{
			const glm::vec2 at{side * corner.x, end * corner.y};
			if (pad.sign == PadSign::Taken)
			{
				bar(at - half, at + half);
				bar(at + glm::vec2{-half, half}, at + glm::vec2{half, -half});
			}
			else if (pad.sign == PadSign::Held)
				bar(at - glm::vec2{half, 0.0f}, at + glm::vec2{half, 0.0f});
			else
			{
				Scene::MeshComponent ring = LampOf(Shape::Ring, pad.sign);
				ring.innerRadius = kMarkRing;
				pad.marks.push_back(MakePart(
				    scene, pad.node, {at.x, kMarkTop, -at.y}, glm::vec3{half}, std::move(ring)));
			}
		}
}
} // namespace


std::vector<PadSign> PadSigns(
    const entt::registry &world, entt::entity station, entt::entity ship,
    const std::vector<Dock::BerthState> *pStreamed)
{
	std::vector<PadSign> signs;
	for (const entt::entity entity : world.get<Dock::Platform>(station).berths)
	{
		const auto &berth = world.get<Dock::Berth>(entity);
		const std::size_t index = signs.size();
		PadSign &sign = signs.emplace_back(PadSign::Unknown);
		if (berth.vehicle == ship && ship != entt::null)
			sign = PadSign::Own;
		else if (berth.display)
			sign = PadSign::Taken;
		else if (pStreamed == nullptr || index < pStreamed->size())
			switch (pStreamed == nullptr ? berth.state : (*pStreamed)[index])
			{
				case Dock::BerthState::Free: sign = PadSign::Free; break;
				case Dock::BerthState::Reserved: sign = PadSign::Held; break;
				case Dock::BerthState::Holding: sign = PadSign::Taken; break;
			}
	}
	return signs;
}


ShownStation MakeStation(
    entt::registry &scene, entt::entity proxy, const Dock::PlatformLayout &layout,
    const Dock::BerthClasses &classes)
{
	ShownStation station;
	station.parts.push_back(proxy);
	const std::vector<Content::PadPole> poles = Content::PadPoles(layout, classes);
	for (const Dock::Box &box : Dock::Structure(layout))
		if (std::ranges::none_of(
		        poles, [&](const Content::PadPole &pole) { return pole.box.centre == box.centre; }))
			MakeDeck(scene, proxy, box, station.parts);
	for (const Dock::BerthLayout &berth : layout.berths)
	{
		ShownPad &pad = station.pads.emplace_back();
		pad.at = berth.position;
		pad.up = berth.normal;
		pad.size = Dock::BerthClassOf(classes, berth.berthClass, layout.displayName).berthSize;
		pad.node = station.parts.emplace_back(
		    MakeNode(scene, proxy, berth.position, Dock::BerthOrientation(berth)));
		PaintPad(scene, pad, station.pads.size(), station.parts);

		// Its largest hull held by the sides of its box.
		const glm::dvec3 largest{
		    Dock::BerthClassOf(classes, berth.berthClass, layout.displayName).largestVehicle};
		pad.open = FitClamps(
		    {largest.y * kHalf, (Dock::kClampGripHeight - kHalf) * largest.z, kOpenAlong * largest.x},
		    largest.z);

		// And small enough to stand on the pad beside it.
		pad.open.size =
		    std::min(pad.open.size, (pad.size.x * kHalf - pad.open.out) / (kJawReach + kPostHalf.x));
		pad.held = pad.open;
		for (std::size_t clamp = 0; clamp < Dock::kClamps; ++clamp)
			for (const glm::vec3 &colour : {kFrameColour, kArmColour, kJawColour})
				pad.clamps.push_back(station.parts.emplace_back(MakePart(
				    scene, pad.node, glm::dvec3{0.0}, glm::vec3{0.0f}, ShapeOf(Shape::Box, colour))));
	}
	for (const Content::PadPole &pole : poles)
		MakePole(scene, proxy, pole, station.pads[pole.berth], station.parts);
	return station;
}


void ShowPads(
    Scene::Scene &shown, ShownStation &station, std::span<const PadSign> signs, const glm::dvec3 &ship)
{
	entt::registry &scene = shown.Registry();
	for (std::size_t index = 0; index < station.pads.size(); ++index)
	{
		ShownPad &pad = station.pads[index];
		const PadSign sign = index < signs.size() ? signs[index] : PadSign::Unknown;
		if (sign != pad.sign)
		{
			pad.sign = sign;
			MarkPad(shown, pad);
			for (const entt::entity lamp : pad.lamps)
				scene.get<Scene::MeshComponent>(lamp) = LampOf(Shape::IcoSphere, sign);
		}

		const bool own = sign == PadSign::Own;
		const double distance = glm::distance(pad.at, ship);
		const bool lit =
		    distance - glm::length(pad.size) * kHalf <= (own ? kOwnFloodMetres : kFloodMetres);
		for (const entt::entity flood : pad.floodlights)
			scene.get<Scene::LightComponent>(flood).active = lit;
		const float radius =
		    own ? std::max(pad.lampRadius, static_cast<float>(distance) * kLeastLampShare)
		        : pad.lampRadius;
		for (const entt::entity lamp : pad.lamps)
			scene.get<Scene::TransformComponent>(lamp).scale = glm::vec3{radius};
	}
}


ClampFit FitClamps(const glm::dvec3 &grip, double height)
{
	return {grip.x, grip.z, (grip.y + height * kHalf) / kJawHeight};
}


void ShowClamps(
    entt::registry &scene, ShownStation &station, std::span<const std::optional<ClampFit>> holds,
    double seconds)
{
	for (std::size_t index = 0; index < std::min(station.pads.size(), holds.size()); ++index)
	{
		ShownPad &pad = station.pads[index];
		const std::optional<ClampFit> &hold = holds[index];
		if (hold)
			pad.held = *hold;
		const double to = hold ? 1.0 : 0.0;
		if (pad.closed == to)
			continue;
		pad.closed = !pad.closed ? to
		             : hold      ? std::min(*pad.closed + seconds / kCloseSeconds, to)
		                         : std::max(*pad.closed - seconds / kOpenSeconds, to);
		PoseClamps(scene, pad);
	}
}


void ShowLandingLight(
    Scene::LightComponent &light, const ShownStation &station, const glm::dvec3 &ship, double rest)
{
	light.active = false;
	const auto own = std::ranges::find(station.pads, PadSign::Own, &ShownPad::sign);
	if (own == station.pads.end())
		return;
	const glm::dvec3 off = ship - own->at;
	const double above = glm::dot(off, own->up);
	const double height = above - rest;
	const double beside = glm::length(off - own->up * above);
	if (height < kLeastLandingHeight || height > kMostLandingHeight || beside > glm::length(own->size))
		return;
	const auto down = static_cast<float>(height);
	light.active = true;
	light.type = Scene::LightType::Spot;
	light.color = kFloodColour;
	light.intensity = kLandingIrradiance * down * down;
	light.range = down * kFloodReach;
	light.innerConeAngle = kLandingInner;
	light.outerConeAngle = kLandingOuter;
}
} // namespace Manifest::Client
