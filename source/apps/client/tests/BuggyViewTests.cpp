#include "BuggyView.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>
#include <entt/entt.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>

#include <jettison/dock/Docks.h>
#include <jettison/host/Session.h>
#include <jettison/scene/Components.h>
#include <jettison/scene/Scene.h>

#include <manifest/content/PadPoles.h>
#include <manifest/host/Start.h>
#include <manifest/travel/Travel.h>

namespace Dock = Jettison::Dock;
namespace Scene = Jettison::Scene;
using Manifest::Client::Buggy;
using Manifest::Client::BuggyRoad;
using Manifest::Client::PadWork;
using Manifest::Client::ShownBuggies;

namespace
{
constexpr double kFrame = 1.0 / 30.0;


bool Calling(const Buggy &buggy)
{
	return buggy.stop.has_value();
}


const Dock::Docks &Docks()
{
	static const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	return Manifest::Host::HostedServices(*session).fleet.Docks();
}


// The buggies of a layout alone in a scene.
struct Built
{
	explicit Built(std::string_view name, double now = 0.0)
	    : layout{*Docks().FindLayout(name)}, work(layout.berths.size(), PadWork::None)
	{
		const entt::entity proxy = scene.Registry().create();
		scene.Registry().emplace<Scene::TransformComponent>(proxy);
		shown = Manifest::Client::MakeBuggies(
		    scene.Registry(), proxy, layout, Docks().DefinedBerthClasses(), now);
	}


	void Drive(double seconds = kFrame)
	{
		Manifest::Client::DriveBuggies(scene.Registry(), shown, work, seconds);
	}


	// The buggies in at a pad, beside it.
	std::size_t At(std::size_t pad) const
	{
		return static_cast<std::size_t>(std::ranges::count_if(
		    shown.buggies,
		    [&](const Buggy &buggy)
		    {
			    const BuggyRoad &road = shown.roads[buggy.road];
			    return buggy.stop && road.stops[*buggy.stop].pad == pad &&
			           glm::distance(buggy.place, road.stops[*buggy.stop].to) < 0.01;
		    }));
	}


	const Dock::PlatformLayout &layout;
	Scene::Scene scene;
	ShownBuggies shown;
	std::vector<PadWork> work;
};
} // namespace


TEST_CASE("Buggies drive every pier with pads, on its deck, off every pad and clear of every pole")
{
	for (const std::string_view name : {"highport", "drydock"})
	{
		CAPTURE(name);
		Built built{name};
		CHECK(built.shown.roads.size() == 4);
		std::size_t stops = 0;
		for (const BuggyRoad &road : built.shown.roads)
			stops += road.stops.size();
		CHECK(stops == 2 * built.layout.berths.size());

		// Every pad calls for them, and half way through each is let go: round the roads and in and
		// out.
		const std::vector<Manifest::Content::PadPole> poles =
		    Manifest::Content::PadPoles(built.layout, Docks().DefinedBerthClasses());
		double nearestPole = 1.0e9;
		double nearestPad = 1.0e9;
		double nearestDrop = 1.0e9;
		double farthestStep = 0.0;
		for (int frame = 0; frame < 30 * 600; ++frame)
		{
			std::ranges::fill(built.work, frame / 200 % 3 == 0 ? PadWork::None : PadWork::Call);
			std::vector<glm::dvec3> before;
			before.reserve(built.shown.buggies.size());
			for (const Buggy &buggy : built.shown.buggies)
				before.push_back(buggy.place);
			built.Drive();
			for (std::size_t index = 0; index < built.shown.buggies.size(); ++index)
			{
				const Buggy &buggy = built.shown.buggies[index];
				farthestStep = std::max(farthestStep, glm::distance(before[index], buggy.place));

				// Its half width from what it passes, its half length from the pad it faces.
				for (const Manifest::Content::PadPole &pole : poles)
					nearestPole =
					    std::min(nearestPole, glm::distance(buggy.place, pole.foot) - pole.width * 0.5);
				for (const Dock::BerthLayout &berth : built.layout.berths)
				{
					const glm::dvec3 off = glm::abs(
					    glm::conjugate(Dock::BerthOrientation(berth)) * (buggy.place - berth.position));
					const glm::dvec2 half{
					    Docks().DefinedBerthClasses().at(berth.berthClass).berthSize * 0.5f};
					nearestPad = std::min(nearestPad, std::max(off.x - half.x, off.z - half.y));
				}
				double inside = -1.0e9;
				for (const Dock::Box &box : built.layout.piers)
				{
					const glm::dvec3 in = box.size * 0.5 - glm::abs(buggy.place - box.centre);
					if (std::abs(in.y) < 0.01)
						inside = std::max(inside, std::min(in.x, in.z));
				}
				nearestDrop = std::min(nearestDrop, inside);
			}
		}
		CHECK(nearestPole > 1.35);
		CHECK(nearestPad > 2.1);
		CHECK(nearestDrop > 1.35);
		CHECK(farthestStep < 9.0 * kFrame);
	}
}


TEST_CASE("A buggy calls on a docked ship alone, and leaves it as it is let go")
{
	Built built{"highport"};
	constexpr std::size_t kPad = 0;
	const auto until = [&](const auto &done)
	{
		for (int frame = 0; frame < 30 * 300 && !done(); ++frame)
			built.Drive();
		return done();
	};

	// Nothing docked, none stops; then one comes, and none to any other pad.
	for (int frame = 0; frame < 30 * 200; ++frame)
	{
		built.Drive();
		CHECK(std::ranges::none_of(built.shown.buggies, Calling));
	}
	built.work[kPad] = PadWork::Call;
	REQUIRE(until([&] { return built.At(kPad) == 1; }));
	for (std::size_t pad = 1; pad < built.work.size(); ++pad)
		CHECK(built.At(pad) == 0);
	CHECK(std::ranges::none_of(built.shown.buggies, &Buggy::laden));

	// Let go, it turns back at once.
	built.work[kPad] = PadWork::None;
	built.Drive();
	built.Drive();
	CHECK(built.At(kPad) == 0);
	REQUIRE(until([&] { return std::ranges::none_of(built.shown.buggies, Calling); }));
}


TEST_CASE("Buggies bring crates to a ship that loads, and take them from one that unloads")
{
	for (const PadWork work : {PadWork::Load, PadWork::Unload})
	{
		const bool loads = work == PadWork::Load;
		CAPTURE(loads);
		Built built{"highport"};
		constexpr std::size_t kPad = 0;
		built.work[kPad] = work;
		std::size_t came = 0;
		for (int frame = 0; frame < 30 * 400; ++frame)
		{
			const std::vector<Buggy> before = built.shown.buggies;
			built.Drive();
			for (std::size_t index = 0; index < before.size(); ++index)
				if (before[index].stop && before[index].laden != built.shown.buggies[index].laden)
				{
					CHECK(built.shown.buggies[index].laden != loads);
					CHECK(built.shown.roads[before[index].road].stops[*before[index].stop].pad == kPad);
					++came;
				}
		}
		CHECK(came >= 3);

		// What each carries is what is drawn on it.
		for (const Buggy &buggy : built.shown.buggies)
			for (const entt::entity crate : buggy.crates)
				CHECK(
				    (built.scene.Registry().get<Scene::TransformComponent>(crate).scale.x > 0.0f) ==
				    buggy.laden);
	}
}


TEST_CASE("Buggies are where the world's clock has them, whenever a player comes to the station")
{
	Built early{"drydock", 100.0};
	const Built late{"drydock", 130.0};
	for (int frame = 0; frame < 30 * 30; ++frame)
		early.Drive();
	for (std::size_t index = 0; index < early.shown.buggies.size(); ++index)
		CHECK(glm::distance(early.shown.buggies[index].place, late.shown.buggies[index].place) < 0.01);
}
