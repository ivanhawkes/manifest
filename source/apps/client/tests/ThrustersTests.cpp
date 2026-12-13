#include "Thrusters.h"

#include <cmath>
#include <vector>

#include <doctest/doctest.h>
#include <entt/entt.hpp>

#include <jettison/physics/Flight.h>
#include <jettison/scene/Components.h>

using Jettison::Physics::Thrust;
using Manifest::Client::EngineWarmth;
using Manifest::Client::GlowOf;
using Manifest::Client::MakePort;
using Manifest::Client::PortKind;
using Manifest::Client::ShownPort;
namespace Scene = Jettison::Scene;


TEST_CASE("A ship's ports show what its thrusters fired, each nozzle warming alone")
{
	entt::registry scene;
	const entt::entity proxy = scene.create();
	const entt::entity station = scene.create();
	std::vector<ShownPort> ports;
	ports.push_back(MakePort(scene, proxy, {{0.1, 0, 0.5}, {0, 0, 1}, 0.02, PortKind::Engine}, 100.0));
	ports.push_back(MakePort(scene, proxy, {{0, 0, -0.5}, {0, 0, -1}, 0.01, PortKind::Jet}, 100.0));
	const auto emitter = [&](std::size_t index) -> const Scene::ParticleEmitterComponent &
	{ return scene.get<Scene::ParticleEmitterComponent>(ports[index].part); };
	const auto glow = [&](std::size_t index)
	{ return scene.get<Scene::MeshComponent>(ports[index].part).emissiveScale; };

	// Each on the ship, sized and placed by its length, its exhaust along the emitter's -Z.
	const auto &placed = scene.get<Scene::PlacementComponent>(ports[0].part);
	CHECK(placed.position == glm::dvec3{10.0, 0.0, 50.0});
	CHECK((placed.orientation * glm::dvec3{0, 0, -1}).z == doctest::Approx(1.0));
	CHECK(scene.get<Scene::TransformComponent>(ports[0].part).scale.x == doctest::Approx(2.0));
	CHECK(scene.get<Scene::ParentComponent>(ports[0].part).entity == proxy);
	CHECK_FALSE(emitter(0).active);
	CHECK(glow(0) == GlowOf(0.0f));
	CHECK(GlowOf(0.0f).a == doctest::Approx(0.03));

	const Thrust ahead{{0.0f, 0.0f, -1.0f}, {}};
	const Thrust halfAhead{{0.0f, 0.0f, -0.5f}, {}};
	ShowThrust(scene, ports, halfAhead, station, 0.0);
	CHECK(emitter(0).active);
	CHECK_FALSE(emitter(1).active);
	CHECK(emitter(0).frame == station);
	const float rate = emitter(0).rate;
	ShowThrust(scene, ports, ahead, station, 0.0);
	CHECK(emitter(0).rate == doctest::Approx(2.0f * rate));

	// The trim of a ship held still is not shown.
	const Thrust trim{{0.0f, 0.0f, -0.01f}, {}};
	ShowThrust(scene, ports, trim, station, 0.0);
	CHECK_FALSE(emitter(0).active);

	// A second's burn warms the engine alone, a little more each frame with no step in it; and the glow
	// goes on, cooling, with nothing fired.
	float before = glow(0).a;
	for (int frame = 0; frame < 60; ++frame)
	{
		ShowThrust(scene, ports, ahead, station, 1.0 / 60.0);
		CHECK(glow(0).a > before);
		CHECK(glow(0).a - before < 0.02f);
		before = glow(0).a;
	}
	CHECK(EngineWarmth(ports) == doctest::Approx(1.0 - std::exp(-1.0)).epsilon(1.0e-4));
	CHECK(glow(1) == GlowOf(0.0f));
	ShowThrust(scene, ports, {}, station, 1.0);
	CHECK_FALSE(emitter(0).active);
	CHECK(glow(0).a < before);
	CHECK(EngineWarmth(ports) > 0.3);
	CHECK(EngineWarmth({}) == 0.0);
}
