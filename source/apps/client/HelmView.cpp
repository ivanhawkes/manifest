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
#include <jettison/app/PoseParts.h>
#include <jettison/core/Log.h>
#include <jettison/dock/Docks.h>
#include <jettison/physics/Parts.h>
#include <jettison/resource/ResourceManager.h>
#include <jettison/scene/CameraRigs.h>
#include <jettison/scene/Scene.h>
#include <jettison/scene/Shape.h>
#include <jettison/sim/Snapshot.h>

#include <manifest/client/ShipLook.h>
#include <manifest/content/Gear.h>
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

// How near where it would rest on a held pad a ship the server streams is for that pad's clamps to be
// about it: more than a message's rounding, and less than the docks clamp from.
constexpr double kOnPadMetres = 0.25;

// How long the buggies are at moving a ship's cargo, which is aboard or ashore at once: time for two of
// them to come round to it from the bay, in seconds.
constexpr double kCargoSeconds = 240.0;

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
	// Whether a helm is held or not, since cargo is mostly moved before one is taken.
	for (const ShipRow &row : model.View().ships)
	{
		Cargo &cargo = m_cargo.try_emplace(row.shipId, Cargo{row.aboard}).first->second;
		if (row.aboard != cargo.aboard)
			cargo = {
			    row.aboard, row.aboard > cargo.aboard ? PadWork::Load : PadWork::Unload, kCargoSeconds};
	}

	entt::registry &scene = shell.Scene().Registry();
	const entt::entity camera = shell.ActiveCamera();
	const entt::entity ship = model.AtHelm() || model.AutoDocking() ? model.ShipEntity() : entt::null;
	const entt::entity station = ship != entt::null ? model.StationEntity() : entt::null;
	if (m_built && (ship != m_ship || station != m_station))
		Clear(shell.Scene(), camera);
	const Manifest::Travel::Fleet *pFleet = model.Fleet();
	if (ship == entt::null || pFleet == nullptr)
		return;
	const bool built = !m_built;
	if (built)
		Build(shell, scene, *pFleet, ship, station);
	if (!m_built)
		return;

	// The lever is where the gear is driven, whoever drives it, and is seen to go over to it.
	if (const HelmReadout &helm = model.Readout(); m_gearLever.In(scene))
	{
		if (built)
			m_gearLever.Set(scene, helm.gearOut);
		else if (m_gearLever.On(scene) != helm.gearOut)
			m_gearLever.Throw(scene, helm.gearOut);
	}
	TrackNearby(shell, *pFleet, model.Predicted());
	ShowGear(shell, m_flown);
	for (const auto &[id, near] : m_nearby)
		ShowGear(shell, near);
	ShowStation(shell.Scene(), shell.World().Registry(), model);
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
	const CabinButtons::Made buttons =
	    m_buttons.Make(scene, m_flown.parts.front(), m_flown.look.buttons, m_length);
	for (const entt::entity cap : buttons.caps)
		Rigged(shell, scene, m_flown, cap);
	m_flown.parts.insert(m_flown.parts.end(), buttons.sockets.begin(), buttons.sockets.end());
	if (m_flown.model != entt::null)
	{
		const CabinLamps::Made lamps =
		    m_lamps.Make(scene, m_flown.parts.front(), m_flown.look, m_flown.fittings, m_length);
		Rigged(shell, scene, m_flown, lamps.rocker);
		m_flown.parts.insert(m_flown.parts.end(), lamps.parts.begin(), lamps.parts.end());
		if (m_flown.look.gearLever)
		{
			const CabinThrow::Made lever = m_gearLever.Make(
			    scene, m_flown.parts.front(), *m_flown.look.gearLever, m_length, kGearLever);
			Rigged(shell, scene, m_flown, lever.thrown);
			m_flown.parts.push_back(lever.socket);
		}
	}

	m_landingLight = m_flown.parts.emplace_back(MakeNode(
	    scene, m_flown.parts.front(), {0.0, -m_flown.rest, 0.0},
	    Scene::LookRotation({0.0, -1.0, 0.0})));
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
		const Sim::SimWorld &sim = shell.World();
		m_buggies = MakeBuggies(
		    scene, m_stationProxy, *pLayout, fleet.Docks().DefinedBerthClasses(),
		    static_cast<double>(sim.Clock().Step()) * sim.FixedStep());
		m_shownStation.parts.insert(
		    m_shownStation.parts.end(), m_buggies.parts.begin(), m_buggies.parts.end());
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
	m_buttons.Forget();
	m_lamps.Forget();
	m_gearLever = {};
	m_landingLight = entt::null;
	m_shownStation = {};
	m_holds.clear();
	m_buggies = {};
	m_work.clear();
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
	ship.rest = double{size.height} * kHalf;
	const entt::entity proxy = ship.parts.emplace_back(MakeProxy(scene, sim));
	ShipLook &look = ship.look;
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

	if (look.grip.x > 0.0)
		ship.grip = FitClamps(look.grip * double{size.length}, size.height);

	Scene::MeshComponent model;
	model.model = look.model;
	ship.model = MakePart(
	    scene, proxy, glm::dvec3{0.0}, glm::vec3{static_cast<float>(size.length / look.modelLength)},
	    std::move(model));
	Rigged(shell, scene, ship, ship.model);
	for (const ThrusterPort &port : look.ports)
		Rigged(
		    shell, scene, ship,
		    ship.ports.emplace_back(MakePort(scene, proxy, port, size.length)).part);
	ship.fittings = MakeFittings(scene, proxy, look.lamps, size.length);
	ship.parts.insert(ship.parts.end(), ship.fittings.begin(), ship.fittings.end());
	return ship;
}


void HelmView::Rigged(
    Jettison::App::Shell &shell, entt::registry &scene, ShownShip &ship, entt::entity part)
{
	scene.emplace<Scene::RigComponent>(
	    part,
	    shell.Resources().Load<Jettison::Animation::Rig>(scene.get<Scene::MeshComponent>(part).model));
	ship.parts.push_back(part);
}


void HelmView::ShowGear(Jettison::App::Shell &shell, const ShownShip &ship)
{
	entt::registry &scene = shell.Scene().Registry();
	if (ship.model == entt::null)
		return;
	if (!ship.streamed)
		Jettison::App::PoseParts(
		    scene, ship.model, shell.Resources(), shell.Previous(), shell.Snapshot(), shell.Alpha(),
		    ship.sim);
	else if (const std::optional<double> gear = ship.streamed->gear)
		Jettison::App::PoseParts(
		    scene, ship.model, shell.Resources(),
		    {{}, {{std::string{Manifest::Content::kGearPart}, *gear, *gear}}});
}


void HelmView::Animate(entt::registry &scene, const entt::registry &world, double seconds)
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
	ShowClamps(scene, m_shownStation, m_holds, seconds);
	for (auto &[id, cargo] : m_cargo)
		if (cargo.left > 0.0)
		{
			cargo.left -= seconds;
			if (cargo.left <= 0.0)
				cargo.work = PadWork::Call;
		}
	DriveBuggies(scene, m_buggies, m_work, seconds);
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
			         {Manifest::Travel::OfSteps(ship.thrust), Manifest::Travel::OfSteps(ship.turn)},
			         fleet.Content().gear.contains(ship.hull) ? std::optional{double{ship.gear}}
			                                                  : std::nullopt}});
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


std::vector<glm::dvec3> HelmView::NearbyAt(const entt::registry &world) const
{
	std::vector<glm::dvec3> places;
	const auto *station = world.valid(m_station) ? world.try_get<Sim::Transform>(m_station) : nullptr;
	for (const auto &[id, ship] : m_nearby)
	{
		if (ship.streamed)
		{
			if (station != nullptr)
				places.push_back(Sim::ToWorld(*station, ship.streamed->at.position));
		}
		else if (world.valid(ship.sim))
			if (const auto *at = world.try_get<Sim::Transform>(ship.sim))
				places.push_back(at->position);
	}
	return places;
}


void HelmView::ShowStation(Scene::Scene &shown, const entt::registry &world, const ClientModel &model)
{
	const Prediction *pPrediction = model.Predicted();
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
	    shown.Registry().get<Scene::LightComponent>(m_landingLight), m_shownStation, ship,
	    m_flown.rest);

	// A ship of the world's is held on the berth it is docked on, till it is let go; one the server
	// streams, on the held pad it rests on.
	m_holds.assign(m_shownStation.pads.size(), std::nullopt);
	m_work.assign(m_shownStation.pads.size(), PadWork::None);
	if (pPrediction != nullptr && pPrediction->Newest().berths.empty())
		m_holds.clear();
	const auto hold = [&](const std::string &id, const ShownShip &shownShip)
	{
		const auto held = [&](std::size_t index)
		{
			// None to set while the server has not said how its berths are.
			if (index >= m_holds.size())
				return;
			const auto cargo = m_cargo.find(id);
			m_holds[index] = shownShip.grip;
			m_work.at(index) = cargo != m_cargo.end() ? cargo->second.work : PadWork::Call;
		};
		if (shownShip.streamed)
		{
			const std::vector<Dock::BerthState> &berths = pPrediction->Newest().berths;
			for (std::size_t index = 0; index < std::min(m_holds.size(), berths.size()); ++index)
			{
				const ShownPad &pad = m_shownStation.pads[index];
				if (berths[index] == Dock::BerthState::Holding &&
				    glm::distance(shownShip.streamed->at.position, pad.at + pad.up * shownShip.rest) <
				        kOnPadMetres)
					held(index);
			}
		}
		else if (Dock::IsDocked(world, shownShip.sim, m_station))
			held(world.get<Dock::Berth>(world.get<Dock::Docking>(shownShip.sim).berth).number - 1);
	};
	const ShipRow *pFlown = ChosenShip(model.View());
	hold(pFlown != nullptr ? pFlown->shipId : std::string{}, m_flown);
	for (const auto &[id, nearby] : m_nearby)
		hold(id, nearby);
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
		cockpit.restPitch = glm::radians(m_cameras.seatPitch);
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
