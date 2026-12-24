#include "CabinScreens.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <format>
#include <iterator>
#include <span>
#include <string_view>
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

// What is about every page: the pages' names over their buttons, and the warning. A page keeps to the
// rest, over them (cabin.rcss).
constexpr std::string_view kEdgeDocument = "ui/manifest/cabin-edge.rml";
constexpr double kPageHeight = 380.0;

// A page coming up, as an old display's does: its brightness, straight between these seconds of it.
struct Glimmer
{
	double seconds;
	double brightness;
};
constexpr std::array kFlicker{Glimmer{0.0, 0.05},  Glimmer{0.04, 0.05}, Glimmer{0.06, 0.8},
                              Glimmer{0.09, 0.25}, Glimmer{0.13, 1.25}, Glimmer{0.22, 1.0}};

// How long each warning over the screens' number is up on the last of them, in its turn.
constexpr double kWarningSeconds = 2.5;

// The element a drawn page's lines are in.
constexpr const char *kLinesElement = "lines";

// The scope's middle; and where the map lies, between its page's two lines of words, and the margin in
// it.
const glm::dvec2 kMiddle{kWidth / 2.0, kPageHeight / 2.0};
constexpr double kMapTop = 54.0;
constexpr double kMapHeight = 276.0;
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


std::string DocumentOf(CabinPage page)
{
	return std::format("ui/manifest/cabin-{}.rml", NameOf(page));
}


// The page's lines in each document of it that is loaded, whichever screen it is on: a screen's
// documents are in an RmlUi context of its own, which the UI does not name.
std::vector<StarLines *> FindLines(CabinPage page)
{
	std::vector<StarLines *> found;
	const std::string source = DocumentOf(page);
	for (int each = 0; each < Rml::GetNumContexts(); ++each)
	{
		Rml::Context *pContext = Rml::GetContext(each);
		for (int at = 0; at < pContext->GetNumDocuments(); ++at)
			if (Rml::ElementDocument *pDocument = pContext->GetDocument(at);
			    pDocument->GetSourceURL() == source)
				if (auto *pLines =
				        rmlui_dynamic_cast<StarLines *>(pDocument->GetElementById(kLinesElement)))
					found.push_back(pLines);
	}
	return found;
}
} // namespace


void CabinScreens::Light(Jettison::Ui::UiSystem &ui, CabinPlace place)
{
	Lit &screen = Of(place);
	screen.screen = ui.CreateScreen(kWidth, kHeight);
	screen.pData = &ui.CreateDataModel("cabin", screen.screen);
	screen.pData->Bind("edge", &screen.edge);
	screen.pData->Bind("flight", &m_flight);
	screen.pData->Bind("docking", &m_docking);
	screen.pData->Bind("thrust", &m_thrust);
	screen.pData->Bind("stores", &m_stores);
	screen.pData->Bind("scope", &m_scope);
	screen.pData->Bind("map", &m_map);
	screen.pData->Bind("station", &m_station);
	screen.pData->Bind("place", &m_place);
	screen.pData->Bind("system", &m_system);
	ui.Show(ui.LoadDocument(kEdgeDocument, screen.screen));
}


void CabinScreens::Turn(Jettison::Ui::UiSystem &ui, Lit &screen, CabinPage page)
{
	const auto document = [&screen](CabinPage each) -> auto &
	{ return screen.documents.at(static_cast<std::size_t>(each)); };
	screen.turned = screen.page != page || !document(page);
	if (!screen.turned)
		return;
	if (document(screen.page))
	{
		ui.Hide(*document(screen.page));
		screen.flickering = 0.0;
	}
	if (!document(page))
		document(page) = ui.LoadDocument(DocumentOf(page), screen.screen);
	ui.Show(*document(page));
	screen.page = page;
}


void CabinScreens::Animate(entt::registry &scene, double seconds)
{
	auto *pShown = scene.valid(m_model) ? scene.try_get<Scene::ScreensComponent>(m_model) : nullptr;
	if (pShown == nullptr)
		return;
	m_seconds += seconds;
	for (std::size_t place = 0; place < m_screens.size(); ++place)
	{
		std::optional<double> &at = m_screens[place].flickering;
		if (!at)
			continue;
		double brightness = kFlicker.back().brightness;
		for (std::size_t next = 1; next < kFlicker.size(); ++next)
			if (const Glimmer &from = kFlicker[next - 1], &to = kFlicker[next];
			    *at >= from.seconds && *at < to.seconds)
				brightness = std::lerp(
				    from.brightness, to.brightness, (*at - from.seconds) / (to.seconds - from.seconds));
		pShown->places.at(place).brightness = static_cast<float>(brightness);
		if (*at < kFlicker.back().seconds)
			*at += seconds;
		else
			at.reset();
	}
}


void CabinScreens::Press(CabinPlace place, CabinPage page)
{
	auto &chosen = m_chosen.at(static_cast<std::size_t>(place));
	chosen = Pressed(chosen, page);
}


bool CabinScreens::Shows(CabinPage page) const
{
	return std::ranges::any_of(m_screens, [page](const Lit &screen) { return screen.page == page; });
}


template <typename T> bool CabinScreens::Read(CabinPage page, const char *pName, T &shown, T now)
{
	const bool changed = shown != now;
	if (changed)
		shown = std::move(now);
	for (const Lit &screen : m_screens)
		if (screen.page == page && (changed || screen.turned))
			screen.pData->Changed(pName);
	return changed;
}


void CabinScreens::DrawLines(CabinPage page, const char *pName, const Lines &lines)
{
	bool drawn = false;
	for (StarLines *pLines : FindLines(page))
		drawn = pLines->Show(lines.mesh, lines.revision) || drawn;
	if (drawn)
		for (const Lit &screen : m_screens)
			if (screen.page == page)
				screen.pData->Changed(pName);
}


void CabinScreens::Update(
    Jettison::Ui::UiSystem &ui, entt::registry &scene, entt::entity model, const CabinSources &sources)
{
	if (model != m_model)
	{
		for (const Lit &screen : m_screens)
			if (!screen.screen.IsNull())
				ui.DestroyScreen(screen.screen);
		const CabinChoice chosen = m_chosen;
		*this = {};
		m_chosen = chosen;
		m_model = model;
	}
	if (model == entt::null)
		return;
	if (m_screens.front().screen.IsNull())
		for (const CabinPlace place : kPlaces)
			Light(ui, place);

	m_stage = StageOf(sources.helm, m_stage);
	m_near = sources.nearStation(m_near);
	const std::vector<CabinWarning> warnings = ReadWarnings(sources.helm);
	const auto turn = static_cast<std::size_t>(m_seconds / kWarningSeconds);
	for (const CabinPlace place : kPlaces)
	{
		Lit &screen = Of(place);
		const std::optional<CabinPage> chosen = m_chosen.at(static_cast<std::size_t>(place));
		Turn(ui, screen, chosen.value_or(AutomaticPage(place, m_stage, m_near)));
		if (EdgeReadings edge{
		        std::string{NameOf(screen.page)}, !chosen, WarningAt(warnings, place, turn)};
		    edge != screen.edge)
		{
			screen.edge = std::move(edge);
			screen.pData->Changed("edge");
		}
	}

	// Each drawn again only as what it shows changes.
	const HelmReadout &helm = sources.helm;
	if (Shows(CabinPage::Flight))
		(void)Read(CabinPage::Flight, "flight", m_flight, ReadFlight(helm, m_flight));
	if (Shows(CabinPage::Thrust))
		(void)Read(CabinPage::Thrust, "thrust", m_thrust, ReadThrust(helm));
	if (Shows(CabinPage::Docking))
		(void)Read(CabinPage::Docking, "docking", m_docking, ReadDocking(helm, m_stage));
	if (Shows(CabinPage::Stores))
		(void)Read(CabinPage::Stores, "stores", m_stores, ReadStoresPage(helm, m_stage));
	const std::string station = sources.named(helm.reference);
	if (station != m_station)
	{
		m_station = station;
		for (const Lit &screen : m_screens)
			screen.pData->Changed("station");
	}
	if (Shows(CabinPage::Scope))
	{
		if (Read(CabinPage::Scope, "scope", m_scope, sources.scope(m_scope)) ||
		    m_scopeLines.revision == 0)
		{
			Drawing drawing{1.0};
			DrawScope(drawing, m_scope);
			m_scopeLines = {drawing.Take(), m_scopeLines.revision + 1};
		}
		DrawLines(CabinPage::Scope, "scope", m_scopeLines);
	}
	if (Shows(CabinPage::Map))
	{
		MapReadings map = sources.map(m_map);
		(void)Read(CabinPage::Map, "place", m_place, sources.named(map.placeId));
		(void)Read(CabinPage::Map, "system", m_system, sources.named(map.systemId));
		if (Read(CabinPage::Map, "map", m_map, std::move(map)) || m_mapLines.revision == 0)
		{
			Drawing drawing{1.0};
			if (m_map.pMap)
				DrawMap(drawing, *m_map.pMap, m_map.placeId);
			m_mapLines = {drawing.Take(), m_mapLines.revision + 1};
		}
		DrawLines(CabinPage::Map, "map", m_mapLines);
	}

	// A scene made again may give its model the same entity.
	if (!scene.all_of<Scene::ScreensComponent>(model))
	{
		auto &shown = scene.emplace<Scene::ScreensComponent>(model);
		for (const CabinPlace place : kPlaces)
			shown.places.push_back({std::string{NameOf(place)}, Screen(place), 1.0f});
	}
}
} // namespace Manifest::Client
