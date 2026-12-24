#include "HelmView.h"
#include "RemoteFixture.h"
#include "TestShell.h"

#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <thread>

#include <doctest/doctest.h>
#include <entt/entt.hpp>
#include <glm/geometric.hpp>

#include <jettison/animation/Components.h>
#include <jettison/dock/Docks.h>
#include <jettison/host/Session.h>
#include <jettison/physics/Components.h>
#include <jettison/physics/Flight.h>
#include <jettison/scene/Components.h>
#include <jettison/scene/Scene.h>
#include <jettison/sim/SimWorld.h>

#include <manifest/client/ClientModel.h>
#include <manifest/client/Prediction.h>
#include <manifest/client/ShipLook.h>
#include <manifest/host/Start.h>
#include <manifest/world/State.h>

namespace Scene = Jettison::Scene;
namespace Sim = Jettison::Sim;
using Manifest::Client::ClientModel;
using Manifest::Client::HelmView;
using Manifest::Test::TestShell;

namespace
{
// How many clamps' jaws are on the sides of the ship of the look and size that stands there.
std::size_t Biting(
    const entt::registry &scene, const Manifest::Client::ShipLook &look,
    const Jettison::Dock::VehicleDefinition &size, const Sim::Transform &stands)
{
	std::size_t biting = 0;
	for (const auto [entity, mesh, world] :
	     scene.view<const Scene::MeshComponent, const Scene::WorldTransformComponent>().each())
	{
		const glm::dvec3 off = glm::abs(Sim::ToLocal(stands, glm::dvec3{world.matrix[3]}));
		const glm::dvec3 grip = glm::abs(look.grip) * double{size.length};
		biting += mesh.shape == Scene::Shape::Box && mesh.color == glm::vec3{0.07f, 0.07f, 0.08f} &&
		          off.x > grip.x && off.x < grip.x + 0.1 * double{size.height} &&
		          std::abs(off.y - grip.y) < 0.05 * double{size.height} &&
		          std::abs(off.z - grip.z) < 0.01;
	}
	return biting;
}
} // namespace


TEST_CASE(
    "The helm shows its ship and another in sight by their looks, each firing its own, till it is left")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Sim::SimWorld &world = session->World();
	entt::registry &registry = world.Registry();
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*session);
	ClientModel model{world, services};
	const auto step = [&]
	{
		world.Step();
		model.Refresh();
	};
	model.Provision("Ada", "Ada Co", "Kestrel");
	step();
	model.Helm(true);
	step();
	REQUIRE(model.AtHelm());
	const entt::entity flown = model.ShipEntity();

	// Another ship, 45 m ahead of the one flown, its engines full ahead.
	const entt::entity other = registry.create();
	Sim::Transform ahead = registry.get<Sim::Transform>(flown);
	ahead.position += ahead.orientation * glm::dvec3{0.0, 0.0, -45.0};
	registry.emplace<Sim::Transform>(other, ahead);
	registry.emplace<Sim::InFrame>(other, registry.get<Sim::InFrame>(flown));
	registry.emplace<Jettison::Dock::Vehicle>(other, registry.get<Jettison::Dock::Vehicle>(flown));
	registry.emplace<Manifest::World::Ship>(other);
	registry.emplace<Manifest::World::Identity>(other, Manifest::World::Kind::Ship, "Other.Ship");
	registry.emplace<Jettison::Physics::Thrust>(other, glm::vec3{0.0f, 0.0f, -1.0f}, glm::vec3{0.0f});

	TestShell shell{world};
	HelmView view;
	const entt::registry &scene = shell.scene.Registry();
	for (int frame = 0; frame < 3; ++frame)
	{
		view.Update(shell, model);
		shell.Frame();
		view.Animate(shell.scene.Registry(), registry, 1.0);
	}

	// Each ship's model, posed, where its ship is; and of every nozzle, the other's two engines lit.
	std::size_t flownDrawn = 0;
	std::size_t otherDrawn = 0;
	const auto at = [&](entt::entity entity)
	{ return glm::dvec3{scene.get<Scene::WorldTransformComponent>(entity).matrix[3]}; };
	for (const auto [entity, mesh] : scene.view<const Scene::MeshComponent>().each())
		if (mesh.model.ends_with("starter-a.glb"))
		{
			CHECK(scene.all_of<Jettison::Animation::SkeletonComponent>(entity));
			flownDrawn +=
			    glm::distance(at(entity), registry.get<Sim::Transform>(flown).position) < 0.01;
			otherDrawn += glm::distance(at(entity), ahead.position) < 0.01;
		}
	CHECK(flownDrawn == 1);
	const entt::entity cabin = view.CabinModel();
	REQUIRE(scene.valid(cabin));
	CHECK(glm::distance(at(cabin), registry.get<Sim::Transform>(flown).position) < 0.01);
	CHECK(otherDrawn == 1);

	// Both cabins' lamps are seen lit, and light the flown one's alone: the other's are what glows.
	std::size_t flownFittings = 0;
	std::size_t otherFittings = 0;
	for (const auto [entity, mesh] : scene.view<const Scene::MeshComponent>().each())
		if (mesh.material.ends_with("ship-cabin-light.material.yaml"))
		{
			CHECK(mesh.emissiveScale.a > 0.0f);
			(glm::distance(at(entity), ahead.position) < 10.0 ? otherFittings : flownFittings) += 1;
		}
	CHECK(flownFittings > 0);
	CHECK(flownFittings == otherFittings);
	std::size_t cabinLights = 0;
	for (const auto [entity, light] : scene.view<const Scene::LightComponent>().each())
	{
		CHECK(glm::distance(at(entity), ahead.position) > 10.0);
		cabinLights += light.active && light.castsShadows;
	}
	CHECK(cabinLights == 2);

	// Docked, the box its model fills rests on the deck, a centimetre in its pad's plate.
	const Sim::Transform &stands = registry.get<Sim::Transform>(flown);
	const double rest = model.Fleet()
	                        ->Docks()
	                        .FindVehicle(registry.get<Jettison::Dock::Vehicle>(flown).definition)
	                        ->height *
	                    0.5;
	std::size_t plates = 0;
	for (const auto [entity, mesh, drawn] :
	     scene.view<const Scene::MeshComponent, const Scene::WorldTransformComponent>().each())
	{
		const glm::dvec3 place = Sim::ToLocal(stands, glm::dvec3{drawn.matrix[3]});
		const double half = glm::length(glm::dvec3{drawn.matrix[1]});
		if (mesh.material.ends_with("station-pad.material.yaml") && glm::length(place) < 2.0)
		{
			++plates;
			CHECK(place.y + half == doctest::Approx(0.01 - rest).epsilon(0.001));
		}
	}
	CHECK(plates == 1);

	// Held by its pad's clamps from the first, till the docks let it go.
	const Jettison::Dock::VehicleDefinition &size =
	    *model.Fleet()->Docks().FindVehicle(registry.get<Jettison::Dock::Vehicle>(flown).definition);
	const Manifest::Client::ShipLook look = Manifest::Client::ReadShipLook(
	    shell.Assets(), registry.get<Jettison::Dock::Vehicle>(flown).definition);
	CHECK(Biting(scene, look, size, stands) == 4);
	registry.get<Jettison::Dock::Docking>(flown).stage = Jettison::Dock::Stage::Leaving;
	view.Update(shell, model);
	view.Animate(shell.scene.Registry(), registry, 10.0);
	shell.Frame();
	CHECK(Biting(scene, look, size, stands) == 0);
	registry.get<Jettison::Dock::Docking>(flown).stage = Jettison::Dock::Stage::Docked;
	std::size_t lit = 0;
	for (const auto [entity, emitter] : scene.view<const Scene::ParticleEmitterComponent>().each())
		if (emitter.active)
		{
			++lit;
			CHECK(glm::distance(at(entity), ahead.position) < 20.0);
			CHECK(scene.get<Scene::MeshComponent>(entity).emissiveScale.a > 0.5f);
		}
	CHECK(lit == 2);
	CHECK(view.EngineWarmth() == 0.0);

	// The other, with no company, gone before the world steps.
	registry.destroy(other);

	// Cargo put aboard it is brought by the buggies, which carry nothing till then, though it was put
	// there while nobody was at the helm.
	const auto crates = [&]
	{
		std::size_t shown = 0;
		for (const auto [entity, mesh, transform] :
		     scene.view<const Scene::MeshComponent, const Scene::TransformComponent>().each())
			shown += mesh.color == glm::vec3{0.82f, 0.82f, 0.78f} && transform.scale.x > 0.0f;
		return shown;
	};
	const auto drive = [&](int seconds)
	{
		std::size_t most = 0;
		for (int frame = 0; frame < seconds * 10; ++frame)
		{
			view.Update(shell, model);
			view.Animate(shell.scene.Registry(), registry, 0.1);
			most = std::max(most, crates());
		}
		return most;
	};
	CHECK(drive(200) == 0);
	model.Helm(false);
	step();
	view.Update(shell, model);
	CHECK(scene.view<const Scene::BuiltComponent>().empty());
	CHECK(view.CabinModel() == entt::null);
	registry.get_or_emplace<Manifest::World::Cargo>(flown).lots.push_back({"ItemFurs", 1});
	step();
	REQUIRE(model.View().ships.front().aboard == 1);
	view.Update(shell, model);
	model.Helm(true);
	step();
	CHECK(drive(200) >= 4);

	// The helm left, nothing of either ship stays.
	model.Helm(false);
	step();
	view.Update(shell, model);
	CHECK(scene.view<const Scene::BuiltComponent>().empty());
}


TEST_CASE("A ship the server streams is drawn on its berth, where the station is shown to be")
{
	using namespace std::chrono_literals;
	Manifest::Test::Served served{"trading"};
	served.ProvisionPlayers();
	const std::unique_ptr<Manifest::Remote::Client> pRemote = served.Dial(served.ada);
	ClientModel model{
	    *pRemote,
	    {},
	    [](std::string_view scenario)
	    { return Manifest::Host::Validate({MANIFEST_MOD_DIRECTORY, {}, std::string{scenario}}); }};
	const auto until = [&](const std::function<bool()> &done)
	{
		const auto deadline = std::chrono::steady_clock::now() + 10s;
		while (!done() && std::chrono::steady_clock::now() < deadline)
		{
			served.pServer->Poll(0ms);
			served.Step();
			model.Refresh();
			std::this_thread::sleep_for(5ms);
		}
		return done();
	};
	REQUIRE(until([&] { return !model.View().ships.empty(); }));
	(void)model.Helm(true);
	REQUIRE(until([&] { return model.Predicted() != nullptr && !model.Predicted()->Near().empty(); }));
	const std::string id = model.Predicted()->Near().front().shipId;
	const std::string hull = model.Predicted()->Near().front().hull;
	CAPTURE(hull);
	const entt::entity other = Manifest::Host::HostedServices(*served.pSession)
	                               .identities.Find(Manifest::World::Kind::Ship, id);
	const glm::dvec3 rests =
	    served.pSession->World().Registry().get<Jettison::Physics::OnRails>(other).offset;

	// Shown a step behind or ahead of the server's, and each frame's own steps later: the other ship
	// keeps its place on the station's decks.
	Sim::SimWorld &predicted = model.Predicting()->World();
	TestShell shell{predicted};
	HelmView view;
	const entt::registry &scene = shell.scene.Registry();
	const Sim::Transform &station = predicted.Registry().get<Sim::Transform>(model.StationEntity());
	const Manifest::Client::ShipLook look = Manifest::Client::ReadShipLook(shell.Assets(), hull);
	for (int frame = 0; frame < 4; ++frame)
	{
		view.Update(shell, model);
		predicted.Step();
		shell.Frame();
		std::size_t drawn = 0;
		for (const auto [entity, mesh, world] :
		     scene.view<const Scene::MeshComponent, const Scene::WorldTransformComponent>().each())
			drawn += mesh.model == look.model &&
			         glm::distance(Sim::ToLocal(station, glm::dvec3{world.matrix[3]}), rests) < 0.01;
		CHECK(drawn == 1);
	}

	// Held there by its clamps from the first frame it is shown.
	view.Update(shell, model);
	view.Animate(shell.scene.Registry(), predicted.Registry(), 0.0);
	shell.Frame();
	Sim::Transform stands = station;
	stands.position += station.orientation * rests;
	stands.orientation =
	    station.orientation *
	    served.pSession->World().Registry().get<Jettison::Physics::OnRails>(other).turn;
	CHECK(Biting(scene, look, *model.Fleet()->Docks().FindVehicle(hull), stands) == 4);
}
