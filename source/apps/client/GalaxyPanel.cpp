#include "GalaxyPanel.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <numbers>
#include <span>
#include <utility>

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/ElementUtilities.h>
#include <RmlUi/Core/Factory.h>
#include <RmlUi/Core/Geometry.h>
#include <RmlUi/Core/RenderManager.h>
#include <RmlUi/Core/Variant.h>
#include <glm/common.hpp>
#include <glm/geometric.hpp>

namespace Manifest::Client
{
namespace
{
constexpr std::string_view kSystem = "system";
constexpr std::string_view kPlanet = "planet";
constexpr std::string_view kStation = "station";

// The room kept about the whole map and about a journey, for the names at its edges, in dp.
constexpr double kWholeMargin = 70.0;
constexpr double kWayMargin = 110.0;

// How much of the frame's lesser side a system chosen fills, from its star to its farthest planet.
constexpr double kSystemShare = 0.36;

// How far the view zooms, of the whole map's scale: out to a little beyond it, and in to a planet's
// stations well apart.
constexpr double kLeastZoom = 0.6;
constexpr double kMostZoom = 16.0;

// What a notch of the wheel, and a press of a zoom button, zooms by.
constexpr double kWheelZoom = 1.25;
constexpr double kButtonZoom = 1.6;

// How far, in pixels, a press may drag the map and still be a click on the mark it began on.
constexpr double kShake = 6.0;

// How long the view takes to come most of the way (1 - 1/e) to what it seeks, in seconds, how near is
// there, and the most a frame moves it by, which a stall is not to jump.
constexpr double kSettleSeconds = 0.09;
constexpr double kArrivedShare = 0.002;
constexpr double kLongestFrame = 0.1;

// The scale, in dp, a system's farthest planet is drawn at before its stations are.
constexpr double kStationsFrom = 170.0;

// The frame, in dp high, from which the words are larger, as on a 1440p monitor (galaxy.rcss).
constexpr double kLargeHeight = 1300.0;

// The marks' radii in dp.
constexpr double kStarRadius = 8.0;
constexpr double kPlanetRadius = 5.0;
constexpr double kStationRadius = 3.5;
constexpr double kShipRadius = 11.0;
constexpr double kChosenRadius = 14.0;

// The lines' widths in dp, and a journey's dashes where it cannot be flown.
constexpr double kOrbitWidth = 1.0;
constexpr double kWithinWidth = 1.5;
constexpr double kLaneWidth = 2.0;
constexpr double kWayWidth = 4.0;
constexpr double kShipWidth = 2.5;
constexpr double kDash = 14.0;
constexpr double kDashGap = 9.0;

// The palette's colours, by its roles (Jettison's docs/ui.md, "The game UI's palette"), as the client's
// stylesheet has them.
const Rml::Colourb kOrbitColour{0x31, 0x32, 0x44};   // Border
const Rml::Colourb kWithinColour{0x58, 0x5b, 0x70};  // Hover, surface2
const Rml::Colourb kLaneColour{0x7f, 0x84, 0x9c};    // overlay1
const Rml::Colourb kOpenedColour{0xcb, 0xa6, 0xf7};  // mauve
const Rml::Colourb kWayColour{0x89, 0xb4, 0xfa};     // Primary, blue
const Rml::Colourb kWarningColour{0xf9, 0xe2, 0xaf}; // yellow
const Rml::Colourb kShipColour{0x94, 0xe2, 0xd5};    // teal, as the HUD's drift
const Rml::Colourb kStarColour{0xf5, 0xe0, 0xdc};    // rosewater
const Rml::Colourb kPlanetColour{0xa6, 0xad, 0xc8};  // subtext0
const Rml::Colourb kGroundColour{0x18, 0x18, 0x25};  // Surface, mantle


// A mesh of strokes and discs in pixels, each edge faded over the pixel it lies in.
class Drawing
{
  public:
	explicit Drawing(double pixels) : m_pixels{pixels}
	{
	}


	void Stroke(const glm::dvec2 &from, const glm::dvec2 &to, double width, Rml::Colourb colour)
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


	void Dashes(const glm::dvec2 &from, const glm::dvec2 &to, double width, Rml::Colourb colour)
	{
		const double length = glm::distance(from, to);
		for (double at = 0.0; at < length; at += kDash + kDashGap)
			Stroke(
			    glm::mix(from, to, at / length),
			    glm::mix(from, to, std::min(1.0, (at + kDash) / length)), width, colour);
	}


	void Ring(const glm::dvec2 &middle, double radius, double width, Rml::Colourb colour)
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


	void Disc(const glm::dvec2 &middle, double radius, Rml::Colourb colour)
	{
		const int sides = Sides(radius);
		const int first = Count();
		Add(middle * m_pixels, colour, true);
		for (int side = 0; side < sides; ++side)
			for (const double edge : {-0.5, 0.5})
				Add((middle * m_pixels) +
				        (Way(side, sides) * std::max(0.0, (radius * m_pixels) + edge)),
				    colour, edge < 0.0);
		for (int side = 0; side < sides; ++side)
		{
			const int here = first + 1 + (2 * side);
			const int next = first + 1 + (2 * ((side + 1) % sides));
			m_mesh.indices.insert(m_mesh.indices.end(), {first, here, next});
			Quad(here, here + 1, next + 1, next);
		}
	}


	Rml::Mesh Take()
	{
		return std::move(m_mesh);
	}

  private:
	// Where a stroke's four rows of points lie from its middle, in pixels: the outer two, clear, a
	// pixel past the inner two.
	std::array<double, 4> Faded(double width) const
	{
		const double inner = std::max(0.0, (width * m_pixels / 2.0) - 0.5);
		return {-inner - 1.0, -inner, inner, inner + 1.0};
	}


	// Enough for a round that shows no corners: a side of about three pixels.
	int Sides(double radius) const
	{
		constexpr double kSide = 3.0;
		constexpr int kLeast = 16;
		constexpr int kMost = 256;
		const double sides = 2.0 * std::numbers::pi * radius * m_pixels / kSide;
		return static_cast<int>(std::clamp<double>(sides, kLeast, kMost));
	}


	static glm::dvec2 Way(int side, int sides)
	{
		const double turn = 2.0 * std::numbers::pi * side / sides;
		return {std::cos(turn), std::sin(turn)};
	}


	int Count() const
	{
		return static_cast<int>(m_mesh.vertices.size());
	}


	void Add(const glm::dvec2 &at, Rml::Colourb colour, bool solid)
	{
		m_mesh.vertices.push_back(
		    {{static_cast<float>(at.x), static_cast<float>(at.y)},
		     solid ? colour.ToPremultiplied() : Rml::ColourbPremultiplied{0, 0, 0, 0},
		     {0.0f, 0.0f}});
	}


	void Quad(int a, int b, int c, int d)
	{
		m_mesh.indices.insert(m_mesh.indices.end(), {a, b, c, a, c, d});
	}


	double m_pixels{1.0};
	Rml::Mesh m_mesh;
};


// <starlines>: the panel's mesh, drawn from its left top corner under what the document has over it.
class StarLines final : public Rml::Element
{
  public:
	RMLUI_RTTI_DeclareWithParent(StarLines, Rml::Element)

	    explicit StarLines(const Rml::String &tag)
	    : Rml::Element{tag}
	{
	}


	void Show(const Rml::Mesh &mesh, std::uint64_t revision)
	{
		if (m_revision == revision)
			return;
		m_revision = revision;
		m_geometry = GetRenderManager()->MakeGeometry(Rml::Mesh{mesh});
	}

  protected:
	void OnRender() override
	{
		if (m_geometry)
			m_geometry.Render(GetAbsoluteOffset(Rml::BoxArea::Content));
	}

  private:
	Rml::Geometry m_geometry;
	std::uint64_t m_revision{0};
};

RMLUI_RTTI_Define(StarLines)


    double Number(const Rml::VariantList &arguments, std::size_t at)
{
	return at < arguments.size() ? arguments[at].Get<double>() : 0.0;
}
} // namespace


void GalaxyPanel::RegisterElement()
{
	// RmlUi keeps the pointer for as long as it runs.
	static Rml::ElementInstancerGeneric<StarLines> instancer;
	Rml::Factory::RegisterElementInstancer("starlines", &instancer);
}


void GalaxyPanel::Bind(Jettison::Ui::DataModel &data)
{
	m_pData = &data;
	data.Bind("galaxy", &m_screen);
	data.BindEvent(
	    "choosePlace",
	    [this](const Rml::VariantList &arguments)
	    {
		    if (!arguments.empty() && m_dragLength <= kShake)
			    Choose(arguments.front().Get<Rml::String>());
	    });
	data.BindEvent("wholeGalaxy", [this](const Rml::VariantList &) { Choose({}); });

	// About the frame's middle, by a button.
	data.BindEvent(
	    "zoomGalaxy", [this](const Rml::VariantList &arguments)
	    { Zoom(std::pow(kButtonZoom, Number(arguments, 0)), m_size / 2.0); });

	// The wheel's notches, down positive, and the pointer.
	data.BindEvent(
	    "wheelGalaxy",
	    [this](const Rml::VariantList &arguments)
	    {
		    Zoom(
		        std::pow(kWheelZoom, -Number(arguments, 0)),
		        (glm::dvec2{Number(arguments, 1), Number(arguments, 2)} - m_corner) / m_pixels);
	    });
	data.BindEvent(
	    "dragGalaxy",
	    [this](const Rml::VariantList &arguments)
	    {
		    const glm::dvec2 pointer{Number(arguments, 0), Number(arguments, 1)};
		    if (m_dragged)
		    {
			    // The map stays under the pointer, with no settling behind it.
			    m_dragLength += glm::distance(pointer, *m_dragged);
			    m_view.middle -= (pointer - *m_dragged) / (m_pixels * m_view.scale);
			    m_sought = m_view;
			    m_stale = true;
			    m_seek = Seek::Nothing;
		    }
		    m_dragged = pointer;
	    });
	data.BindEvent(
	    "dropGalaxy",
	    [this](const Rml::VariantList &)
	    {
		    m_dragged.reset();
		    m_dragLength = 0.0;
	    });
}


void GalaxyPanel::Choose(const std::string &id)
{
	m_stale = true;
	m_seek = id.empty() ? Seek::Whole : Seek::Chosen;
	m_screen.venueId.clear();
	m_screen.systemId.clear();
	if (const MapSystem *pSystem = SystemOf(m_map, id))
	{
		m_screen.systemId = pSystem->systemId;
		m_screen.venueId = id;
		return;
	}
	for (const MapSystem &system : m_map.systems)
		if (system.systemId == id ||
		    std::ranges::find(system.planets, id, &MapPlanet::planetId) != system.planets.end())
			m_screen.systemId = system.systemId;
}


void GalaxyPanel::Zoom(double factor, const glm::dvec2 &about)
{
	if (m_wholeScale <= 0.0 || !std::isfinite(factor))
		return;
	const double scale =
	    std::clamp(m_sought.scale * factor, m_wholeScale * kLeastZoom, m_wholeScale * kMostZoom);

	// The place under the pointer now is there still when the view has settled.
	const glm::dvec2 offset = about - (m_size / 2.0);
	const glm::dvec2 place = m_view.middle + (offset / m_view.scale);
	m_sought = {place - (offset / scale), scale};
	m_seek = Seek::Nothing;
}


void GalaxyPanel::SeekWhole()
{
	std::vector<glm::dvec2> places;
	for (const MapSystem &system : m_map.systems)
	{
		const double reach = system.planets.empty() ? 0.0 : m_map.reach;
		places.push_back(system.at - reach);
		places.push_back(system.at + reach);
	}
	m_sought = ViewOf(places, m_size, kWholeMargin);
	m_wholeScale = m_sought.scale;
}


void GalaxyPanel::SeekChosen()
{
	// A journey is seen from end to end, and a system by itself.
	const std::vector<glm::dvec2> way =
	    m_screen.journey.empty() ? std::vector<glm::dvec2>{}
	                             : WayOver(m_map, m_screen.journey.front().gates, m_screen.venueId);
	const auto chosen = std::ranges::find(m_map.systems, m_screen.systemId, &MapSystem::systemId);
	if (chosen == m_map.systems.end())
		return;
	const double close = kSystemShare * std::min(m_size.x, m_size.y) / m_map.reach;
	m_sought = {chosen->at, close};
	if (way.size() < 2)
		return;
	m_sought = ViewOf(way, m_size, kWayMargin);
	m_sought.scale = std::min(m_sought.scale, close);
}


glm::dvec2 GalaxyPanel::InFrame(const glm::dvec2 &place) const
{
	return ((place - m_view.middle) * m_view.scale) + (m_size / 2.0);
}


bool GalaxyPanel::StationsApart() const
{
	return m_map.reach * m_view.scale >= kStationsFrom;
}


glm::dvec2 GalaxyPanel::Seat(const MapPlanet &planet, const MapStation &station) const
{
	return InFrame(StationsApart() ? station.at : planet.at);
}


std::vector<glm::dvec2> GalaxyPanel::WayInFrame() const
{
	if (m_screen.journey.empty())
		return {};
	const RouteRow &route = m_screen.journey.front();
	std::vector<glm::dvec2> way = WayOver(m_map, route.gates, route.venueId);
	for (glm::dvec2 &place : way)
	{
		glm::dvec2 seat = InFrame(place);
		for (const MapSystem &system : m_map.systems)
			for (const MapPlanet &planet : system.planets)
				for (const MapStation &station : planet.stations)
					if (station.at == place)
						seat = Seat(planet, station);
		place = seat;
	}
	return way;
}


void GalaxyPanel::Present(
    Rml::ElementDocument &document, GalaxyMap map, const Screen &screen, std::string_view language,
    const std::function<std::string(const std::string &)> &named)
{
	const auto now = std::chrono::steady_clock::now();
	const double seconds =
	    m_movedAt ? std::min(std::chrono::duration<double>(now - *m_movedAt).count(), kLongestFrame)
	              : 0.0;
	m_movedAt = now;
	Rml::Element *pMap = document.GetElementById("galaxy-map");
	auto *pLines = rmlui_dynamic_cast<StarLines *>(document.GetElementById("galaxy-lines"));
	if (pMap == nullptr || pLines == nullptr)
		return;
	const Rml::Vector2f size = pMap->GetBox().GetSize();
	if (size.x < 1.0f || size.y < 1.0f)
		return;
	const Rml::Vector2f corner = pMap->GetAbsoluteOffset(Rml::BoxArea::Content);
	const double pixels = Rml::ElementUtilities::GetDensityIndependentPixelRatio(pMap);
	const glm::dvec2 frame = glm::dvec2{size.x, size.y} / pixels;
	const GalaxyScreen before = m_screen;
	const MapView viewed = m_view;
	const bool moved = m_map != map || frame != m_size || pixels != m_pixels;

	// The frame's size and the galaxy's own systems set the whole view; the ship's place does not.
	const bool first = m_wholeScale <= 0.0;
	if (frame != m_size && m_seek == Seek::Nothing && m_screen.systemId.empty())
		m_seek = Seek::Whole;
	m_map = std::move(map);
	m_size = frame;
	m_corner = {corner.x, corner.y};
	m_pixels = pixels;

	m_screen.large = document.GetContext()->GetDimensions().y >= kLargeHeight * pixels;
	ShowChosen(screen);
	const MapView sought = m_sought;
	SeekWhole();
	if (m_seek == Seek::Nothing)
		m_sought = sought;
	else if (m_seek == Seek::Chosen)
		SeekChosen();
	m_seek = Seek::Nothing;
	if (first)
		m_view = m_sought;
	m_view = Between(m_view, m_sought, 1.0 - std::exp(-seconds / kSettleSeconds));
	if (std::abs((m_view.scale / m_sought.scale) - 1.0) < kArrivedShare &&
	    glm::distance(m_view.middle, m_sought.middle) * m_sought.scale < 0.5)
		m_view = m_sought;

	Rml::Element *pType = document.GetElementById("galaxy-type-system");
	const std::string measured =
	    std::format("{} {}", language, pType != nullptr ? pType->GetLineHeight() : 0.0f);
	const bool renamed = m_measured != measured;
	if (renamed)
	{
		m_nameSizes.clear();
		m_measured = measured;
	}
	const bool stale = std::exchange(m_stale, false) || m_screen != before;
	if (moved || first || renamed || stale || m_view != viewed)
	{
		ShowPlaces(document, named);
		m_mesh = Draw(pixels);
		++m_revision;
	}
	pLines->Show(m_mesh, m_revision);
	if (stale || m_screen != before)
		m_pData->Changed("galaxy");
}


void GalaxyPanel::ShowChosen(const Screen &screen)
{
	m_screen.originId = screen.ships.empty() ? std::string{} : screen.ships.front().dockedAt;
	m_screen.groups.clear();
	m_screen.journey.clear();
	m_screen.days = 0.0;
	m_screen.gated = false;
	m_screen.here = false;
	m_screen.lightYears = 0.0;
	const auto system = std::ranges::find(m_map.systems, m_screen.systemId, &MapSystem::systemId);
	if (system == m_map.systems.end())
	{
		m_screen.systemId.clear();
		m_screen.venueId.clear();
		return;
	}
	m_screen.gated = system->gated;
	if (const MapSystem *pHere = SystemOf(m_map, m_screen.originId))
	{
		m_screen.here = pHere == &*system;
		m_screen.lightYears = glm::distance(pHere->at, system->at);
	}
	for (const RouteGroup &group : screen.routes)
	{
		if (group.system != m_screen.systemId)
			continue;
		m_screen.groups.push_back(group);
		for (const RouteRow &route : group.venues)
			if (route.venueId == m_screen.venueId)
				m_screen.journey.push_back(route);
	}
	if (!m_screen.journey.empty())
		m_screen.days = m_screen.journey.front().hours / 24.0;
}


void GalaxyPanel::ShowPlaces(
    Rml::ElementDocument &document, const std::function<std::string(const std::string &)> &named)
{
	struct Mark
	{
		std::string_view id;
		std::string_view kind;
		int order{0};
		MapLabel label;
		bool chosen{false};
		bool faint{false};
	};
	std::vector<Mark> marks;
	const auto mark = [&](std::string_view id, std::string_view kind, int order, const glm::dvec2 &at,
	                      const glm::dvec2 &outward, double radius, bool chosen, bool faint)
	{
		// Its name's size, by an element of the document that has its type.
		const auto [known, first] = m_nameSizes.try_emplace(std::string{id});
		if (first)
			if (Rml::Element *pType = document.GetElementById(std::format("galaxy-type-{}", kind)))
				known->second =
				    glm::dvec2{
				        Rml::ElementUtilities::GetStringWidth(pType, named(std::string{id})),
				        pType->GetLineHeight()} /
				    m_pixels;

		// A system's name may go clear of its planets, so that it always has one.
		const double beyond = kind == kSystem ? m_map.reach * m_view.scale : 0.0;
		marks.push_back({id, kind, order, {at, radius, known->second, outward, beyond}, chosen, faint});
	};
	for (const MapSystem &system : m_map.systems)
	{
		const bool chosen = system.systemId == m_screen.systemId && m_screen.venueId.empty();
		mark(
		    system.systemId, kSystem, 1, InFrame(system.at), {}, chosen ? kChosenRadius : kStarRadius,
		    chosen, !system.gated);
		for (const MapPlanet &planet : system.planets)
		{
			// A planet with a ring about it, its station's, has its name clear of that.
			bool ringed = false;
			for (const MapStation &station : planet.stations)
			{
				const bool picked = station.venueId == m_screen.venueId;
				const bool ring = picked || station.at == m_map.ship;
				ringed = ringed || (ring && !StationsApart());
				if (StationsApart() || picked)
					mark(
					    station.venueId, kStation, picked ? 0 : 3, Seat(planet, station),
					    station.at - planet.at, ring ? kShipRadius : kStationRadius, picked, false);
			}
			if (!planet.planetId.empty())
				mark(
				    planet.planetId, kPlanet, 2, InFrame(planet.at), planet.at - system.at,
				    ringed ? kShipRadius : kPlanetRadius, false, planet.stations.empty());
		}
	}
	std::ranges::stable_sort(marks, {}, &Mark::order);
	std::vector<MapLabel> labels;
	labels.reserve(marks.size());
	for (const Mark &each : marks)
		labels.push_back(each.label);
	const std::vector<std::optional<glm::dvec2>> corners = PlaceLabels(labels);
	m_screen.places.clear();
	for (std::size_t each = 0; each < marks.size(); ++each)
	{
		const Mark &at = marks[each];
		m_screen.places.push_back(
		    {std::string{at.id}, std::string{at.kind}, at.label.mark.x, at.label.mark.y,
		     corners[each].has_value(), corners[each].value_or(glm::dvec2{0.0}).x,
		     corners[each].value_or(glm::dvec2{0.0}).y, at.chosen, at.faint});
	}
}


Rml::Mesh GalaxyPanel::Draw(double pixels) const
{
	Drawing drawing{pixels};
	for (const MapSystem &system : m_map.systems)
		for (const MapPlanet &planet : system.planets)
			if (!planet.planetId.empty())
				drawing.Ring(
				    InFrame(system.at), glm::distance(system.at, planet.at) * m_view.scale, kOrbitWidth,
				    kOrbitColour);
	for (const MapLane &lane : m_map.lanes)
		if (lane.within)
			drawing.Stroke(InFrame(lane.from), InFrame(lane.to), kWithinWidth, kWithinColour);
	for (const MapLane &lane : m_map.lanes)
		if (!lane.within)
			drawing.Stroke(
			    InFrame(lane.from), InFrame(lane.to), kLaneWidth,
			    lane.opened ? kOpenedColour : kLaneColour);

	// The journey chosen: dashed where the ship cannot make it, and a warning's colour where its air
	// would not last.
	const std::vector<glm::dvec2> way = WayInFrame();
	for (std::size_t at = 1; at < way.size(); ++at)
		if (const RouteRow &route = m_screen.journey.front(); route.refusal.empty())
			drawing.Stroke(
			    way[at - 1], way[at], kWayWidth, route.airShort ? kWarningColour : kWayColour);
		else
			drawing.Dashes(way[at - 1], way[at], kWayWidth, kWarningColour);
	std::optional<glm::dvec2> ship;
	if (m_map.ship)
		ship = InFrame(*m_map.ship);
	for (const MapSystem &system : m_map.systems)
	{
		const glm::dvec2 star = InFrame(system.at);
		if (system.gated)
			drawing.Disc(star, kStarRadius, kStarColour);
		else
		{
			drawing.Disc(star, kStarRadius, kGroundColour);
			drawing.Ring(star, kStarRadius - 1.0, kLaneWidth, kLaneColour);
		}
		if (system.systemId == m_screen.systemId && m_screen.venueId.empty())
			drawing.Ring(star, kChosenRadius, kLaneWidth, kWayColour);
		for (const MapPlanet &planet : system.planets)
		{
			if (!planet.planetId.empty())
				drawing.Disc(InFrame(planet.at), kPlanetRadius, kPlanetColour);
			if (!planet.planetId.empty() && planet.stations.empty())
				drawing.Disc(InFrame(planet.at), kPlanetRadius - kLaneWidth, kGroundColour);
			for (const MapStation &station : planet.stations)
			{
				const bool chosen = station.venueId == m_screen.venueId;
				const glm::dvec2 seat = Seat(planet, station);
				if (station.at == m_map.ship)
					ship = seat;
				if (StationsApart() || chosen)
					drawing.Disc(
					    seat, chosen ? kPlanetRadius : kStationRadius,
					    chosen ? kWayColour : kStarColour);
				if (chosen)
					drawing.Ring(seat, kShipRadius, kLaneWidth, kWayColour);
			}
		}
	}
	if (ship)
	{
		drawing.Disc(*ship, kPlanetRadius, kShipColour);
		drawing.Ring(*ship, kShipRadius, kShipWidth, kShipColour);
	}
	return drawing.Take();
}
} // namespace Manifest::Client
