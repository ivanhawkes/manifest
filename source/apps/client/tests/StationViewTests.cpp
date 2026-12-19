#include "StationView.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <doctest/doctest.h>
#include <entt/entt.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>

#include <jettison/dock/Docks.h>
#include <jettison/host/Session.h>
#include <jettison/scene/Components.h>
#include <jettison/scene/Scene.h>
#include <jettison/scene/SceneSystems.h>

#include <manifest/host/Start.h>
#include <manifest/travel/Travel.h>

namespace Dock = Jettison::Dock;
namespace Scene = Jettison::Scene;
using Manifest::Client::PadSign;
using Manifest::Client::ShownPad;
using Manifest::Client::ShownStation;

namespace
{
// A station of the package's layout alone in a scene, at its origin.
struct Built
{
	explicit Built(const Dock::PlatformLayout &layout, const Dock::BerthClasses &classes)
	{
		const entt::entity proxy = scene.Registry().create();
		scene.Registry().emplace<Scene::BuiltComponent>(proxy);
		scene.Registry().emplace<Scene::TransformComponent>(proxy);
		station = Manifest::Client::MakeStation(scene.Registry(), proxy, layout, classes);
		Compose();
	}


	void Compose()
	{
		Scene::SceneUpdateSystem{}.Update(scene.Registry(), 0.0f);
	}


	Scene::Scene scene;
	ShownStation station;
};

const Dock::Docks &Docks()
{
	static const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	return Manifest::Host::HostedServices(*session).fleet.Docks();
}


std::size_t Lit(const Built &built, const ShownPad &pad)
{
	return static_cast<std::size_t>(std::ranges::count_if(
	    pad.floodlights, [&](entt::entity light)
	    { return built.scene.Registry().get<Scene::LightComponent>(light).active; }));
}
} // namespace


TEST_CASE("Each berth of each station has one pad, at its place, its way and its class's size")
{
	for (const std::string_view name : {"highport", "drydock"})
	{
		CAPTURE(name);
		const Dock::PlatformLayout &layout = *Docks().FindLayout(name);
		Built built{layout, Docks().DefinedBerthClasses()};
		const entt::registry &scene = built.scene.Registry();
		REQUIRE(built.station.pads.size() == layout.berths.size());
		std::vector<glm::dmat4> plates;
		std::set<std::tuple<int, float, float, float, std::string, float>> batches;
		for (const auto [entity, mesh, world] :
		     scene.view<const Scene::MeshComponent, const Scene::WorldTransformComponent>().each())
		{
			batches.emplace(
			    static_cast<int>(mesh.shape.value()), mesh.color.x, mesh.color.y, mesh.color.z,
			    mesh.material, mesh.innerRadius);
			if (mesh.material.ends_with("station-pad.material.yaml"))
				plates.emplace_back(world.matrix);
		}

		// However many parts it has, as few draws a view as it has looks.
		CHECK(batches.size() == 11);

		// About each pad's middle a ring as wide as the clamps reach.
		std::size_t rings = 0;
		for (const auto [entity, mesh, world] :
		     scene.view<const Scene::MeshComponent, const Scene::WorldTransformComponent>().each())
			rings += mesh.shape == Scene::Shape::Ring &&
			         std::abs(glm::length(glm::dvec3{world.matrix[0]}) - Dock::kClampAcross) < 1.0e-6 &&
			         std::ranges::any_of(
			             layout.berths, [&](const Dock::BerthLayout &berth)
			             { return glm::distance(glm::dvec3{world.matrix[3]}, berth.position) < 0.05; });
		CHECK(rings == layout.berths.size());
		REQUIRE(plates.size() == layout.berths.size());
		for (const Dock::BerthLayout &berth : layout.berths)
		{
			const glm::dvec3 size{
			    Docks().DefinedBerthClasses().at(berth.berthClass).berthSize.x, 0.01,
			    Docks().DefinedBerthClasses().at(berth.berthClass).berthSize.y};
			const glm::dvec3 heading = glm::normalize(berth.heading);
			CHECK(
			    std::ranges::count_if(
			        plates,
			        [&](const glm::dmat4 &plate)
			        {
				        const glm::dvec3 up{plate[1]};
				        const glm::dvec3 top = glm::dvec3{plate[3]} + up - berth.position;
				        return glm::distance(top, berth.normal * 0.01) < 1.0e-3 &&
				               std::abs(2.0 * glm::length(glm::dvec3{plate[0]}) - size.x) < 1.0e-3 &&
				               std::abs(2.0 * glm::length(glm::dvec3{plate[2]}) - size.z) < 1.0e-3 &&
				               std::abs(glm::dot(glm::normalize(glm::dvec3{plate[2]}), heading)) >
				                   0.9999;
			        }) == 1);
		}
	}
}


TEST_CASE("A pad's sign is its berth's state, as the world or the server has it")
{
	entt::registry world;
	const entt::entity ship = world.create();
	const entt::entity other = world.create();
	const entt::entity station = world.create();
	Dock::Platform platform;
	const auto add = [&](Dock::BerthState state, entt::entity vehicle, bool display)
	{
		Dock::Berth berth;
		berth.state = state;
		berth.vehicle = vehicle;
		berth.display = display;
		platform.berths.push_back(world.create());
		world.emplace<Dock::Berth>(platform.berths.back(), berth);
	};
	add(Dock::BerthState::Free, entt::null, false);
	add(Dock::BerthState::Reserved, other, false);
	add(Dock::BerthState::Holding, other, false);
	add(Dock::BerthState::Reserved, ship, false);
	add(Dock::BerthState::Free, entt::null, true);
	world.emplace<Dock::Platform>(station, platform);

	const std::vector<PadSign> all{
	    PadSign::Free, PadSign::Held, PadSign::Taken, PadSign::Own, PadSign::Taken};
	CHECK(Manifest::Client::PadSigns(world, station, ship, nullptr) == all);

	// Streamed to, the world has its own ship's berth alone, and nothing of one the server did not
	// name.
	const std::vector<Dock::BerthState> streamed{
	    Dock::BerthState::Holding, Dock::BerthState::Free, Dock::BerthState::Reserved};
	world.get<Dock::Berth>(platform.berths[3]).state = Dock::BerthState::Reserved;
	CHECK(
	    Manifest::Client::PadSigns(world, station, ship, &streamed) ==
	    std::vector<PadSign>{
	        PadSign::Taken, PadSign::Free, PadSign::Held, PadSign::Own, PadSign::Taken});
	const std::vector<Dock::BerthState> none;
	CHECK(
	    Manifest::Client::PadSigns(world, station, ship, &none) ==
	    std::vector<PadSign>{
	        PadSign::Unknown, PadSign::Unknown, PadSign::Unknown, PadSign::Own, PadSign::Taken});
}


TEST_CASE("Each sign has a mark of its own, and the ship's own pad is picked out from 2 km")
{
	const Dock::PlatformLayout &layout = *Docks().FindLayout("highport");
	Built built{layout, Docks().DefinedBerthClasses()};
	entt::registry &scene = built.scene.Registry();
	std::vector<PadSign> signs(layout.berths.size(), PadSign::Unknown);
	signs[0] = PadSign::Free;
	signs[1] = PadSign::Held;
	signs[2] = PadSign::Taken;
	signs[3] = PadSign::Own;
	const glm::dvec3 far = layout.berths[3].position + glm::dvec3{0.0, 1900.0, 0.0};
	Manifest::Client::ShowPads(built.scene, built.station, signs, far);

	// By shape, not colour: a ring, a bar, a cross of two, and a ring whose material blinks; unknown,
	// none.
	std::set<std::tuple<std::size_t, int, std::string>> looks;
	for (std::size_t index = 0; index < 4; ++index)
	{
		const ShownPad &pad = built.station.pads[index];
		REQUIRE_FALSE(pad.marks.empty());
		const auto &mark = scene.get<Scene::MeshComponent>(pad.marks.front());
		looks.emplace(pad.marks.size(), static_cast<int>(mark.shape.value()), mark.material);
		CHECK(scene.get<Scene::MeshComponent>(pad.lamps.front()).emissiveScale == mark.emissiveScale);
	}
	CHECK(looks.size() == 4);
	CHECK(built.station.pads[4].marks.empty());

	// From 2 km its own pad is lit, and its lamps are wide enough to see; every other's are as
	// made.
	const ShownPad &own = built.station.pads[3];
	const auto radius = [&](const ShownPad &pad)
	{ return scene.get<Scene::TransformComponent>(pad.lamps.front()).scale.x; };
	CHECK(Lit(built, own) == own.floodlights.size());
	CHECK(radius(own) == doctest::Approx(1900.0f * 0.004f));
	CHECK(Lit(built, built.station.pads[0]) == 0);
	CHECK(radius(built.station.pads[0]) == built.station.pads[0].lampRadius);

	// Beside another pad, that one is floodlit too. The sign changed, its old marks are gone.
	signs[0] = PadSign::Taken;
	Manifest::Client::ShowPads(built.scene, built.station, signs, layout.berths[0].position);
	CHECK(Lit(built, built.station.pads[0]) > 0);
	CHECK(built.station.pads[0].marks.size() == 8);
	std::size_t marks = 0;
	for (const auto [entity, mesh] : scene.view<const Scene::MeshComponent>().each())
		marks += mesh.material.find("pad-lamp") != std::string::npos &&
		         mesh.shape != Scene::Shape::IcoSphere;
	CHECK(marks == 8 + 4 + 8 + 4);
}


TEST_CASE("A pad's clamps stand clear, close on the hull it holds, and open as it is let go")
{
	using Manifest::Client::ClampFit;
	for (const std::string_view name : {"highport", "drydock"})
	{
		CAPTURE(name);
		const Dock::PlatformLayout &layout = *Docks().FindLayout(name);
		Built built{layout, Docks().DefinedBerthClasses()};
		const auto parts = [&](const ShownPad &pad)
		{
			built.Compose();
			std::vector<glm::dmat4> in;
			in.reserve(pad.clamps.size());
			for (const entt::entity part : pad.clamps)
				in.push_back(
				    glm::inverse(
				        glm::dmat4{built.scene.Registry()
				                       .get<Scene::WorldTransformComponent>(pad.node)
				                       .matrix}) *
				    glm::dmat4{
				        built.scene.Registry().get<Scene::WorldTransformComponent>(part).matrix});
			return in;
		};
		// How near the pad's middle, across it, a clamp's parts come, and how far from it they go.
		const auto across = [](const std::vector<glm::dmat4> &clamps)
		{
			double nearest = 1.0e9;
			double farthest = 0.0;
			for (const glm::dmat4 &part : clamps)
			{
				const double half = std::abs(part[0].x) + std::abs(part[1].x) + std::abs(part[2].x);
				nearest = std::min(nearest, std::abs(part[3].x) - half);
				farthest = std::max(farthest, std::abs(part[3].x) + half);
			}
			return std::pair{nearest, farthest};
		};

		std::vector<std::optional<ClampFit>> holds(layout.berths.size());
		Manifest::Client::ShowClamps(built.scene.Registry(), built.station, {}, 1.0);
		CHECK(!built.station.pads.front().closed);
		Manifest::Client::ShowClamps(built.scene.Registry(), built.station, holds, 1.0);
		for (std::size_t index = 0; index < layout.berths.size(); ++index)
		{
			const Dock::BerthClassDefinition &berthClass =
			    Docks().DefinedBerthClasses().at(layout.berths[index].berthClass);
			const glm::dvec3 largest{berthClass.largestVehicle};
			CAPTURE(layout.berths[index].berthClass);
			const ShownPad &pad = built.station.pads[index];
			REQUIRE(pad.clamps.size() == 12);
			const auto [nearest, farthest] = across(parts(pad));
			CHECK(nearest > largest.y * 0.5);
			CHECK(farthest < berthClass.berthSize.x * 0.5);

			// A hull of half the class's size, gripped a little in from its box's side.
			holds[index] = Manifest::Client::FitClamps(
			    {largest.y * 0.24, -0.16 * largest.z * 0.5, largest.x * 0.1}, largest.z * 0.5);
		}

		// Half closed, none has touched the hull; closed, each jaw is on its side, where it is gripped.
		const auto jaws = [&](std::size_t index)
		{
			const std::vector<glm::dmat4> clamps = parts(built.station.pads[index]);
			const double height =
			    Docks().DefinedBerthClasses().at(layout.berths[index].berthClass).largestVehicle.z *
			    0.5;
			std::size_t biting = 0;
			for (std::size_t jaw = 2; jaw < clamps.size(); jaw += 3)
				biting += std::abs(across({clamps[jaw]}).first - holds[index]->out) < 0.06 * height &&
				          std::abs(clamps[jaw][3].y - 0.34 * height) < 0.06 * height &&
				          std::abs(std::abs(clamps[jaw][3].z) - holds[index]->along) < 1.0e-3 * height;
			return biting;
		};
		for (int step = 0; step < 4; ++step)
		{
			Manifest::Client::ShowClamps(built.scene.Registry(), built.station, holds, 0.25);
			for (std::size_t index = 0; index < layout.berths.size(); ++index)
			{
				CHECK(jaws(index) == 0);
				CHECK(across(parts(built.station.pads[index])).first > holds[index]->out);
			}
		}
		Manifest::Client::ShowClamps(built.scene.Registry(), built.station, holds, 10.0);
		for (std::size_t index = 0; index < layout.berths.size(); ++index)
			CHECK(jaws(index) == 4);

		// One built with the ship on it already shows it held; let go, the clamps are soon open.
		Built late{layout, Docks().DefinedBerthClasses()};
		Manifest::Client::ShowClamps(late.scene.Registry(), late.station, holds, 0.0);
		CHECK(late.station.pads.front().closed == 1.0);
		holds.assign(holds.size(), std::nullopt);
		Manifest::Client::ShowClamps(built.scene.Registry(), built.station, holds, 0.1);
		CHECK(built.station.pads.front().closed < 1.0);
		CHECK(built.station.pads.front().closed > 0.0);
		Manifest::Client::ShowClamps(built.scene.Registry(), built.station, holds, 10.0);
		CHECK(built.station.pads.front().closed == 0.0);
	}
}


TEST_CASE("The landing light closes on the ship's own pad as it comes down, as bright at any height")
{
	const Dock::PlatformLayout &layout = *Docks().FindLayout("highport");
	Built built{layout, Docks().DefinedBerthClasses()};
	std::vector<PadSign> signs(layout.berths.size(), PadSign::Free);
	signs[3] = PadSign::Own;
	Manifest::Client::ShowPads(built.scene, built.station, signs, glm::dvec3{0.0});
	constexpr double kRest = 1.2;
	const auto at = [&](std::size_t pad, double height)
	{
		Scene::LightComponent light;
		Manifest::Client::ShowLandingLight(
		    light, built.station,
		    layout.berths[pad].position + layout.berths[pad].normal * (kRest + height), kRest);
		return light;
	};
	for (const double height : {1.0, 10.0, 50.0})
	{
		const Scene::LightComponent light = at(3, height);
		CHECK(light.active);
		CHECK(light.intensity / (height * height) == doctest::Approx(3.0));
		CHECK(light.range > height);
	}
	CHECK_FALSE(at(3, 0.0).active);
	CHECK_FALSE(at(3, 100.0).active);
	CHECK_FALSE(at(0, 10.0).active);
}
