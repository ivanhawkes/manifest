#include "CabinScreens.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <iterator>
#include <span>
#include <utility>
#include <vector>

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/ElementDocument.h>
#include <glm/geometric.hpp>

#include <jettison/ui/DataModel.h>
#include <jettison/ui/UiSystem.h>

#include <manifest/client/HelmReadout.h>

#include "StarLines.h"

namespace Manifest::Client
{
namespace
{
namespace Scene = Jettison::Scene;

// The documents' size in pixels: their faces' shape (scripts/make-ship-models.py, 4:3 for old video
// formats), and more than twice what a face takes up of a 1080p frame from the seat.
constexpr int kWidth = 640;
constexpr int kHeight = 480;
const glm::dvec2 kMiddle{kWidth / 2.0, kHeight / 2.0};

constexpr const char *kLeftDocument = "ui/manifest/cabin-left.rml";
constexpr const char *kCentreDocument = "ui/manifest/cabin-centre.rml";
constexpr const char *kRightDocument = "ui/manifest/cabin-right.rml";

// Where the map lies on the centre screen, between its two lines of words, and the margin in it.
constexpr double kMapTop = 64.0;
constexpr double kMapHeight = 352.0;
constexpr double kMapMargin = 22.0;

// The colours are the screens' own, as the HUD's are: the berth's and the drift's are the HUD's marks',
// the ship's way the galaxy panel's.
const Rml::Colourb kRingColour{0x3d, 0x50, 0x62};
const Rml::Colourb kDeckColour{0x7f, 0x93, 0xa6};
const Rml::Colourb kBerthColour{0xfa, 0xb3, 0x87};
const Rml::Colourb kDriftColour{0x94, 0xe2, 0xd5};
const Rml::Colourb kShipColour{0xff, 0xff, 0xff};
const Rml::Colourb kOtherColour{0xf9, 0xe2, 0xaf};
const Rml::Colourb kWayColour{0x89, 0xb4, 0xfa};
const Rml::Colourb kStarColour{0xf9, 0xe2, 0xaf};
const Rml::Colourb kPlanetColour{0xb9, 0xc8, 0xd6};

// The lines' widths and the marks' sizes, in the document's pixels, about twice the player's.
constexpr double kThin = 3.0;
constexpr double kLine = 5.0;
constexpr double kThick = 8.0;
constexpr double kMark = 15.0;
constexpr double kDriftMark = 11.0;
constexpr double kOther = 7.0;
constexpr double kStar = 16.0;
constexpr double kPlanet = 9.0;
constexpr double kStation = 6.0;

// The ship itself, its nose up: a dart about its middle.
constexpr std::array<glm::dvec2, 5> kDart{
    glm::dvec2{0.0, -20.0}, {14.0, 16.0}, {0.0, 8.0}, {-14.0, 16.0}, {0.0, -20.0}};

void DrawScope(Drawing &drawing, const Scope &scope)
{
	constexpr double kInner = 0.5;
	const auto at = [](const glm::ivec2 &place) { return kMiddle + glm::dvec2{place}; };
	drawing.Ring(kMiddle, kScopeRadius * kInner, kThin, kRingColour);
	for (const ScopeStroke &stroke : scope.decks)
		drawing.Stroke(at(stroke.from), at(stroke.to), kThin, kDeckColour);
	drawing.Ring(kMiddle, kScopeRadius, kThin, kDeckColour);
	for (const glm::ivec2 &ship : scope.ships)
		drawing.Disc(at(ship), kOther, kOtherColour);
	for (const ScopeStroke &stroke : scope.pad)
		drawing.Stroke(at(stroke.from), at(stroke.to), kLine, kBerthColour);
	if (scope.berth)
	{
		const glm::dvec2 berth = at(*scope.berth);
		const std::array<glm::dvec2, 5> diamond{
		    berth + glm::dvec2{0.0, -kMark}, berth + glm::dvec2{kMark, 0.0},
		    berth + glm::dvec2{0.0, kMark}, berth + glm::dvec2{-kMark, 0.0},
		    berth + glm::dvec2{0.0, -kMark}};
		drawing.Path(diamond, kLine, kBerthColour);
	}
	if (scope.drift)
	{
		drawing.Stroke(kMiddle, at(*scope.drift), kLine, kDriftColour);
		drawing.Ring(at(*scope.drift), kDriftMark, kLine, kDriftColour);
	}
	std::array<glm::dvec2, kDart.size()> dart{};
	std::ranges::transform(
	    kDart, dart.begin(), [](const glm::dvec2 &point) { return kMiddle + point; });
	drawing.Path(dart, kLine, kShipColour);
}


void DrawMap(Drawing &drawing, const GalaxyMap &map, const std::string &placeId)
{
	const glm::dvec2 size{kWidth, kMapHeight};
	const MapAbout about = AboutShip(map, size, kMapMargin);
	const auto in = [&](const glm::dvec2 &place)
	{
		return ((place - about.view.middle) * about.view.scale) + (size / 2.0) +
		       glm::dvec2{0.0, kMapTop};
	};
	const auto system = [&](const MapSystem &shown)
	{
		for (const MapPlanet &planet : shown.planets)
			if (!planet.planetId.empty())
				drawing.Ring(
				    in(shown.at), glm::distance(shown.at, planet.at) * about.view.scale, kThin,
				    kRingColour);
		drawing.Disc(in(shown.at), kStar, kStarColour);
		for (const MapPlanet &planet : shown.planets)
		{
			if (!planet.planetId.empty())
				drawing.Disc(in(planet.at), kPlanet, kPlanetColour);
			for (const MapStation &station : planet.stations)
				drawing.Disc(
				    in(station.at), kStation,
				    station.venueId == placeId ? kBerthColour : kPlanetColour);
		}
	};
	if (about.pSystem != nullptr)
		system(*about.pSystem);
	else
		for (const MapSystem &each : map.systems)
			if (const glm::dvec2 star = in(each.at);
			    star.x > 0.0 && star.x < kWidth && star.y > kMapTop && star.y < kMapTop + kMapHeight)
				drawing.Disc(star, kStar, kStarColour);
	if (!about.ship)
		return;

	// The way behind the ship dim, and ahead of it bright, to where it is bound.
	const std::vector<glm::dvec2> &places = about.course.places;
	if (!places.empty())
	{
		const auto next = std::min(static_cast<std::size_t>(about.course.at) + 1, places.size());
		std::vector<glm::dvec2> way;
		way.reserve(places.size() + 2);
		std::ranges::transform(places, std::back_inserter(way), in);
		way.insert(way.begin() + static_cast<std::ptrdiff_t>(next), 2, in(*about.ship));
		const std::span<const glm::dvec2> all{way};
		drawing.Path(all.first(next + 1), kLine, kRingColour);
		drawing.Path(all.subspan(next + 1), kThick, kWayColour);
		drawing.Ring(way.back(), kMark, kLine, kBerthColour);
	}
	drawing.Disc(in(*about.ship), kPlanet, kDriftColour);
	drawing.Ring(in(*about.ship), kMark + kLine, kLine, kDriftColour);
}


// The centre screen's document's lines, null before it is loaded: a screen's documents are in an RmlUi
// context of its own, which the UI does not name.
StarLines *FindLines()
{
	for (int each = 0; each < Rml::GetNumContexts(); ++each)
	{
		Rml::Context *pContext = Rml::GetContext(each);
		for (int at = 0; at < pContext->GetNumDocuments(); ++at)
			if (Rml::ElementDocument *pDocument = pContext->GetDocument(at);
			    pDocument->GetSourceURL() == kCentreDocument)
				return rmlui_dynamic_cast<StarLines *>(pDocument->GetElementById("centre-lines"));
	}
	return nullptr;
}
} // namespace


CabinScreens::Lit CabinScreens::Light(Jettison::Ui::UiSystem &ui)
{
	Lit lit;
	lit.screen = ui.CreateScreen(kWidth, kHeight);
	lit.pData = &ui.CreateDataModel("cabin", lit.screen);
	return lit;
}


void CabinScreens::Update(
    Jettison::Ui::UiSystem &ui, entt::registry &scene, entt::entity model, const HelmReadout &readout,
    CentreReadings centre, const std::function<std::string(const std::string &)> &named)
{
	if (model != m_model)
	{
		for (const Lit &lit : {m_left, m_centre, m_right})
			if (!lit.screen.IsNull())
				ui.DestroyScreen(lit.screen);
		*this = {};
		m_model = model;
	}
	if (model == entt::null)
		return;
	if (m_left.screen.IsNull())
	{
		m_left = Light(ui);
		m_left.pData->Bind("left", &m_leftReadings);
		ui.Show(ui.LoadDocument(kLeftDocument, m_left.screen));
		m_centre = Light(ui);
		m_centre.pData->Bind("centre", &m_centreReadings);
		m_centre.pData->Bind("place", &m_place);
		m_centre.pData->Bind("system", &m_system);
		ui.Show(ui.LoadDocument(kCentreDocument, m_centre.screen));
		m_right = Light(ui);
		m_right.pData->Bind("right", &m_rightReadings);
		m_right.pData->Bind("station", &m_station);
		ui.Show(ui.LoadDocument(kRightDocument, m_right.screen));
	}

	// Each drawn again only as what it shows changes.
	const auto show = [](const Lit &lit, const char *pName, auto &shown, auto now)
	{
		if (shown == now)
			return false;
		shown = std::move(now);
		lit.pData->Changed(pName);
		return true;
	};
	(void)show(m_left, "left", m_leftReadings, ReadLeftScreen(readout, m_leftReadings));
	(void)show(m_right, "right", m_rightReadings, ReadRightScreen(readout, m_rightReadings));
	(void)show(m_right, "station", m_station, named(readout.reference));
	(void)show(m_centre, "place", m_place, named(centre.placeId));
	(void)show(m_centre, "system", m_system, named(centre.systemId));
	if (show(m_centre, "centre", m_centreReadings, std::move(centre)) || m_revision == 0)
	{
		Drawing drawing{1.0};
		if (m_centreReadings.scoped)
			DrawScope(drawing, m_centreReadings.scope);
		else if (m_centreReadings.pMap)
			DrawMap(drawing, *m_centreReadings.pMap, m_centreReadings.placeId);
		m_lines = drawing.Take();
		++m_revision;
	}
	if (StarLines *pLines = FindLines(); pLines != nullptr && pLines->Show(m_lines, m_revision))
		m_centre.pData->Changed("centre");

	// A scene made again may give its model the same entity.
	if (!scene.all_of<Scene::ScreensComponent>(model))
		scene.emplace<Scene::ScreensComponent>(
		    model, Scene::ScreensComponent{
		               {{"left", m_left.screen, 1.0f},
		                {"centre", m_centre.screen, 1.0f},
		                {"right", m_right.screen, 1.0f}}});
}
} // namespace Manifest::Client
