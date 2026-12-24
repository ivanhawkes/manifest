#pragma once

#include <array>
#include <cstdint>
#include <span>

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/Geometry.h>
#include <RmlUi/Core/Mesh.h>
#include <glm/vec2.hpp>

namespace Manifest::Client
{
// A mesh of strokes and discs in dp, at so many pixels to one, each edge faded over the pixel it lies
// in, so that a line is as clean at any angle: what the galaxy panel and the cabin's centre screen
// draw in the element <starlines>.
class Drawing
{
  public:
	explicit Drawing(double pixels) : m_pixels{pixels}
	{
	}

	void Stroke(const glm::dvec2 &from, const glm::dvec2 &to, double width, Rml::Colourb colour);

	// Strokes from place to place, rounded where they turn.
	void Path(std::span<const glm::dvec2> places, double width, Rml::Colourb colour);

	void Dashes(const glm::dvec2 &from, const glm::dvec2 &to, double width, Rml::Colourb colour);

	void Ring(const glm::dvec2 &middle, double radius, double width, Rml::Colourb colour);

	void Disc(const glm::dvec2 &middle, double radius, Rml::Colourb colour);

	Rml::Mesh Take();

  private:
	// Where a stroke's four rows of points lie from its middle, in pixels: the outer two, clear, a
	// pixel past the inner two.
	std::array<double, 4> Faded(double width) const;

	// Enough for a round that shows no corners: a side of about two pixels.
	int Sides(double radius) const;

	int Count() const;

	void Add(const glm::dvec2 &at, Rml::Colourb colour, bool solid);

	void Quad(int a, int b, int c, int d);

	double m_pixels{1.0};
	Rml::Mesh m_mesh;
};

// <starlines>: a mesh drawn from its left top corner under what the document has over it.
class StarLines final : public Rml::Element
{
  public:
	RMLUI_RTTI_DeclareWithParent(StarLines, Rml::Element)

	    explicit StarLines(const Rml::String &tag);

	// The element known to RmlUi, before a document that has one is loaded.
	static void Register();

	// The mesh of that revision, which is not 0, shown from the next layout: false if it is already.
	bool Show(const Rml::Mesh &mesh, std::uint64_t revision);

  protected:
	void OnRender() override;

  private:
	Rml::Geometry m_geometry;
	std::uint64_t m_revision{0};
};
} // namespace Manifest::Client
