#include "HelmView.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include <glm/geometric.hpp>
#include <glm/vec3.hpp>

#include <jettison/dock/Docks.h>
#include <jettison/scene/Scene.h>
#include <jettison/scene/Shape.h>
#include <jettison/sim/Snapshot.h>

#include <manifest/remote/Protocol.h>
#include <manifest/world/State.h>

namespace Manifest::Client
{
namespace
{
namespace Dock = Jettison::Dock;
namespace Scene = Jettison::Scene;
namespace Sim = Jettison::Sim;

// The model the flown ship is drawn as, and how long it is along its axis: the cooked hauler's box runs
// from -11.5 to 10.2 along Z (art/source/models/ships/hauler-a), which a hull of any length is drawn
// by scaling it to. The nose is along -Z, as the vehicle's.
constexpr std::string_view kShipModel = "models/ships/hauler-a/hauler-a.glb";
constexpr double kModelLength = 21.7;

// How far from the flown ship another is still drawn, in metres: a hull of a few tens of metres is
// more than a speck of a pixel there, and farther ones cost a draw each for nothing.
constexpr double kNearbyMetres = 5000.0;

// How long the camera takes to come to the ship from where the scene has it, and to move between the
// chase and the seat, in seconds.
constexpr double kPilotTransition = 1.0;
constexpr double kViewTransition = 0.6;

// The camera's places, in shares of the ship's length, so a skiff and a hauler are watched alike: the
// chase camera behind and above, looking ahead of it; the seat above the middle and forward of it.
constexpr glm::dvec3 kChaseOffset{0.0, 0.4, 1.8};
constexpr double kChaseLookAhead = 3.0;
constexpr glm::dvec3 kSeat{0.0, 0.1, -0.15};

// The boxes' colours: a deck, a pier, and a ship that is not the player's, which is the ground
// sample's rover orange.
constexpr glm::vec3 kDeckColour{0.55f, 0.57f, 0.62f};
constexpr glm::vec3 kPierColour{0.45f, 0.47f, 0.52f};
constexpr glm::vec3 kShipColour{0.8f, 0.45f, 0.15f};

// Half of a box's sides: the scale of the engine's unit box, which runs from -1 to 1.
constexpr double kHalf = 0.5;

// A built entity that shows a simulation entity, at its place, sized by the scale; one of a ship the
// server streams has none, and is placed by the caller.
entt::entity MakeProxy(entt::registry &scene, entt::entity simEntity, const glm::vec3 &scale)
{
	const entt::entity proxy = scene.create();
	scene.emplace<Scene::BuiltComponent>(proxy);
	scene.emplace<Scene::TransformComponent>(proxy, glm::dvec3{0.0}, glm::vec3{0.0f}, scale);
	if (simEntity != entt::null)
		scene.emplace<Scene::SimProxyComponent>(proxy, simEntity);
	return proxy;
}


// A built entity on a parent: a box of that centre and whole size in the parent's axes, or the model.
entt::entity MakePart(
    entt::registry &scene, entt::entity parent, const glm::dvec3 &centre, const glm::vec3 &scale,
    Scene::MeshComponent mesh)
{
	const entt::entity part = scene.create();
	scene.emplace<Scene::BuiltComponent>(part);
	scene.emplace<Scene::TransformComponent>(part, centre, glm::vec3{0.0f}, scale);
	scene.emplace<Scene::ParentComponent>(part, parent);
	scene.emplace<Scene::MeshComponent>(part, std::move(mesh));
	return part;
}


Scene::MeshComponent BoxOf(const glm::vec3 &colour)
{
	Scene::MeshComponent box;
	box.shape = Scene::Shape::Box;
	box.color = colour;
	return box;
}


glm::vec3 HalfOf(const Dock::VehicleDefinition &hull)
{
	return glm::vec3{hull.beam, hull.height, hull.length} * static_cast<float>(kHalf);
}
} // namespace


void HelmView::Update(Jettison::App::Shell &shell, const ClientModel &model)
{
	entt::registry &scene = shell.Scene().Registry();
	const entt::entity camera = shell.ActiveCamera();
	const entt::entity ship = model.AtHelm() || model.AutoDocking() ? model.ShipEntity() : entt::null;
	const entt::entity station = ship != entt::null ? model.StationEntity() : entt::null;
	if (m_built && (ship != m_ship || station != m_station))
		Clear(scene, camera);
	const Manifest::Travel::Fleet *pFleet = model.Fleet();
	if (ship == entt::null || pFleet == nullptr)
		return;
	if (!m_built)
		Build(shell, scene, *pFleet, ship, station);
	if (!m_built)
		return;
	TrackNearby(scene, shell.World().Registry(), *pFleet, model.Predicted());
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

	// The ship's own model on its proxy, sized to its hull.
	m_shipProxy = MakeProxy(scene, ship, glm::vec3{1.0f});
	Scene::MeshComponent model;
	model.model = kShipModel;
	m_parts.push_back(m_shipProxy);
	m_parts.push_back(MakePart(
	    scene, m_shipProxy, glm::dvec3{0.0}, glm::vec3{static_cast<float>(m_length / kModelLength)},
	    std::move(model)));

	// The station's decks and piers as boxes, on its proxy, which turns with it.
	const auto *platform = world.valid(station) ? world.try_get<Dock::Platform>(station) : nullptr;
	const Dock::PlatformLayout *pLayout =
	    platform != nullptr ? fleet.Docks().FindLayout(platform->layout) : nullptr;
	if (pLayout != nullptr)
	{
		m_stationProxy = MakeProxy(scene, station, glm::vec3{1.0f});
		m_parts.push_back(m_stationProxy);
		const auto add = [&](const std::vector<Dock::Box> &boxes, const glm::vec3 &colour)
		{
			for (const Dock::Box &box : boxes)
				m_parts.push_back(MakePart(
				    scene, m_stationProxy, box.centre, glm::vec3{box.size * kHalf}, BoxOf(colour)));
		};
		add(pLayout->decks, kDeckColour);
		add(pLayout->piers, kPierColour);
	}
	m_built = true;
}


void HelmView::Clear(entt::registry &scene, entt::entity camera)
{
	for (const entt::entity part : m_parts)
		if (scene.valid(part))
			scene.destroy(part);
	for (const auto &[ship, proxy] : m_nearby)
		if (scene.valid(proxy))
			scene.destroy(proxy);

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
	m_parts.clear();
	m_nearby.clear();
	m_ship = entt::null;
	m_station = entt::null;
	m_shipProxy = entt::null;
	m_stationProxy = entt::null;
	m_built = false;
}


void HelmView::ToggleView()
{
	m_view = m_view == Scene::PilotView::Chase ? Scene::PilotView::Cockpit : Scene::PilotView::Chase;
}


void HelmView::TrackNearby(
    entt::registry &scene, const entt::registry &world, const Manifest::Travel::Fleet &fleet,
    const Prediction *pPrediction)
{
	// The ships in sight, from the world's own, or from the server's Flights over a connection, where
	// the predicted world holds the ship flown alone.
	std::vector<Nearby> wanted;
	if (pPrediction != nullptr)
	{
		for (const Remote::ShipMotion &ship : pPrediction->Near())
			wanted.push_back({ship.shipId, ship.hull, entt::null, ship.transform});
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
		auto proxy = m_nearby.find(ship.id);
		if (proxy == m_nearby.end())
		{
			const Dock::VehicleDefinition *pHull = fleet.Docks().FindVehicle(ship.hull);
			if (pHull == nullptr)
				continue;
			proxy = m_nearby.emplace(ship.id, MakeProxy(scene, ship.sim, HalfOf(*pHull))).first;
			scene.emplace<Scene::MeshComponent>(proxy->second, BoxOf(kShipColour));
		}

		// A streamed ship is in the frame the flown one is, as a simulation entity's proxy is.
		if (ship.at)
			scene.emplace_or_replace<Scene::PlacementComponent>(
			    proxy->second, ship.at->position, ship.at->orientation);
	}
	std::erase_if(
	    m_nearby,
	    [&](const auto &entry)
	    {
		    if (std::ranges::find(seen, entry.first) != seen.end())
			    return false;
		    if (scene.valid(entry.second))
			    scene.destroy(entry.second);
		    return true;
	    });
}


void HelmView::PlaceCamera(entt::registry &scene, entt::entity camera)
{
	if (camera == entt::null || !scene.valid(camera))
		return;
	const auto *pose = scene.try_get<Scene::CameraPoseComponent>(camera);
	auto *pilot = scene.try_get<Scene::PilotCameraComponent>(camera);

	// Eased from where the camera is now, so neither the taking of a helm nor a change of seat swings.
	const auto from = [pose](double seconds)
	{
		return pose != nullptr ? Scene::CameraTransition{{pose->position, pose->orientation}, seconds}
		                       : Scene::CameraTransition{};
	};
	if (pilot == nullptr)
	{
		pilot = &scene.emplace<Scene::PilotCameraComponent>(camera);
		Scene::ChaseCameraSettings chase;
		chase.offset = kChaseOffset * m_length;
		chase.lookAhead = kChaseLookAhead * m_length;
		pilot->chase = Scene::ChaseCamera{chase};
		Scene::CockpitCameraSettings cockpit;
		cockpit.eye = kSeat * m_length;
		pilot->cockpit = Scene::CockpitCamera{cockpit};
		pilot->view = m_view;
		pilot->transition = from(kPilotTransition);
	}
	else if (pilot->view != m_view)
	{
		pilot->transition = from(kViewTransition);
		pilot->view = m_view;
	}
	pilot->target = m_shipProxy;
	pilot->frame = m_stationProxy;
}
} // namespace Manifest::Client
