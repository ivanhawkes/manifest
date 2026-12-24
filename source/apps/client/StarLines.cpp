#include "StarLines.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <utility>

#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/Factory.h>
#include <RmlUi/Core/RenderManager.h>
#include <glm/common.hpp>
#include <glm/geometric.hpp>

namespace Manifest::Client
{
namespace
{
// A dashed line's dashes and the gaps between them, in dp.
constexpr double kDash = 14.0;
constexpr double kDashGap = 9.0;

glm::dvec2 Way(int side, int sides)
{
	const double turn = 2.0 * std::numbers::pi * side / sides;
	return {std::cos(turn), std::sin(turn)};
}
} // namespace


void Drawing::Stroke(const glm::dvec2 &from, const glm::dvec2 &to, double width, Rml::Colourb colour)
{
	const double length = glm::distance(from, to);
	if (!(length > 0.0))
		return;
	const glm::dvec2 along = (to - from) / length;
	const glm::dvec2 across{-along.y, along.x};
	const std::array<double, 4> offsets = Faded(width);
	const int first = Count();
	for (const glm::dvec2 &end : {from, to})
		for (std::size_t row = 0; row < offsets.size(); ++row)
			Add((end * m_pixels) + (across * offsets[row]), colour, row == 1 || row == 2);
	for (int row = 0; row < 3; ++row)
		Quad(first + row, first + row + 1, first + row + 5, first + row + 4);
}


void Drawing::Path(std::span<const glm::dvec2> places, double width, Rml::Colourb colour)
{
	for (std::size_t at = 1; at < places.size(); ++at)
	{
		Stroke(places[at - 1], places[at], width, colour);
		if (at + 1 < places.size())
			Disc(places[at], width / 2.0, colour);
	}
}


void Drawing::Dashes(const glm::dvec2 &from, const glm::dvec2 &to, double width, Rml::Colourb colour)
{
	const double length = glm::distance(from, to);
	for (double at = 0.0; at < length; at += kDash + kDashGap)
		Stroke(
		    glm::mix(from, to, at / length), glm::mix(from, to, std::min(1.0, (at + kDash) / length)),
		    width, colour);
}


void Drawing::Ring(const glm::dvec2 &middle, double radius, double width, Rml::Colourb colour)
{
	const std::array<double, 4> offsets = Faded(width);
	const int sides = Sides(radius);
	const int first = Count();
	for (int side = 0; side < sides; ++side)
		for (std::size_t row = 0; row < offsets.size(); ++row)
			Add((middle * m_pixels) +
			        (Way(side, sides) * std::max(0.0, (radius * m_pixels) + offsets[row])),
			    colour, row == 1 || row == 2);
	for (int side = 0; side < sides; ++side)
		for (int row = 0; row < 3; ++row)
		{
			const int here = first + (4 * side) + row;
			const int next = first + (4 * ((side + 1) % sides)) + row;
			Quad(here, here + 1, next + 1, next);
		}
}


void Drawing::Disc(const glm::dvec2 &middle, double radius, Rml::Colourb colour)
{
	const int sides = Sides(radius);
	const int first = Count();
	Add(middle * m_pixels, colour, true);
	for (int side = 0; side < sides; ++side)
		for (const double edge : {-0.5, 0.5})
			Add((middle * m_pixels) + (Way(side, sides) * std::max(0.0, (radius * m_pixels) + edge)),
			    colour, edge < 0.0);
	for (int side = 0; side < sides; ++side)
	{
		const int here = first + 1 + (2 * side);
		const int next = first + 1 + (2 * ((side + 1) % sides));
		m_mesh.indices.insert(m_mesh.indices.end(), {first, here, next});
		Quad(here, here + 1, next + 1, next);
	}
}


Rml::Mesh Drawing::Take()
{
	return std::move(m_mesh);
}


std::array<double, 4> Drawing::Faded(double width) const
{
	const double inner = std::max(0.0, (width * m_pixels / 2.0) - 0.5);
	return {-inner - 1.0, -inner, inner, inner + 1.0};
}


int Drawing::Sides(double radius) const
{
	constexpr double kSide = 2.0;
	constexpr int kLeast = 16;
	constexpr int kMost = 256;
	const double sides = 2.0 * std::numbers::pi * radius * m_pixels / kSide;
	return static_cast<int>(std::clamp<double>(sides, kLeast, kMost));
}


int Drawing::Count() const
{
	return static_cast<int>(m_mesh.vertices.size());
}


void Drawing::Add(const glm::dvec2 &at, Rml::Colourb colour, bool solid)
{
	m_mesh.vertices.push_back(
	    {{static_cast<float>(at.x), static_cast<float>(at.y)},
	     solid ? colour.ToPremultiplied() : Rml::ColourbPremultiplied{0, 0, 0, 0},
	     {0.0f, 0.0f}});
}


void Drawing::Quad(int a, int b, int c, int d)
{
	m_mesh.indices.insert(m_mesh.indices.end(), {a, b, c, a, c, d});
}


StarLines::StarLines(const Rml::String &tag) : Rml::Element{tag}
{
}


void StarLines::Register()
{
	// RmlUi keeps the pointer for as long as it runs.
	static Rml::ElementInstancerGeneric<StarLines> instancer;
	Rml::Factory::RegisterElementInstancer("starlines", &instancer);
}


bool StarLines::Show(const Rml::Mesh &mesh, std::uint64_t revision)
{
	if (m_revision == revision)
		return false;
	m_revision = revision;
	m_geometry = GetRenderManager()->MakeGeometry(Rml::Mesh{mesh});
	return true;
}


void StarLines::OnRender()
{
	if (m_geometry)
		m_geometry.Render(GetAbsoluteOffset(Rml::BoxArea::Content));
}


RMLUI_RTTI_Define(StarLines)
} // namespace Manifest::Client
