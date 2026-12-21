#include "CabinScreens.h"

#include <utility>

#include <jettison/ui/DataModel.h>
#include <jettison/ui/UiSystem.h>

#include <manifest/client/HelmReadout.h>

namespace Manifest::Client
{
namespace
{
namespace Scene = Jettison::Scene;

// The document's size in pixels: its face's shape (scripts/make-ship-models.py, 4:3 for old video formats),
// and more than twice what the face takes up of a 1080p frame from the seat.
constexpr int kLeftWidth = 640;
constexpr int kLeftHeight = 480;
} // namespace


void CabinScreens::Update(
    Jettison::Ui::UiSystem &ui, entt::registry &scene, entt::entity model, const HelmReadout &readout)
{
	if (model != m_model)
	{
		if (!m_left.IsNull())
			ui.DestroyScreen(m_left);
		*this = {};
		m_model = model;
	}
	if (model == entt::null)
		return;
	if (LeftReadings readings = ReadLeftScreen(readout, m_readings); readings != m_readings)
	{
		m_readings = std::move(readings);
		if (m_pData != nullptr)
			m_pData->Changed("left");
	}
	if (m_left.IsNull())
	{
		m_left = ui.CreateScreen(kLeftWidth, kLeftHeight);
		m_pData = &ui.CreateDataModel("cabin", m_left);
		m_pData->Bind("left", &m_readings);
		ui.Show(ui.LoadDocument("ui/manifest/cabin-left.rml", m_left));
	}

	// A scene made again may give its model the same entity.
	if (!scene.all_of<Scene::ScreensComponent>(model))
		scene.emplace<Scene::ScreensComponent>(
		    model, Scene::ScreensComponent{{{"left", m_left, 1.0f}}});
}
} // namespace Manifest::Client
