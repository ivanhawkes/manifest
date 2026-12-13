#include "HelmView.h"

#include <algorithm>
#include <exception>
#include <optional>
#include <string>
#include <string_view>

#include <glm/geometric.hpp>
#include <glm/trigonometric.hpp>
#include <glm/vec3.hpp>

#include <jettison/animation/Components.h>
#include <jettison/animation/Rig.h>
#include <jettison/core/Log.h>
#include <jettison/dock/Docks.h>
#include <jettison/resource/ResourceManager.h>
#include <jettison/scene/CameraRigs.h>
#include <jettison/scene/Scene.h>
#include <jettison/scene/Shape.h>
#include <jettison/sim/Snapshot.h>

#include <manifest/client/ShipLook.h>
#include <manifest/remote/Protocol.h>
#include <manifest/world/State.h>

#include "SceneParts.h"
#include "src/ClientLog.h"

namespace Manifest::Client
{
namespace
{
namespace Dock = Jettison::Dock;
namespace Scene = Jettison::Scene;
namespace Sim = Jettison::Sim;

// How far from the flown ship another is still drawn, in metres: a hull of a few tens of metres is
// more than a speck of a pixel there, and farther ones cost a draw each for nothing.
constexpr double kNearbyMetres = 5000.0;

// How long the camera takes to come to the ship from where the scene has it, and to move between the
// chase and the seat, in seconds.
constexpr double kPilotTransition = 1.0;
constexpr double kViewTransition = 0.6;

// A ship whose look does not read is a box in the ground sample's rover orange.
constexpr glm::vec3 kShipColour{0.8f, 0.45f, 0.15f};

// A built entity that shows a simulation entity, at its place; one of a ship the server streams has
// none, and is placed by the caller.
entt::entity MakeProxy(entt::registry &scene, entt::entity simEntity)
{
	const entt::entity proxy = scene.create();
	scene.emplace<Scene::BuiltComponent>(proxy);
	scene.emplace<Scene::TransformComponent>(proxy);
	if (simEntity != entt::null)
		scene.emplace<Scene::SimProxyComponent>(proxy, simEntity);
	return proxy;
}


glm::vec3 HalfOf(const Dock::VehicleDefinition &hull)
{
	return glm::vec3{hull.beam, hull.height, hull.length} * static_cast<float>(kHalf);
}


void Destroy(Scene::Scene &shown, const std::vector<entt::entity> &parts)
{
	for (const entt::entity part : parts)
		if (shown.Registry().valid(part))
			shown.Destroy(part);
}
} // namespace


void HelmView::Update(Jettison::App::Shell &shell, const ClientModel &model)
{
	entt::registry &scene = shell.Scene().Registry();
	const entt::entity camera = shell.ActiveCamera();
	const entt::entity ship = model.AtHelm() || model.AutoDocking() ? model.ShipEntity() : entt::null;
	const entt::entity station = ship != entt::null ? model.StationEntity() : entt::null;
	if (m_built && (ship != m_ship || station != m_station))
		Clear(shell.Scene(), camera);
	const Manifest::Travel::Fleet *pFleet = model.Fleet();
	if (ship == entt::null || pFleet == nullptr)
		return;
	if (!m_built)
		Build(shell, scene, *pFleet, ship, station);
	if (!m_built)
		return;
	TrackNearby(shell, *pFleet, model.Predicted());
	ShowStation(shell.Scene(), shell.World().Registry(), model.Predicted());
	PlaceCamera(scene, camera);
}


void HelmView::Build(
    Jettison::App::Shell &shell, entt::registry &scene, const Manifest::Travel::Fleet &fleet,
    entt::entity ship, entt::entity station)
{
	const entt::registry &world = shell.World().Registry();
	const auto *vehicle = world.try_get<Dock::Vehicle>(ship);
	const Dock::VehicleDefinition *pHull =
	    vehicle != nullptr ? fleet.Docks().FindVehicle(vehicle->definition) : nullptr;
	if (pHull == nullptr)
		return;
	m_ship = ship;
	m_station = station;
	m_length = pHull->length;
	m_rest = pHull->height * kHalf;
	try
	{
		m_cameras = ReadShipCameras(shell.Assets(), vehicle->definition);
	}
	catch (const std::exception &error)
	{
		Jettison::Core::Log(
		    Jettison::Core::Severity::Warning, kClient, "The ship is seen by its plain views alone: {}",
		    error.what());
		m_cameras = {};
	}
	if (!SetView(m_view))
		(void)SetView(kFollowView);

	m_flown = MakeShip(shell, vehicle->definition, *pHull, ship);

	m_landingLight = m_flown.parts.emplace_back(MakeNode(
	    scene, m_flown.parts.front(), {0.0, -m_rest, 0.0}, Scene::LookRotation({0.0, -1.0, 0.0})));
	scene.emplace<Scene::LightComponent>(m_landingLight).active = false;

	// The station, on its proxy, which turns with it.
	const auto *platform = world.valid(station) ? world.try_get<Dock::Platform>(station) : nullptr;
	const Dock::PlatformLayout *pLayout =
	    platform != nullptr ? fleet.Docks().FindLayout(platform->layout) : nullptr;
	if (pLayout != nullptr)
	{
		m_stationProxy = MakeProxy(scene, station);
		m_shownStation =
		    MakeStation(scene, m_stationProxy, *pLayout, fleet.Docks().DefinedBerthClasses());
	}
	m_built = true;
}


bool HelmView::ShipPosed(const entt::registry &scene) const
{
	return scene.valid(m_flown.model) &&
	       scene.all_of<Jettison::Animation::SkeletonComponent>(m_flown.model);
}


void HelmView::Clear(Scene::Scene &shown, entt::entity camera)
{
	entt::registry &scene = shown.Registry();
	Destroy(shown, m_flown.parts);
	for (const ShownPad &pad : m_shownStation.pads)
		Destroy(shown, pad.marks);
	Destroy(shown, m_shownStation.parts);
	for (const auto &[id, ship] : m_nearby)
		Destroy(shown, ship.parts);

	// The camera is where the scene has it again, not where the rig last left it.
	if (camera != entt::null && scene.valid(camera))
	{
		scene.remove<Scene::PilotCameraComponent>(camera);
		scene.remove<Scene::CameraPoseComponent>(camera);
	}
	Forget();
}


void HelmView::Forget()
{
	m_flown = {};
	m_landingLight = entt::null;
	m_shownStation = {};
	m_nearby.clear();
	m_ship = entt::null;
	m_station = entt::null;
	m_stationProxy = entt::null;
	m_built = false;
}


void HelmView::TurnView()
{
	(void)SetView(NextView(m_cameras, m_view));
}


bool HelmView::SetView(std::string_view name)
{
	const FixedView *pFixed = FindView(m_cameras, name);
	if (pFixed == nullptr && name != kFollowView && name != kCockpitView)
		return false;
	m_view = name;
	m_panDegrees = pFixed != nullptr ? pFixed->panDegrees : 0.0;
	return true;
}


bool HelmView::SetPan(double degrees)
{
	if (FindView(m_cameras, m_view) == nullptr)
		return false;
	m_panDegrees = degrees;
	return true;
}


HelmView::ShownShip HelmView::MakeShip(
    Jettison::App::Shell &shell, std::string_view hull, const Dock::VehicleDefinition &size,
    entt::entity sim)
{
	entt::registry &scene = shell.Scene().Registry();
	ShownShip ship;
	ship.sim = sim;
	const entt::entity proxy = ship.parts.emplace_back(MakeProxy(scene, sim));
	ShipLook look;
	try
	{
		look = ReadShipLook(shell.Assets(), hull);
	}
	catch (const std::exception &error)
	{
		Jettison::Core::Log(
		    Jettison::Core::Severity::Warning, kClient, "A ship is drawn as a box: {}", error.what());
		ship.parts.push_back(MakePart(
		    scene, proxy, glm::dvec3{0.0}, HalfOf(size), ShapeOf(Scene::Shape::Box, kShipColour)));
		return ship;
	}

	// A model is drawn once its rig poses it, which a built entity is given here, as the scene's own
	// are as its file loads.
	const auto rigged = [&](entt::entity part)
	{
		scene.emplace<Scene::RigComponent>(
		    part, shell.Resources().Load<Jettison::Animation::Rig>(
		              scene.get<Scene::MeshComponent>(part).model));
		ship.parts.push_back(part);
	};
	Scene::MeshComponent model;
	model.model = look.model;
	ship.model = MakePart(
	    scene, proxy, glm::dvec3{0.0}, glm::vec3{static_cast<float>(size.length / look.modelLength)},
	    std::move(model));
	rigged(ship.model);
	for (const ThrusterPort &port : look.ports)
		rigged(ship.ports.emplace_back(MakePort(scene, proxy, port, size.length)).part);
	return ship;
}


void HelmView::ShowThrusters(entt::registry &scene, const entt::registry &world, double seconds)
{
	const auto show = [&](ShownShip &ship)
	{
		ShowThrust(
		    scene, ship.ports,
		    ship.streamed ? ship.streamed->thrust : Manifest::Travel::Fired(world, ship.sim),
		    m_stationProxy, seconds);
	};
	show(m_flown);
	for (auto &[id, ship] : m_nearby)
		show(ship);
}


void HelmView::TrackNearby(
    Jettison::App::Shell &shell, const Manifest::Travel::Fleet &fleet, const Prediction *pPrediction)
{
	entt::registry &scene = shell.Scene().Registry();
	const entt::registry &world = shell.World().Registry();

	// The ships in sight, from the world's own, or from the server's Flights over a connection, where
	// the predicted world holds the ship flown alone.
	std::vector<Nearby> wanted;
	if (pPrediction != nullptr && m_stationProxy != entt::null)
	{
		for (const Remote::ShipMotion &ship : pPrediction->Near())
			wanted.push_back(
			    {ship.shipId, ship.hull, entt::null,
			     Streamed{
			         ship.transform,
			         {Manifest::Travel::OfSteps(ship.thrust), Manifest::Travel::OfSteps(ship.turn)}}});
	}
	else if (const auto *at = world.try_get<Sim::Transform>(m_ship); at != nullptr)
	{
		for (const auto [other, ship, identity, transform, vehicle] :
		     world
		         .view<
		             const World::Ship, const World::Identity, const Sim::Transform,
		             const Dock::Vehicle>()
		         .each())
			if (other != m_ship && Sim::FrameOf(world, other) == Sim::FrameOf(world, m_ship) &&
			    glm::distance(transform.position, at->position) <= kNearbyMetres)
				wanted.push_back({identity.id, vehicle.definition, other, std::nullopt});
	}

	std::vector<std::string> seen;
	for (const Nearby &ship : wanted)
	{
		seen.push_back(ship.id);
		auto shown = m_nearby.find(ship.id);
		if (shown == m_nearby.end())
		{
			const Dock::VehicleDefinition *pHull = fleet.Docks().FindVehicle(ship.hull);
			if (pHull == nullptr)
				continue;
			shown = m_nearby.emplace(ship.id, MakeShip(shell, ship.hull, *pHull, ship.sim)).first;
		}

		// A streamed ship is placed on the station as shown, whose own place moves with the frame's
		// time.
		shown->second.streamed = ship.streamed;
		if (ship.streamed)
		{
			const entt::entity proxy = shown->second.parts.front();
			scene.emplace_or_replace<Scene::ParentComponent>(proxy, m_stationProxy);
			scene.emplace_or_replace<Scene::PlacementComponent>(
			    proxy, ship.streamed->at.position, ship.streamed->at.orientation);
		}
	}
	std::erase_if(
	    m_nearby,
	    [&](const auto &entry)
	    {
		    if (std::ranges::find(seen, entry.first) != seen.end())
			    return false;
		    Destroy(shell.Scene(), entry.second.parts);
		    return true;
	    });
}


void HelmView::ShowStation(
    Scene::Scene &shown, const entt::registry &world, const Prediction *pPrediction)
{
	const auto *at = world.try_get<Sim::Transform>(m_ship);
	const auto *station = world.valid(m_station) ? world.try_get<Sim::Transform>(m_station) : nullptr;
	if (at == nullptr || station == nullptr || m_shownStation.parts.empty())
		return;
	const glm::dvec3 ship = glm::conjugate(station->orientation) * (at->position - station->position);
	ShowPads(
	    shown, m_shownStation,
	    PadSigns(
	        world, m_station, m_ship, pPrediction != nullptr ? &pPrediction->Newest().berths : nullptr),
	    ship);
	ShowLandingLight(
	    shown.Registry().get<Scene::LightComponent>(m_landingLight), m_shownStation, ship, m_rest);
}


void HelmView::PlaceCamera(entt::registry &scene, entt::entity camera)
{
	if (camera == entt::null || !scene.valid(camera))
		return;
	const auto *pose = scene.try_get<Scene::CameraPoseComponent>(camera);
	auto *pilot = scene.try_get<Scene::PilotCameraComponent>(camera);
	const bool taken = pilot == nullptr;
	if (taken)
	{
		pilot = &scene.emplace<Scene::PilotCameraComponent>(camera);
		Scene::ChaseCameraSettings chase;
		chase.offset = m_cameras.follow * m_length;
		chase.lookAhead = m_cameras.lookAhead * m_length;
		pilot->chase = Scene::ChaseCamera{chase};
		Scene::CockpitCameraSettings cockpit;
		cockpit.eye = m_cameras.seat * m_length;
		pilot->cockpit = Scene::CockpitCamera{cockpit};
	}
	const FixedView *pFixed = FindView(m_cameras, m_view);
	if (taken || m_placedView != m_view)
	{
		// Between the follow camera and the seat it is eased from where the camera is now, so neither
		// the taking of a helm nor a change of seat swings; to and from a fixed view it cuts, as a film
		// does, rather than fly through the ship.
		const bool eased =
		    pose != nullptr && pFixed == nullptr && (taken || pilot->view != Scene::PilotView::Mounted);
		pilot->transition =
		    eased
		        ? Scene::
		              CameraTransition{{pose->position, pose->orientation}, taken ? kPilotTransition : kViewTransition}
		        : Scene::CameraTransition{};
		pilot->view = pFixed != nullptr        ? Scene::PilotView::Mounted
		              : m_view == kCockpitView ? Scene::PilotView::Cockpit
		                                       : Scene::PilotView::Chase;
		if (pFixed != nullptr)
		{
			Scene::MountedCameraSettings mounted;
			mounted.eye = pFixed->eye * m_length;
			mounted.focus = pFixed->focus * m_length;
			mounted.panArc = glm::radians(pFixed->panArc);
			pilot->mounted = Scene::MountedCamera{mounted};
		}
		m_placedView = m_view;
	}
	pilot->mounted.SetPanRate(glm::radians(m_panDegrees));
	pilot->target = m_flown.parts.front();
	pilot->frame = m_stationProxy;
}
} // namespace Manifest::Client
