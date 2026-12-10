#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include <entt/entt.hpp>

#include <jettison/app/Game.h>
#include <jettison/scene/CameraRigs.h>
#include <jettison/scene/Components.h>
#include <jettison/sim/Snapshot.h>

#include <manifest/client/ClientModel.h>
#include <manifest/client/Prediction.h>
#include <manifest/travel/Travel.h>

namespace Manifest::Client
{
// The helm's view in the shell's scene (docs/client.md, "The helm"): while the player holds a ship's
// helm, proxies of the ship, the station it flies by (its decks and piers as boxes) and the ships near
// it, and the engine's pilot camera (Scene::PilotCameraComponent, a chase and a cockpit rig) on the
// ship's proxy; taken away again when the helm is left. The proxies are built entities that show the
// simulation's own (Scene::SimProxyComponent), so the scene file is the one that was loaded.
class HelmView
{
  public:
	// Once a frame, after the model has refreshed and the shell shows the world the model's helm is in:
	// builds the view when the player has taken a helm, keeps the ships near it, and takes it away when
	// they leave.
	void Update(Jettison::App::Shell &shell, const ClientModel &model);

	// The cockpit seen from instead of the chase, and the other way about.
	void ToggleView();

	// The scene it built is gone (the shell is loading or reloading one): nothing is left of it to
	// take away.
	void Forget();

	// The seat the camera is in now.
	Jettison::Scene::PilotView View() const
	{
		return m_view;
	}

  private:
	void Build(
	    Jettison::App::Shell &shell, entt::registry &scene, const Manifest::Travel::Fleet &fleet,
	    entt::entity ship, entt::entity station);

	void Clear(entt::registry &scene, entt::entity camera);

	// A ship in sight of the one flown, by its ID and the dock hull it is drawn as: an entity of the
	// world shown, or one the server streams, with where it is.
	struct Nearby
	{
		std::string id;
		std::string hull;
		entt::entity sim{entt::null};
		std::optional<Jettison::Sim::Transform> at;
	};

	// Boxes for the ships within sight of the one flown, made and taken away as they come and go: the
	// world's own, or over a connection the prediction's (Prediction::Near), not in its world.
	void TrackNearby(
	    entt::registry &scene, const entt::registry &world, const Manifest::Travel::Fleet &fleet,
	    const Prediction *pPrediction);

	void PlaceCamera(entt::registry &scene, entt::entity camera);

	entt::entity m_ship{entt::null};
	entt::entity m_station{entt::null};

	// The scene's entities it made: the flown ship's proxy and the station's, and everything else but
	// the nearby ships', which are kept by the ship they show.
	entt::entity m_shipProxy{entt::null};
	entt::entity m_stationProxy{entt::null};
	std::vector<entt::entity> m_parts;
	std::map<std::string, entt::entity> m_nearby;

	// The flown ship's length, which the camera's distances are in shares of.
	double m_length{0.0};
	Jettison::Scene::PilotView m_view{Jettison::Scene::PilotView::Chase};
	bool m_built{false};
};
} // namespace Manifest::Client
