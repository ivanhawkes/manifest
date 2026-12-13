#pragma once

#include <entt/entt.hpp>

#include <jettison/scene/Components.h>

#include <manifest/client/LeftScreen.h>

namespace Jettison::Ui
{
class DataModel;
class UiSystem;
} // namespace Jettison::Ui

namespace Manifest::Client
{
struct HelmReadout;

// The screens in the cabin of the ship flown (docs/client.md, "The left screen"): the left one's
// document, made when a ship that has the screen is flown and taken away when it goes or another
// is. Every screen it does not light, the other ships' too, is off.
class CabinScreens
{
  public:
	// Once a frame, with the model drawn of the ship flown, null for none or one with no left screen,
	// and what its instruments read. The same UI each time.
	void Update(
	    Jettison::Ui::UiSystem &ui, entt::registry &scene, entt::entity model,
	    const HelmReadout &readout);

	// The left screen, none while no ship has it.
	Jettison::Scene::ScreenHandle Left() const
	{
		return m_left;
	}

  private:
	entt::entity m_model{entt::null};
	Jettison::Scene::ScreenHandle m_left;
	Jettison::Ui::DataModel *m_pData{nullptr};
	LeftReadings m_readings;
};
} // namespace Manifest::Client
