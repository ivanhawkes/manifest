#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include <RmlUi/Core/Mesh.h>
#include <entt/entt.hpp>

#include <jettison/scene/Components.h>
#include <jettison/ui/UiSystem.h>

#include <manifest/client/CabinPages.h>
#include <manifest/client/Charts.h>

namespace Jettison::Ui
{
class DataModel;
} // namespace Jettison::Ui

namespace Manifest::Client
{
struct HelmReadout;

// What the cabin's screens read of the ship flown: what its instruments do; whether it flies near its
// station (NearStation), the scope and the map, each asked for with what it was last, the last two only
// while a screen shows them; and what an ID is called in the player's language.
struct CabinSources
{
	const HelmReadout &helm;
	std::function<bool(bool)> nearStation;
	std::function<Scope(const Scope &)> scope;
	std::function<MapReadings(const MapReadings &)> map;
	std::function<std::string(const std::string &)> named;
};

// The screens in the cabin of the ship flown (docs/client.md, "The cabin's screens"): made when a ship
// that has them is flown and taken away when it goes or another is. Each shows a page's document with
// what is about every page over it, and turns to another as the player asks or, left on automatic, by
// itself. Every screen it does not light, the other ships' too, is off.
class CabinScreens
{
  public:
	// Once a frame, with the model drawn of the ship flown, null for none or one with no screens. The
	// same UI each time.
	void Update(
	    Jettison::Ui::UiSystem &ui, entt::registry &scene, entt::entity model,
	    const CabinSources &sources);

	// Once a frame, the seconds since the last: a screen that has turned to a page flickers as it comes
	// up, and warnings more than the screens take turns.
	void Animate(entt::registry &scene, double seconds);

	// A page's button down on the screen (Pressed), which turns at the next Update; and the page whose
	// button flips it to its next (NextButton).
	void Press(CabinPlace place, CabinPage page);

	CabinPage Next(CabinPlace place) const
	{
		return NextButton(m_chosen.at(static_cast<std::size_t>(place)), Page(place));
	}

	// The pages the player has turned the screens to, which outlast the ship.
	const CabinChoice &Chosen() const
	{
		return m_chosen;
	}

	void Choose(const CabinChoice &chosen)
	{
		m_chosen = chosen;
	}

	// The page a screen shows, while there is one; and of them all, from the left.
	CabinPage Page(CabinPlace place) const
	{
		return Of(place).page;
	}

	std::array<CabinPage, kCabinPlaces.size()> Pages() const
	{
		return {Page(CabinPlace::Left), Page(CabinPlace::Centre), Page(CabinPlace::Right)};
	}

	// The place's screen, none while no ship has them. A video call is to take the centre one: a film
	// shown on it plays under its documents (Jettison's docs/video.md), which are hidden meanwhile.
	Jettison::Scene::ScreenHandle Screen(CabinPlace place) const
	{
		return Of(place).screen;
	}

	// The scope as it was last read.
	const Scope &ScopeShown() const
	{
		return m_scope;
	}

  private:
	struct Lit
	{
		Jettison::Scene::ScreenHandle screen;
		Jettison::Ui::DataModel *pData{nullptr};
		CabinPage page{CabinPage::Flight};

		// Each page's document, once the screen has shown it.
		std::array<std::optional<Jettison::Ui::DocumentHandle>, kCabinPages.size()> documents;
		EdgeReadings edge;

		// Whether the page is one it did not show in the frame before, and the seconds since it came
		// up, none once it is steady.
		bool turned{false};
		std::optional<double> flickering;
	};

	// The lines of a drawn page, by a count that a document read again has not drawn.
	struct Lines
	{
		Rml::Mesh mesh;
		std::uint64_t revision{0};
	};

	const Lit &Of(CabinPlace place) const
	{
		return m_screens.at(static_cast<std::size_t>(place));
	}

	Lit &Of(CabinPlace place)
	{
		return m_screens.at(static_cast<std::size_t>(place));
	}

	// The place's screen lit, with its data model, "cabin", and what is about every page on it.
	void Light(Jettison::Ui::UiSystem &ui, CabinPlace place);

	void Turn(Jettison::Ui::UiSystem &ui, Lit &screen, CabinPage page);

	bool Shows(CabinPage page) const;

	// What a page reads, under its name in the screens' models, as it now is: whether it changed. Each
	// screen that shows the page is drawn again if it did, or if it has just turned to it.
	template <typename T> bool Read(CabinPage page, const char *pName, T &shown, T now);

	// The page's lines given to its documents, drawn anew as they change.
	void DrawLines(CabinPage page, const char *pName, const Lines &lines);

	entt::entity m_model{entt::null};
	CabinChoice m_chosen;
	std::array<Lit, kCabinPlaces.size()> m_screens;
	std::string m_stage;
	bool m_near{false};

	// How long they have been lit, by which the warnings take their turns.
	double m_seconds{0.0};

	// What the pages read, the same on each screen that shows one.
	FlightReadings m_flight;
	DockingReadings m_docking;
	ThrustReadings m_thrust;
	StoresReadings m_stores;
	Scope m_scope;
	MapReadings m_map;
	std::string m_station;
	std::string m_place;
	std::string m_system;
	Lines m_scopeLines;
	Lines m_mapLines;
};
} // namespace Manifest::Client
