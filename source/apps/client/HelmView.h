#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <entt/entt.hpp>

#include <jettison/app/Game.h>
#include <jettison/physics/Flight.h>
#include <jettison/scene/CameraRigs.h>
#include <jettison/scene/Components.h>
#include <jettison/scene/Scene.h>
#include <jettison/sim/Snapshot.h>

#include <manifest/client/ClientModel.h>
#include <manifest/client/Prediction.h>
#include <manifest/client/ShipCameras.h>
#include <manifest/client/ShipLook.h>
#include <manifest/travel/Travel.h>

#include "BuggyView.h"
#include "CabinButtons.h"
#include "CabinLamps.h"
#include "CabinThrow.h"
#include "StationView.h"
#include "Thrusters.h"

namespace Jettison::Dock
{
struct VehicleDefinition;
}

namespace Manifest::Client
{
// The lever of a ship's landing gear, down for out.
inline constexpr CabinThrow::Kind kGearLever{
    "models/ships/cabin-lever/cabin-lever.glb",
    "animations/cabin-lever.clip.yaml",
    "lever",
    0.18f,
    {0.02, 0.05, 0.05}};

// The helm's view in the shell's scene (docs/client.md, "The helm"): while the player holds a ship's
// helm, proxies of the ship, the station it flies by with its pads (StationView) and the ships near
// it, each ship drawn by its look (ShipLook) with what its thrusters fire, and the engine's pilot
// camera (Scene::PilotCameraComponent) on the ship's proxy, at the views authored for it (ShipCameras);
// taken away again when the helm is left. The proxies are built entities that show the simulation's own
// (Scene::SimProxyComponent), so the scene file is the one that was loaded.
class HelmView
{
  public:
	// Once a frame, after the model has refreshed and the shell shows the world the model's helm is in:
	// builds the view when the player has taken a helm, keeps the ships near it, and takes it away when
	// they leave.
	void Update(Jettison::App::Shell &shell, const ClientModel &model);

	// Once a frame, its steps done: each ship's plumes, puffs and warm nozzles from what its thrusters
	// fired in the world shown (ShowThrust), the pads' clamps (ShowClamps) and the station's buggies
	// (DriveBuggies), moved on by the seconds since the last frame.
	void Animate(entt::registry &scene, const entt::registry &world, double seconds);

	// How warm the flown ship's main engines show, from 0 to 1 (Client::EngineWarmth).
	double EngineWarmth() const
	{
		return Client::EngineWarmth(m_flown.ports);
	}

	// The ship flown, in the world shown, null while the view is of none.
	entt::entity Flown() const
	{
		return m_ship;
	}

	// The flown ship's model while its cabin has screens, null for none.
	entt::entity CabinModel() const
	{
		return m_flown.look.screens.empty() ? entt::entity{entt::null} : m_flown.model;
	}

	// The buttons in the flown ship's cabin.
	CabinButtons &Buttons()
	{
		return m_buttons;
	}

	// Its lamps and their switch.
	CabinLamps &Lamps()
	{
		return m_lamps;
	}

	// The lever of its landing gear, in a cabin that has one.
	CabinThrow &GearLever()
	{
		return m_gearLever;
	}

	// Where the other ships in sight are in the world shown.
	std::vector<glm::dvec3> NearbyAt(const entt::registry &world) const;

	// The next view in the view button's turn (NextView).
	void TurnView();

	// The view of the name, until another is taken: follow, cockpit, or a fixed view of the ship flown;
	// false for none.
	bool SetView(std::string_view name);

	// The fixed view panned at the rate from now on, in degrees a second either way, 0 holding it;
	// false for the follow and cockpit views, which do not pan.
	bool SetPan(double degrees);

	// The scene it built is gone (the shell is loading or reloading one): nothing is left of it to
	// take away.
	void Forget();

	// Whether the flown ship's model is in and posed, which it must be to be drawn.
	bool ShipPosed(const entt::registry &scene) const;

	// The view the ship is seen by, and the cameras of the ship flown, or last flown.
	const std::string &View() const
	{
		return m_view;
	}

	const ShipCameras &Cameras() const
	{
		return m_cameras;
	}

  private:
	void Build(
	    Jettison::App::Shell &shell, entt::registry &scene, const Manifest::Travel::Fleet &fleet,
	    entt::entity ship, entt::entity station);

	void Clear(Jettison::Scene::Scene &shown, entt::entity camera);

	// What a ship the server streams does, which the world shown has not, placed in the station's axes.
	struct Streamed
	{
		Jettison::Sim::Transform at;
		Jettison::Physics::Thrust thrust;

		// How far out its landing gear is, for a hull with any.
		std::optional<double> gear;
	};

	// A ship in sight of the one flown, by its ID and the dock hull it is drawn as: an entity of the
	// world shown, or one the server streams.
	struct Nearby
	{
		std::string id;
		std::string hull;
		entt::entity sim{entt::null};
		std::optional<Streamed> streamed;
	};

	// A ship as the scene shows it: the entities made for it, its proxy first; its model, and its
	// ports; its look, nothing for a box; its cabin's lamps as they are seen; how clamps fit it, none
	// where its look says nothing of it, and how far over a deck its middle rests; and the simulation's
	// entity it shows, or what the server last streamed of it.
	struct ShownShip
	{
		std::vector<entt::entity> parts;
		entt::entity model{entt::null};
		std::vector<ShownPort> ports;
		ShipLook look;
		std::vector<entt::entity> fittings;
		std::optional<ClampFit> grip;
		double rest{0.0};
		entt::entity sim{entt::null};
		std::optional<Streamed> streamed;
	};

	// The ship of the dock hull drawn by its look, sized to its hull; as a plain box with no ports, and
	// a warning, where its look does not read.
	ShownShip MakeShip(
	    Jettison::App::Shell &shell, std::string_view hull,
	    const Jettison::Dock::VehicleDefinition &size, entt::entity sim);

	// The part of the ship given the rig that poses its model, without which it is not drawn, as the
	// scene's own are as its file loads.
	static void Rigged(
	    Jettison::App::Shell &shell, entt::registry &scene, ShownShip &ship, entt::entity part);

	// The ships within sight of the one flown, made and taken away as they come and go: the world's
	// own, or over a connection the prediction's (Prediction::Near), not in its world.
	void TrackNearby(
	    Jettison::App::Shell &shell, const Manifest::Travel::Fleet &fleet,
	    const Prediction *pPrediction);

	// The ship's landing gear on its model, where the world shown or the server has it.
	static void ShowGear(Jettison::App::Shell &shell, const ShownShip &ship);

	// The station's pads as the flown ship finds them, and its landing light, and what its clamps and
	// its buggies have to do at each, which Animate moves them by.
	void ShowStation(
	    Jettison::Scene::Scene &shown, const entt::registry &world, const ClientModel &model);

	void PlaceCamera(entt::registry &scene, entt::entity camera);

	entt::entity m_ship{entt::null};
	entt::entity m_station{entt::null};

	// The scene's entities it made: the flown ship's and its landing light, the station's, and the
	// nearby ships', by their IDs.
	ShownShip m_flown;
	CabinButtons m_buttons;
	CabinLamps m_lamps;
	CabinThrow m_gearLever;
	entt::entity m_landingLight{entt::null};
	entt::entity m_stationProxy{entt::null};
	ShownStation m_shownStation;

	// How the hulls on its pads are held, pad by pad, none on a pad with no ship in sight docked on it;
	// empty till a server has said how its berths are.
	std::vector<std::optional<ClampFit>> m_holds;

	// What the buggies have to do at its pads, pad by pad; and by a company's ship's ID, the totes
	// aboard it as last seen, and since they changed, the buggies' work there and the seconds left of
	// it.
	struct Cargo
	{
		std::uint64_t aboard{0};
		PadWork work{PadWork::Call};
		double left{0.0};
	};
	ShownBuggies m_buggies;
	std::vector<PadWork> m_work;
	std::map<std::string, Cargo> m_cargo;
	std::map<std::string, ShownShip> m_nearby;

	// The flown ship's length, which the camera's distances are in shares of.
	double m_length{0.0};
	ShipCameras m_cameras;
	std::string m_view{kFollowView};
	double m_panDegrees{0.0};

	// The view the camera was last placed at.
	std::string m_placedView;
	bool m_built{false};
};
} // namespace Manifest::Client
