#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include <RmlUi/Core/Mesh.h>
#include <entt/entt.hpp>

#include <jettison/scene/Components.h>

#include <manifest/client/CentreScreen.h>
#include <manifest/client/LeftScreen.h>
#include <manifest/client/RightScreen.h>

namespace Jettison::Ui
{
class DataModel;
class UiSystem;
} // namespace Jettison::Ui

namespace Manifest::Client
{
struct HelmReadout;

// The screens in the cabin of the ship flown (docs/client.md, "The cabin's screens"): a document each,
// made when a ship that has them is flown and taken away when it goes or another is. Every screen it
// does not light, the other ships' too, is off.
class CabinScreens
{
  public:
	// Once a frame, with the model drawn of the ship flown, null for none or one with no screens, what
	// its instruments read, and what an ID is called in the player's language. The same UI each time.
	void Update(
	    Jettison::Ui::UiSystem &ui, entt::registry &scene, entt::entity model,
	    const HelmReadout &readout, CentreReadings centre,
	    const std::function<std::string(const std::string &)> &named);

	// Each screen, none while no ship has them. A video call is to take the centre one: a film shown on
	// it plays under its document (Jettison's docs/video.md), which is hidden meanwhile.
	Jettison::Scene::ScreenHandle Left() const
	{
		return m_left.screen;
	}

	Jettison::Scene::ScreenHandle Centre() const
	{
		return m_centre.screen;
	}

	Jettison::Scene::ScreenHandle Right() const
	{
		return m_right.screen;
	}

	// What the centre one shows, which its next readings follow.
	const CentreReadings &CentreShown() const
	{
		return m_centreReadings;
	}

  private:
	struct Lit
	{
		Jettison::Scene::ScreenHandle screen;
		Jettison::Ui::DataModel *pData{nullptr};
	};

	// The document's screen lit, with its data model, "cabin".
	static Lit Light(Jettison::Ui::UiSystem &ui);

	entt::entity m_model{entt::null};
	Lit m_left;
	Lit m_centre;
	Lit m_right;
	LeftReadings m_leftReadings;
	CentreReadings m_centreReadings;
	RightReadings m_rightReadings;

	// The names the centre and the right screens read.
	std::string m_place;
	std::string m_system;
	std::string m_station;

	// The centre's lines, by a count that a document read again has not drawn.
	Rml::Mesh m_lines;
	std::uint64_t m_revision{0};
};
} // namespace Manifest::Client
