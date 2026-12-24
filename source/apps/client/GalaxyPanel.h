#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Mesh.h>
#include <glm/vec2.hpp>

#include <jettison/ui/DataModel.h>

#include <manifest/client/ClientModel.h>
#include <manifest/client/GalaxyMap.h>

namespace Manifest::Client
{
// The galaxy panel (docs/client.md, "The galaxy panel"), ui/manifest/galaxy.rml: the map's view, panned
// and zoomed, the system and the station chosen, and what is drawn of them. Its lines, orbits and marks
// are one mesh in the element <starlines>, made here, each edge faded over a pixel so that a line is as
// clean at any angle; its names are the document's, over it.
class GalaxyPanel
{
  public:
	// The element the lines are drawn in, before the document that has one is loaded.
	static void RegisterElement();

	// The data model's "galaxy" and the panel's events.
	void Bind(Jettison::Ui::DataModel &data);

	// The panel made again from the map and the screens' rows, in the document while it is shown; what
	// an ID is called is the player's language's. Nothing is drawn until the document has been laid
	// out.
	void Present(
	    Rml::ElementDocument &document, GalaxyMap map, const Screen &screen, std::string_view language,
	    const std::function<std::string(const std::string &)> &named);

  private:
	// A system or a station chosen, which the view goes to: a planet's is its system.
	void Choose(const std::string &id);

	// The view sought, zoomed by the factor about a point of the frame, in dp from its left top corner.
	void Zoom(double factor, const glm::dvec2 &about);

	void SeekWhole();

	void SeekChosen();

	// The rows of the side for what is chosen, and the marks and lines at the view.
	void ShowChosen(const Screen &screen);

	void ShowPlaces(
	    Rml::ElementDocument &document, const std::function<std::string(const std::string &)> &named);

	Rml::Mesh Draw(double pixels) const;

	glm::dvec2 InFrame(const glm::dvec2 &place) const;

	// Whether the view is near enough for a planet's stations to be told apart; until it is, one is
	// drawn at its planet.
	bool StationsApart() const;

	glm::dvec2 Seat(const MapPlanet &planet, const MapStation &station) const;

	// The way of the journey chosen, from the ship's place to the station's, in the frame.
	std::vector<glm::dvec2> WayInFrame() const;

	Jettison::Ui::DataModel *m_pData{nullptr};
	GalaxyMap m_map;
	GalaxyScreen m_screen;

	// The map's frame in dp, its left top corner in the window's pixels and the pixels to a dp.
	glm::dvec2 m_size{0.0};
	glm::dvec2 m_corner{0.0};
	double m_pixels{1.0};

	// The view shown and the one it goes to; the whole map's scale, which bounds the zoom; and when the
	// view last moved.
	MapView m_view;
	MapView m_sought;
	double m_wholeScale{0.0};
	std::optional<std::chrono::steady_clock::time_point> m_movedAt;

	// What the view is to be sought for again, once the rows and the frame are known.
	enum class Seek : std::uint8_t
	{
		Nothing,
		Whole,
		Chosen
	};
	Seek m_seek{Seek::Whole};

	// Whether an event has moved the view or chosen a place since it was last drawn.
	bool m_stale{false};

	// The pointer as the drag under way last moved it, in the window's pixels, and how far it has come:
	// past a hand's shake, its release over a mark is no click on it.
	std::optional<glm::dvec2> m_dragged;
	double m_dragLength{0.0};

	// How wide each ID's name is, in dp, by its kind's type, in the language and size it was measured.
	std::map<std::string, glm::dvec2, std::less<>> m_nameSizes;
	std::string m_measured;

	// The lines last made, by a count that a document read again has not drawn.
	Rml::Mesh m_mesh;
	std::uint64_t m_revision{0};
};
} // namespace Manifest::Client
