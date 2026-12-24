#include "Systems.h"

#include <jettison/ai/Steering.h>
#include <jettison/physics/Flight.h>
#include <jettison/physics/PhysicsWorld.h>
#include <jettison/serialise/Archive.h>
#include <jettison/sim/SimWorld.h>
#include <jettison/sim/Snapshot.h>
#include <jettison/spatial/FrameIndices.h>
#include <jettison/transit/Path.h>
#include <manifest/space/Cruise.h>
#include <manifest/space/Gates.h>
#include <manifest/space/Lanes.h>
#include <manifest/space/StarSystemFrame.h>
#include <manifest/space/Types.h>

#include <doctest/doctest.h>

#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <string>
#include <string_view>
#include <vector>

using namespace Jettison;

namespace
{
constexpr double kStep = 1.0 / 60.0;
const std::uint64_t kHalcyon = Jettison::Sim::FrameId("Halcyon");

// A shuttle's drive (defs/hulls/shuttle.yaml).
constexpr Manifest::Space::CruiseDrive kDrive{40.0f, 1.0e8, 0.25f, {}};

// A profile far past any crew's, so a test's cruise from Highport to Pell is minutes, not hours:
// boosting 10 s at each end, sustained between.
constexpr Transit::MotionProfile kHard{20000.0f, 20.0f, 5000.0f};

// The same thrusting for a quarter of the cruise, coasting for the rest.
constexpr Transit::MotionProfile kCoasting{20000.0f, 20.0f, 5000.0f, 0.25f};

// A world as a game's start-up makes one: physics, the lanes, then cruising, given the sample
// galaxy's systems.
struct Fixture
{
	Manifest::Space::Galaxy galaxy{AiTests::Sample()};
	Jettison::Sim::SimWorld world{kStep, 7};
	Jettison::Physics::PhysicsWorld &physics;
	Manifest::Space::LaneTravel &lanes;
	Manifest::Space::CruiseTravel &cruises;


	Fixture()
	    : physics{Setup(world)}, lanes{Manifest::Space::LaneTravel::Attach(world, physics)},
	      cruises{Manifest::Space::CruiseTravel::Attach(world, physics)}
	{
		Jettison::Physics::ShapeDefinition hull;
		hull.halfExtents = {3.2f, 0.9f, 4.9f};
		physics.DefineShape("hull", hull);
		for (const Manifest::Space::StarSystem &system :
		     {AiTests::Halcyon(), AiTests::Vesper(), AiTests::Marrow()})
		{
			Manifest::Space::DefineStarSystem(physics, system);
			lanes.DefineStarSystem(system);
			cruises.DefineStarSystem(system);
		}
		lanes.SetGalaxy(galaxy);
	}


	static Jettison::Physics::PhysicsWorld &Setup(Jettison::Sim::SimWorld &world)
	{
		Jettison::Sim::RegisterTypes();
		world.RegisterComponent<Jettison::Sim::Transform>();
		world.RegisterComponent<Jettison::Sim::InFrame>();
		world.RegisterComponent<Jettison::Sim::ControlledBy>();
		return Jettison::Physics::PhysicsWorld::Attach(world);
	}


	// A ship at rest in the frame of a body of Halcyon, that far from it along the direction, with a
	// shuttle's drive.
	entt::entity Ship(std::string_view frame, const glm::dvec3 &offset)
	{
		entt::registry &registry = world.Registry();
		const entt::entity ship = registry.create();
		registry.emplace<Jettison::Sim::Transform>(
		    ship, Jettison::Sim::Transform{
		              Where(frame, world.Clock().Now()) + offset, glm::dquat{1.0, 0.0, 0.0, 0.0}});
		registry.emplace<Jettison::Sim::InFrame>(ship, kHalcyon);
		registry.emplace<Jettison::Physics::LocalFrame>(ship, std::string{frame});
		Jettison::Physics::Body body;
		body.kind = Jettison::Physics::BodyKind::Dynamic;
		body.shape = "hull";
		body.mass = 20000.0f;
		registry.emplace<Jettison::Physics::Body>(ship, body);
		registry.emplace<Jettison::Physics::Velocity>(ship);
		registry.emplace<Jettison::Physics::FlightControls>(ship);
		registry.emplace<Manifest::Space::CruiseDrive>(ship, kDrive);
		return ship;
	}


	static glm::dvec3 Where(std::string_view body, double time)
	{
		const Manifest::Space::StarSystem halcyon = AiTests::Halcyon();
		return Manifest::Space::EvaluateBody(
		    halcyon, static_cast<std::size_t>(halcyon.Find(body)), time);
	}


	void Run(std::uint64_t steps)
	{
		for (std::uint64_t step = 0; step < steps; ++step)
			world.Step();
	}


	template <typename T> std::vector<T> Events()
	{
		std::vector<T> found;
		for (const Jettison::Sim::SimEvent &event : world.Events().Take())
			if (const T *value = event.event.try_cast<T>())
				found.push_back(*value);
		return found;
	}


	// The cruise's refusal, from the step the command is applied in.
	Jettison::Sim::Reason Refusal(const Manifest::Space::Cruise &command)
	{
		Events<Manifest::Space::CruiseRefused>();
		world.Commands().Push(command);
		Run(1);
		const std::vector<Manifest::Space::CruiseRefused> refused =
		    Events<Manifest::Space::CruiseRefused>();
		REQUIRE(refused.size() == 1);
		CHECK(refused[0].ship == command.ship);
		CHECK(refused[0].body == command.body);
		return refused[0].reason;
	}
};


const Manifest::Space::Body &BodyOf(std::string_view name)
{
	static const Manifest::Space::StarSystem halcyon = AiTests::Halcyon();
	return halcyon.bodies[static_cast<std::size_t>(halcyon.Find(name))];
}


// The most a cruise's drift (Transit::Drift) accelerates it, which its drive's thrust does not include:
// six times the larger of the velocities it carries over the cruise's time.
double DriftAcceleration(const Manifest::Space::Cruising &cruising)
{
	const double seconds = static_cast<double>(cruising.arrivalStep - cruising.departureStep) * kStep;
	return 6.0 *
	       std::max(glm::length(cruising.departureVelocity), glm::length(cruising.arrivalVelocity)) /
	       seconds;
}


// Where a cruise's drift has it off its course that many steps after setting out.
glm::dvec3 DriftOf(const Manifest::Space::Cruising &cruising, std::uint64_t ending)
{
	return Transit::Drift(
	    cruising.departureVelocity, cruising.arrivalVelocity,
	    static_cast<double>(cruising.arrivalStep - cruising.departureStep) * kStep,
	    static_cast<double>(ending - cruising.departureStep) * kStep);
}


// A cruise to a body, for SettleCruise.
Manifest::Space::CruiseTarget ToBody(std::string body)
{
	Manifest::Space::CruiseTarget target;
	target.body = std::move(body);
	return target;
}


// The way a transform's nose (-Z) points.
glm::dvec3 Nose(const Jettison::Sim::Transform &transform)
{
	return transform.orientation * glm::dvec3{0.0, 0.0, -1.0};
}
} // namespace


TEST_CASE("Cruise: a drive's time rises as the distance's fourth root")
{
	CHECK(Manifest::Space::CruiseSeconds(kDrive, 1.0e8) == doctest::Approx(40.0));
	CHECK(Manifest::Space::CruiseSeconds(kDrive, 1.6e9) == doctest::Approx(80.0));
	CHECK(Manifest::Space::CruiseSeconds(kDrive, 0.0) == 0.0);

	// Off a station by its radius, off a body with gravity where it pulls at 1 m/s².
	CHECK(
	    Manifest::Space::CruiseTravel::ArrivalDistance(BodyOf("Ostra Highport")) ==
	    doctest::Approx(4075.0));
	CHECK(
	    Manifest::Space::CruiseTravel::ArrivalDistance(BodyOf("Pell")) == doctest::Approx(2.214688e6));
	CHECK(
	    Manifest::Space::CruiseTravel::ArrivalDistance(BodyOf("Ostra")) == doctest::Approx(1.996498e7));
}


TEST_CASE("Cruise: a drive with a profile takes the profile's time, and a bad profile names the drive")
{
	const Manifest::Space::CruiseDrive drive{.profile = kHard};
	for (const double metres : {0.0, 1.0e6, 3.93e8})
		CHECK(Manifest::Space::CruiseSeconds(drive, metres) == Transit::Seconds(kHard, metres));
	CHECK_NOTHROW(Manifest::Space::CheckCruiseDrive("hard", drive));
	CHECK_THROWS_WITH_AS(
	    Manifest::Space::CheckCruiseDrive(
	        "bad", {.profile = Transit::MotionProfile{0.0f, 60.0f, 0.0f}}),
	    doctest::Contains("Cruise drive 'bad' has a profile"), Jettison::Serialise::FormatError);
}


TEST_CASE("Cruise: a drive of no time, no reference or an exponent outside (0, 1] is refused")
{
	CHECK_NOTHROW(Manifest::Space::CheckCruiseDrive("shuttle", kDrive));
	CHECK_NOTHROW(Manifest::Space::CheckCruiseDrive("linear", {40.0f, 1.0e8, 1.0f, {}}));
	for (const Manifest::Space::CruiseDrive &drive :
	     {Manifest::Space::CruiseDrive{0.0f, 1.0e8, 0.25f, {}},
	      Manifest::Space::CruiseDrive{40.0f, 0.0, 0.25f, {}},
	      Manifest::Space::CruiseDrive{40.0f, 1.0e8, 0.0f, {}},
	      Manifest::Space::CruiseDrive{40.0f, 1.0e8, 1.5f, {}},
	      Manifest::Space::CruiseDrive{std::numeric_limits<float>::infinity(), 1.0e8, 0.25f, {}}})
		CHECK_THROWS_AS(
		    Manifest::Space::CheckCruiseDrive("bad", drive), Jettison::Serialise::FormatError);
}


TEST_CASE("Cruise: a ship crosses from Highport to Pell out of physics, and arrives at rest off it")
{
	Fixture fixture;
	entt::registry &registry = fixture.world.Registry();
	const entt::entity ship = fixture.Ship("Ostra Highport", {0.0, 0.0, 3000.0});
	fixture.Run(5);
	CHECK(fixture.physics.BodyCount(kHalcyon) == 1);
	fixture.Events<Manifest::Space::CruiseStarted>();

	const std::uint64_t departure = fixture.world.Clock().Step();
	fixture.world.Commands().Push(Manifest::Space::Cruise{{}, ship, "Pell"});
	fixture.Run(1);
	const std::vector<Manifest::Space::CruiseStarted> started =
	    fixture.Events<Manifest::Space::CruiseStarted>();
	REQUIRE(started.size() == 1);
	CHECK(started[0].ship == ship);
	CHECK(started[0].body == "Pell");

	// The time its drive takes over its course, to within the step it is rounded up to and what the
	// last round of the solve moved the course by.
	CHECK(started[0].metres > 3.6e8);
	CHECK(
	    std::abs(started[0].seconds - Manifest::Space::CruiseSeconds(kDrive, started[0].metres)) <
	    2.0 * kStep);
	const std::uint64_t arrival = started[0].arrivalStep;
	CHECK(arrival == departure + static_cast<std::uint64_t>(std::llround(started[0].seconds / kStep)));

	// Out of physics and its frame, and still in its system, placed along its course.
	const Manifest::Space::Cruising *cruising = registry.try_get<Manifest::Space::Cruising>(ship);
	REQUIRE(cruising);
	CHECK(cruising->target == "Pell");
	CHECK(cruising->frame == "Pell");
	CHECK(cruising->carrier == "Ostra");
	CHECK(cruising->departureStep == departure);
	CHECK(!registry.any_of<
	       Jettison::Physics::Body, Jettison::Physics::Velocity, Jettison::Physics::LocalFrame>(ship));
	CHECK(fixture.physics.BodyCount() == 0);
	CHECK(registry.get<Jettison::Sim::InFrame>(ship).frame == kHalcyon);

	// Clear of Ostra and Pell at every step, and closing on Pell, slowly at first.
	double nearestOstra = std::numeric_limits<double>::infinity();
	double firstSecond = 0.0;
	const glm::dvec3 setOut = registry.get<Jettison::Sim::Transform>(ship).position -
	                          Fixture::Where("Ostra Highport", fixture.world.Clock().Now());
	while (fixture.world.Clock().Step() + 1 < arrival)
	{
		fixture.Run(1);
		const double now = fixture.world.Clock().Now();
		const glm::dvec3 at = registry.get<Jettison::Sim::Transform>(ship).position;
		nearestOstra = std::min(nearestOstra, glm::distance(at, Fixture::Where("Ostra", now)));
		CHECK(glm::distance(at, Fixture::Where("Pell", now)) > BodyOf("Pell").radius);
		if (fixture.world.Clock().Step() == departure + 61)
			firstSecond = glm::length(at - Fixture::Where("Ostra Highport", now) - setOut);
	}
	MESSAGE(
	    "Highport to Pell: " << started[0].metres / 1000.0 << " km in " << started[0].seconds << " s, "
	                         << firstSecond << " m out in the first second, nearest Ostra "
	                         << (nearestOstra - BodyOf("Ostra").radius) / 1000.0 << " km up");
	CHECK(nearestOstra > BodyOf("Ostra").radius);
	CHECK(firstSecond > 0.0);
	CHECK(firstSecond < 20000.0);
	CHECK(registry.all_of<Manifest::Space::Cruising>(ship));
	CHECK(fixture.Events<Manifest::Space::CruiseEnded>().empty());

	// The step that ends the cruise brings it out, facing Pell, at rest in its frame, its body back.
	fixture.Run(1);
	CHECK(fixture.world.Clock().Step() == arrival);
	const std::vector<Manifest::Space::CruiseEnded> ended =
	    fixture.Events<Manifest::Space::CruiseEnded>();
	REQUIRE(ended.size() == 1);
	CHECK(ended[0].ship == ship);
	CHECK(ended[0].body == "Pell");
	CHECK(!registry.all_of<Manifest::Space::Cruising>(ship));
	CHECK(registry.get<Jettison::Physics::LocalFrame>(ship).body == "Pell");
	CHECK(registry.get<Jettison::Physics::Velocity>(ship) == Jettison::Physics::Velocity{});
	const Jettison::Sim::Transform arrived = registry.get<Jettison::Sim::Transform>(ship);
	const glm::dvec3 pell = Fixture::Where("Pell", fixture.world.Clock().Now());
	CHECK(
	    glm::distance(arrived.position, pell) ==
	    doctest::Approx(Manifest::Space::CruiseTravel::ArrivalDistance(BodyOf("Pell")))
	        .epsilon(1.0e-9));
	CHECK(glm::dot(Nose(arrived), glm::normalize(pell - arrived.position)) > 0.999999);

	// Physics makes its body again in the next step, in Pell's frame, where it is all but still.
	fixture.Run(1);
	CHECK(fixture.physics.BodyCount(kHalcyon) == 1);
	CHECK(fixture.physics.FrameCount(kHalcyon) == 1);
	CHECK(glm::length(registry.get<Jettison::Physics::Velocity>(ship).linear) < 0.1f);

	// And back to the gate, which keeps station by Highport, in whose frame it arrives.
	fixture.world.Commands().Push(Manifest::Space::Cruise{{}, ship, "Halcyon Gate"});
	fixture.Run(1);
	REQUIRE(registry.all_of<Manifest::Space::Cruising>(ship));
	CHECK(registry.get<Manifest::Space::Cruising>(ship).frame == "Ostra Highport");
	fixture.Run(
	    registry.get<Manifest::Space::Cruising>(ship).arrivalStep - fixture.world.Clock().Step());
	CHECK(!registry.all_of<Manifest::Space::Cruising>(ship));
	CHECK(registry.get<Jettison::Physics::LocalFrame>(ship).body == "Ostra Highport");

	// To the millimetre: a place 1.5 x 10^11 m from the star is held to about 30 µm.
	CHECK(
	    std::abs(
	        glm::distance(
	            registry.get<Jettison::Sim::Transform>(ship).position,
	            Fixture::Where("Halcyon Gate", fixture.world.Clock().Now())) -
	        Manifest::Space::CruiseTravel::ArrivalDistance(BodyOf("Halcyon Gate"))) < 0.001);
}


TEST_CASE("Cruise: a ship come to a gate by a station is cleared there and crosses it")
{
	Fixture fixture;
	entt::registry &registry = fixture.world.Registry();
	Manifest::Space::Gates &gates =
	    Manifest::Space::Gates::Attach(fixture.world, fixture.physics, fixture.lanes);
	Jettison::Ai::Steering::Attach(
	    fixture.world, fixture.physics, Jettison::Spatial::FrameIndices::Attach(fixture.world));
	for (const Manifest::Space::StarSystem &system : {AiTests::Halcyon(), AiTests::Vesper()})
		gates.DefineStarSystem(system);
	gates.MakeGates(fixture.world, kHalcyon);
	const entt::entity gate = Manifest::Space::Gates::FindGate(registry, kHalcyon, "Halcyon Gate");
	REQUIRE(gate != entt::null);

	const entt::entity ship = fixture.Ship("Pell", {0.0, 0.0, 4.0e6});
	registry.emplace<Jettison::Physics::Handling>(ship);
	registry.emplace<Jettison::Ai::Steered>(ship);
	fixture.world.Commands().Push(Manifest::Space::Cruise{{}, ship, "Halcyon Gate"});
	fixture.Run(1);
	REQUIRE(registry.all_of<Manifest::Space::Cruising>(ship));
	fixture.Run(
	    registry.get<Manifest::Space::Cruising>(ship).arrivalStep - fixture.world.Clock().Step());

	// Cleared where it came out, and steered through the ring.
	fixture.world.Commands().Push(Manifest::Space::RequestTransit{{}, ship, gate});
	Jettison::Ai::Destination ring;
	ring.entity = gate;
	fixture.world.Commands().Push(Jettison::Ai::SetDestination{{}, ship, std::move(ring)});
	fixture.Run(1);
	REQUIRE(registry.all_of<Manifest::Space::Transit>(ship));
	CHECK(registry.get<Manifest::Space::Transit>(ship).held);
	for (int step = 0; step < 120 * 60 && !registry.all_of<Manifest::Space::OnLane>(ship); ++step)
		fixture.Run(1);
	REQUIRE(registry.all_of<Manifest::Space::OnLane>(ship));
	fixture.Run(registry.get<Manifest::Space::OnLane>(ship).arrivalStep - fixture.world.Clock().Step());
	CHECK_FALSE(registry.all_of<Manifest::Space::OnLane>(ship));
	CHECK(registry.get<Jettison::Sim::InFrame>(ship).frame == Jettison::Sim::FrameId("Vesper"));
}


TEST_CASE("Cruise: ships that arrive together at one body come out clear of each other")
{
	Fixture fixture;
	entt::registry &registry = fixture.world.Registry();

	// Two that set out a few metres apart, and one that has been waiting where they would come out.
	const entt::entity first = fixture.Ship("Ostra Highport", {0.0, 0.0, 3000.0});
	const entt::entity second = fixture.Ship("Ostra Highport", {4.0, 0.0, 3000.0});
	fixture.Run(5);
	fixture.world.Commands().Push(Manifest::Space::Cruise{{}, first, "Pell"});
	fixture.world.Commands().Push(Manifest::Space::Cruise{{}, second, "Pell"});
	fixture.Run(1);
	REQUIRE(registry.all_of<Manifest::Space::Cruising>(first));
	REQUIRE(registry.all_of<Manifest::Space::Cruising>(second));
	const std::uint64_t arrival = std::max(
	    registry.get<Manifest::Space::Cruising>(first).arrivalStep,
	    registry.get<Manifest::Space::Cruising>(second).arrivalStep);
	fixture.Run(arrival - fixture.world.Clock().Step());
	REQUIRE(!registry.all_of<Manifest::Space::Cruising>(first));
	REQUIRE(!registry.all_of<Manifest::Space::Cruising>(second));

	const double hull = fixture.physics.ShapeRadius("hull");
	const glm::dvec3 firstAt = registry.get<Jettison::Sim::Transform>(first).position;
	const glm::dvec3 secondAt = registry.get<Jettison::Sim::Transform>(second).position;
	const double apart = glm::distance(firstAt, secondAt) - 2.0 * hull;
	MESSAGE("Arrived " << apart << " m between hulls");
	CHECK(apart >= Manifest::Space::LaneTravel::kArrivalClearance);

	// Not further than the first ring, a hull's breadth and the clearance out, and the few metres
	// the two courses differ by.
	CHECK(
	    glm::distance(firstAt, secondAt) <=
	    2.0 * hull + Manifest::Space::LaneTravel::kArrivalClearance + 10.0);
	const glm::dvec3 pell = Fixture::Where("Pell", fixture.world.Clock().Now());
	for (const glm::dvec3 &at : {firstAt, secondAt})
		CHECK(
		    std::abs(
		        glm::distance(at, pell) -
		        Manifest::Space::CruiseTravel::ArrivalDistance(BodyOf("Pell"))) <
		    2.0 * hull + Manifest::Space::LaneTravel::kArrivalClearance);
}


TEST_CASE("Cruise: a course goes round the planet between a ship and its target")
{
	Fixture fixture;
	entt::registry &registry = fixture.world.Registry();

	// In Ostra's frame, three of its radii out on the far side from Pell.
	const glm::dvec3 away = glm::normalize(Fixture::Where("Ostra", 0.0) - Fixture::Where("Pell", 0.0));
	const entt::entity ship = fixture.Ship("Ostra", away * 2.0e7);
	fixture.world.Commands().Push(Manifest::Space::Cruise{{}, ship, "Pell"});
	fixture.Run(1);
	const Manifest::Space::Cruising *cruising = registry.try_get<Manifest::Space::Cruising>(ship);
	REQUIRE(cruising);
	CHECK(cruising->carrier == "Ostra");
	CHECK(cruising->course.size() > 2);
	const std::size_t cruisingPoints = cruising->course.size();

	// Bent round Ostra (L37): no two legs meet at more than a few degrees, though the course turns
	// well past them all told.
	const auto angle = [](const glm::dvec3 &a, const glm::dvec3 &b)
	{ return std::acos(std::clamp(glm::dot(glm::normalize(a), glm::normalize(b)), -1.0, 1.0)); };
	double sharpest = 0.0;
	std::vector<glm::dvec3> legs;
	for (std::size_t point = 1; point < cruising->course.size(); ++point)
		if (const glm::dvec3 leg = cruising->course[point] - cruising->course[point - 1];
		    glm::length(leg) > 0.0)
			legs.push_back(leg);
	for (std::size_t leg = 1; leg < legs.size(); ++leg)
		sharpest = std::max(sharpest, angle(legs[leg - 1], legs[leg]));
	const double turned = angle(legs.front(), legs.back());
	MESSAGE(
	    "Round Ostra: turns " << glm::degrees(turned) << "°, no turn sharper than "
	                          << glm::degrees(sharpest) << "°");
	CHECK(turned > glm::radians(20.0));
	CHECK(sharpest < glm::radians(10.0));

	// Ostra carries the course, so its clearance holds at every step; and the ship's nose turns a few
	// degrees at a time, not all at once at a waypoint.
	double nearest = std::numeric_limits<double>::infinity();
	double swing = 0.0;
	const std::uint64_t arrival = cruising->arrivalStep;
	while (fixture.world.Clock().Step() + 1 < arrival)
	{
		const glm::dvec3 nose = Nose(registry.get<Jettison::Sim::Transform>(ship));
		fixture.Run(1);
		swing = std::max(swing, angle(nose, Nose(registry.get<Jettison::Sim::Transform>(ship))));
		nearest = std::min(
		    nearest, glm::distance(
		                 registry.get<Jettison::Sim::Transform>(ship).position,
		                 Fixture::Where("Ostra", fixture.world.Clock().Now())));
	}
	MESSAGE(
	    "Round Ostra to Pell: " << cruisingPoints << " points, "
	                            << (nearest - BodyOf("Ostra").radius) / 1000.0 << " km up at nearest");
	CHECK(nearest > BodyOf("Ostra").radius + Manifest::Space::CruiseTravel::kCourseClearance - 1.0);
	CHECK(swing < glm::radians(10.0));
	fixture.Run(1);
	CHECK(registry.get<Jettison::Physics::LocalFrame>(ship).body == "Pell");
}


TEST_CASE("Cruise: off a planet where its pull is one its assist holds against")
{
	Fixture fixture;
	entt::registry &registry = fixture.world.Registry();

	// From Pell: Highport, in low orbit, is already where a cruise to Ostra would arrive.
	const entt::entity ship = fixture.Ship("Pell", {0.0, 3.0e6, 0.0});
	registry.emplace<Jettison::Physics::Handling>(ship);
	fixture.world.Commands().Push(Manifest::Space::Cruise{{}, ship, "Ostra"});
	fixture.Run(1);
	REQUIRE(registry.all_of<Manifest::Space::Cruising>(ship));
	fixture.Run(
	    registry.get<Manifest::Space::Cruising>(ship).arrivalStep - fixture.world.Clock().Step());
	REQUIRE(registry.get<Jettison::Physics::LocalFrame>(ship).body == "Ostra");
	const glm::dvec3 arrived = registry.get<Jettison::Sim::Transform>(ship).position -
	                           Fixture::Where("Ostra", fixture.world.Clock().Now());
	CHECK(glm::length(arrived) == doctest::Approx(1.996498e7));

	// A minute later, held by the assist against Ostra's 1 m/s², it has hardly moved in its frame.
	fixture.Run(3600);
	const glm::dvec3 held = registry.get<Jettison::Sim::Transform>(ship).position -
	                        Fixture::Where("Ostra", fixture.world.Clock().Now());
	MESSAGE("Off Ostra, a minute after arriving: " << glm::distance(held, arrived) << " m from it");
	CHECK(glm::distance(held, arrived) < 5.0);
}


TEST_CASE("Cruise: to the star, a system's breadth, carried by nothing that moves")
{
	Fixture fixture;
	entt::registry &registry = fixture.world.Registry();
	const entt::entity ship = fixture.Ship("Ostra Highport", {0.0, 3000.0, 0.0});
	fixture.world.Commands().Push(Manifest::Space::Cruise{{}, ship, "Halcyon"});
	fixture.Run(1);
	const Manifest::Space::Cruising *cruising = registry.try_get<Manifest::Space::Cruising>(ship);
	REQUIRE(cruising);
	CHECK(cruising->carrier == "Halcyon");

	// A few minutes for a hundred and fifty million kilometres.
	const double seconds = static_cast<double>(cruising->arrivalStep - cruising->departureStep) * kStep;
	MESSAGE("Highport to Halcyon: " << seconds << " s");
	CHECK(seconds > 200.0);
	CHECK(seconds < 300.0);
	fixture.Run(cruising->arrivalStep - fixture.world.Clock().Step());
	CHECK(registry.get<Jettison::Physics::LocalFrame>(ship).body == "Halcyon");
	CHECK(
	    glm::length(registry.get<Jettison::Sim::Transform>(ship).position) ==
	    doctest::Approx(Manifest::Space::CruiseTravel::ArrivalDistance(BodyOf("Halcyon")))
	        .epsilon(1.0e-9));
}


TEST_CASE("Cruise: refused, with its reason")
{
	Fixture fixture;
	entt::registry &registry = fixture.world.Registry();
	const entt::entity ship = fixture.Ship("Ostra Highport", {0.0, 0.0, 3000.0});
	const auto reason =
	    [](Manifest::Space::Reason reason, std::vector<Jettison::Sim::ReasonArgument> arguments = {})
	{ return Jettison::Sim::MakeReason(reason, std::move(arguments)); };
	const auto identifier = [](std::string name)
	{ return Jettison::Sim::ReasonArgument::Identifier(std::move(name)); };

	CHECK(
	    fixture.Refusal({{}, entt::entity{999}, "Pell"}) ==
	    reason(Manifest::Space::Reason::NoSuchEntity));
	CHECK(
	    fixture.Refusal({{}, ship, "Corva"}) ==
	    reason(Manifest::Space::Reason::NoSuchBody, {identifier("Halcyon"), identifier("Corva")}));

	// Commanded by a player, from another.
	const Jettison::Sim::Controller player{Jettison::Sim::ControllerKind::Player, 0};
	registry.emplace<Jettison::Sim::ControlledBy>(ship, player);
	CHECK(
	    fixture.Refusal({{Jettison::Sim::ControllerKind::Player, 1}, ship, "Pell"}) ==
	    reason(Manifest::Space::Reason::NotController));

	// Within a station's reach, so docking stays in physics.
	const entt::entity docking = fixture.Ship("Ostra Highport", {0.0, 0.0, 1500.0});
	CHECK(
	    fixture.Refusal({{}, docking, "Pell"}) ==
	    reason(Manifest::Space::Reason::NearStation, {identifier("Ostra Highport")}));

	// Without a drive, and held on rails.
	registry.remove<Manifest::Space::CruiseDrive>(docking);
	registry.get<Jettison::Sim::Transform>(docking).position += glm::dvec3{0.0, 0.0, 2000.0};
	CHECK(fixture.Refusal({{}, docking, "Pell"}) == reason(Manifest::Space::Reason::CannotCruise));
	registry.emplace<Manifest::Space::CruiseDrive>(docking, kDrive);
	registry.emplace<Jettison::Physics::OnRails>(docking, Jettison::Physics::OnRails{"Ostra Highport"});
	CHECK(fixture.Refusal({{}, docking, "Pell"}) == reason(Manifest::Space::Reason::CannotCruise));

	// Already where a cruise would bring it.
	const entt::entity near = fixture.Ship("Pell", {0.0, 2.0e6, 0.0});
	CHECK(
	    fixture.Refusal({{}, near, "Pell"}) ==
	    reason(Manifest::Space::Reason::AlreadyThere, {identifier("Pell")}));

	// Cruising, a second cruise and a lane are refused.
	fixture.world.Commands().Push(Manifest::Space::Cruise{player, ship, "Pell"});
	fixture.Run(1);
	REQUIRE(registry.all_of<Manifest::Space::Cruising>(ship));
	CHECK(
	    fixture.Refusal({player, ship, "Halcyon"}) == reason(Manifest::Space::Reason::AlreadyCruising));
	fixture.Events<Manifest::Space::LaneRefused>();
	fixture.world.Commands().Push(Manifest::Space::EnterLane{{}, ship, "Halcyon Gate"});
	fixture.Run(1);
	const std::vector<Manifest::Space::LaneRefused> lane =
	    fixture.Events<Manifest::Space::LaneRefused>();
	REQUIRE(lane.size() == 1);
	CHECK(lane[0].reason == reason(Manifest::Space::Reason::AlreadyCruising));
	CHECK(registry.all_of<Manifest::Space::Cruising>(ship));
}


TEST_CASE(
    "Cruise: a ship within a station's reach is given the flight out of it, from where it cruises")
{
	Fixture fixture;
	entt::registry &registry = fixture.world.Registry();
	Jettison::Physics::ShapeDefinition hub;
	hub.halfExtents = {40.0f, 20.0f, 40.0f};
	fixture.physics.DefineShape("hub", hub);
	const entt::entity station = registry.create();
	registry.emplace<Jettison::Sim::Transform>(
	    station,
	    Jettison::Sim::Transform{Fixture::Where("Ostra Highport", fixture.world.Clock().Now())});
	registry.emplace<Jettison::Sim::InFrame>(station, kHalcyon);
	registry.emplace<Jettison::Physics::OnRails>(station, Jettison::Physics::OnRails{"Ostra Highport"});
	registry.emplace<Jettison::Physics::Body>(
	    station, Jettison::Physics::Body{Jettison::Physics::BodyKind::Kinematic, "hub"});
	const Manifest::Space::StarSystem halcyon = AiTests::Halcyon();

	// Beyond Pell from the station, so the way out runs through the hub and goes round it.
	const glm::dvec3 toPell =
	    glm::normalize(Fixture::Where("Pell", 0.0) - Fixture::Where("Ostra Highport", 0.0));
	const entt::entity ship = fixture.Ship("Ostra Highport", -toPell * 200.0);
	const std::optional<Jettison::Ai::Destination> flight =
	    Manifest::Space::ClearOf(fixture.world, fixture.physics, halcyon, ship, station, "Pell");
	REQUIRE(flight);
	CHECK_FALSE(flight->waypoints.empty());
	const glm::dvec3 origin = fixture.physics.FrameOrigin(kHalcyon, "Ostra Highport", 0.0);
	const glm::dvec3 end = origin + flight->offset;
	const double reach = BodyOf("Ostra Highport").radius + Manifest::Space::CruiseTravel::kStationReach;
	CHECK(
	    glm::distance(end, Fixture::Where("Ostra Highport", 0.0)) ==
	    doctest::Approx(reach + Manifest::Space::kReachMargin));
	CHECK(glm::dot(end - Fixture::Where("Ostra Highport", 0.0), toPell) > 0.0);

	// Each waypoint is clear of the hub's sphere.
	for (const glm::dvec3 &waypoint : flight->waypoints)
		CHECK(
		    glm::distance(origin + waypoint, Fixture::Where("Ostra Highport", 0.0)) >
		    fixture.physics.ShapeRadius("hub"));

	// Where the flight ends, the cruise is accepted; outside the reach, there is no flight to take.
	const std::vector<glm::dvec3> bodies =
	    Manifest::Space::EvaluateSystem(halcyon, fixture.world.Clock().Now());
	const auto highport = static_cast<std::size_t>(halcyon.Find("Ostra Highport"));
	CHECK(
	    Manifest::Space::WithinReach(
	        halcyon, bodies, highport, registry.get<Jettison::Sim::Transform>(ship).position));
	CHECK_FALSE(Manifest::Space::WithinReach(halcyon, bodies, highport, end));
	registry.get<Jettison::Sim::Transform>(ship).position = end;
	CHECK_FALSE(
	    Manifest::Space::ClearOf(fixture.world, fixture.physics, halcyon, ship, station, "Pell"));
	fixture.world.Commands().Push(Manifest::Space::Cruise{{}, ship, "Pell"});
	fixture.Run(1);
	CHECK(registry.all_of<Manifest::Space::Cruising>(ship));

	// Nor for a body the system does not have, or a ship in no frame.
	const entt::entity other = fixture.Ship("Ostra Highport", {0.0, 0.0, 500.0});
	CHECK_FALSE(
	    Manifest::Space::ClearOf(fixture.world, fixture.physics, halcyon, other, station, "Corva"));
	registry.remove<Jettison::Physics::LocalFrame>(other);
	CHECK_FALSE(
	    Manifest::Space::ClearOf(fixture.world, fixture.physics, halcyon, other, station, "Pell"));
}


// A game's system after physics, as Manifest's travel is, sees every Transform placed for the step's
// end; a station's frame moves with its planet by far more than the reach's margin in a step.
TEST_CASE("Cruise: after physics in a step, a station's reach is measured where physics placed it")
{
	Fixture fixture;
	entt::registry &registry = fixture.world.Registry();
	Jettison::Physics::ShapeDefinition hub;
	hub.halfExtents = {40.0f, 20.0f, 40.0f};
	fixture.physics.DefineShape("hub", hub);
	const entt::entity station = registry.create();
	registry.emplace<Jettison::Sim::Transform>(
	    station,
	    Jettison::Sim::Transform{Fixture::Where("Ostra Highport", fixture.world.Clock().Now())});
	registry.emplace<Jettison::Sim::InFrame>(station, kHalcyon);
	registry.emplace<Jettison::Physics::OnRails>(station, Jettison::Physics::OnRails{"Ostra Highport"});
	registry.emplace<Jettison::Physics::Body>(
	    station, Jettison::Physics::Body{Jettison::Physics::BodyKind::Kinematic, "hub"});
	const entt::entity ship = fixture.Ship("Ostra Highport", {0.0, 0.0, 500.0});
	const Manifest::Space::StarSystem halcyon = AiTests::Halcyon();
	const double reach = BodyOf("Ostra Highport").radius + Manifest::Space::CruiseTravel::kStationReach;
	constexpr double kOutside = 10.0;

	bool checked = false;
	bool cleared = false;
	bool cruising = false;
	double moved = 0.0;
	fixture.world.RegisterSystem(
	    {"test.after_physics",
	     Jettison::Ecs::TickPhase::Simulation,
	     Jettison::Ecs::Access::Of<
	         Jettison::Sim::Transform, Jettison::Sim::InFrame, Jettison::Physics::OnRails,
	         Jettison::Physics::Body, Jettison::Physics::LocalFrame, Manifest::Space::CruiseDrive>()
	         .Writing<
	             Jettison::Sim::Transform, Manifest::Space::Cruising, Jettison::Physics::Body,
	             Jettison::Physics::LocalFrame, Jettison::Physics::Velocity,
	             Jettison::Physics::FlightControls>(),
	     {std::string{Jettison::Physics::PhysicsWorld::kSystemName}},
	     [&](entt::registry &, double)
	     {
		     if (checked)
			     return;
		     checked = true;

		     // Just outside the reach of the station as placed, behind it as it goes.
		     const double now = fixture.world.Clock().Now();
		     const glm::dvec3 placed = registry.get<const Jettison::Sim::Transform>(station).position;
		     moved = glm::distance(placed, Fixture::Where("Ostra Highport", now));
		     const glm::dvec3 going = glm::normalize(placed - Fixture::Where("Ostra Highport", now));
		     registry.get<Jettison::Sim::Transform>(ship).position =
		         placed - (going * (reach + kOutside));
		     cleared = !Manifest::Space::ClearOf(
		         fixture.world, fixture.physics, halcyon, ship, station, "Pell");
		     fixture.world.Apply(Manifest::Space::Cruise{{}, ship, "Pell"});
		     cruising = registry.all_of<Manifest::Space::Cruising>(ship);
	     }});
	fixture.Run(1);
	REQUIRE(checked);
	REQUIRE(fixture.physics.PlacedAt());
	CHECK(*fixture.physics.PlacedAt() == doctest::Approx(kStep));

	// Measured at the clock's Now, it would be inside by all but the margin.
	CHECK(moved > 10.0 * kOutside);
	CHECK(cleared);
	CHECK(cruising);
}


TEST_CASE("Cruise: sent after the cruise's system, a ship sets out from the step physics placed it for")
{
	// Sent in a step as a journey sends it, by a system after the cruise's; one world then stepped on,
	// and the other fast-forwarded from that step's end.
	constexpr std::uint64_t kSent = 5;
	Fixture stepped;
	Fixture forwarded;
	entt::entity ship = entt::null;
	for (Fixture *fixture : {&stepped, &forwarded})
	{
		ship = fixture->Ship("Ostra Highport", {0.0, 0.0, 3000.0});
		fixture->world.Registry().replace<Manifest::Space::CruiseDrive>(
		    ship, Manifest::Space::CruiseDrive{.profile = kHard});
		Jettison::Sim::SimWorld &world = fixture->world;
		world.RegisterSystem(
		    {"test.after_cruise",
		     Jettison::Ecs::TickPhase::Simulation,
		     Jettison::Ecs::Access::Of<
		         Jettison::Sim::Transform, Jettison::Sim::InFrame, Jettison::Physics::OnRails,
		         Jettison::Physics::Body, Jettison::Physics::LocalFrame, Manifest::Space::CruiseDrive>()
		         .Writing<
		             Jettison::Sim::Transform, Manifest::Space::Cruising, Manifest::Space::CameOut,
		             Jettison::Physics::Body, Jettison::Physics::LocalFrame,
		             Jettison::Physics::Velocity, Jettison::Physics::FlightControls>(),
		     {std::string{Manifest::Space::CruiseTravel::kSystemName}},
		     [&world, ship](entt::registry &, double)
		     {
			     if (world.Clock().Step() == kSent)
				     world.Apply(Manifest::Space::Cruise{{}, ship, "Pell"});
		     }},
		    {.next = [](const Jettison::Sim::SimWorld &target)
		     {
			     return target.Clock().Step() <= kSent ? kSent
			                                           : std::numeric_limits<std::uint64_t>::max();
		     }});
		fixture->Run(kSent + 1);
	}
	entt::registry &registry = stepped.world.Registry();
	REQUIRE(registry.all_of<Manifest::Space::Cruising>(ship));
	const Manifest::Space::Cruising cruising = registry.get<Manifest::Space::Cruising>(ship);

	// Its course and its steps count from the step physics placed it for, the one the clock now reads.
	CHECK(cruising.departureStep == stepped.world.Clock().Step());
	const auto relative = [&]
	{
		return registry.get<Jettison::Sim::Transform>(ship).position -
		       (cruising.carrier.empty()
		            ? glm::dvec3{0.0}
		            : Fixture::Where(cruising.carrier, stepped.world.Clock().Now()));
	};
	const glm::dvec3 launched = relative();
	CHECK(glm::distance(launched, cruising.course.front()) < 1.0e-3);

	// Its first step out covers a step of its departure velocity, not two.
	stepped.Run(1);
	const glm::dvec3 moved = relative() - launched;
	const glm::dvec3 aStep = cruising.departureVelocity * kStep;
	MESSAGE(
	    "The first step moved it " << glm::length(moved) << " m, its departure velocity "
	                               << glm::length(aStep) << " m a step");
	REQUIRE(glm::length(aStep) > 1.0);
	CHECK(glm::length(moved - aStep) < 0.1 * glm::length(aStep));

	// Fast-forwarded from that step's end, a world is as stepping leaves it.
	const std::uint64_t until = stepped.world.Clock().Step() + 600;
	while (forwarded.world.Clock().Step() < until)
	{
		forwarded.world.FastForward(until);
		while (stepped.world.Clock().Step() < forwarded.world.Clock().Step())
			stepped.world.Step();
		REQUIRE(forwarded.world.Save() == stepped.world.Save());
	}
}


TEST_CASE(
    "Cruise: a steered ship gives up its destination and controls with it, a piloted one keeps them")
{
	Fixture fixture;
	entt::registry &registry = fixture.world.Registry();
	const entt::entity steered = fixture.Ship("Ostra Highport", {0.0, 0.0, 3000.0});
	const entt::entity piloted = fixture.Ship("Ostra Highport", {0.0, 0.0, -3000.0});

	// What steering last demanded of one, and a pilot of the other.
	registry.emplace<Jettison::Ai::Destination>(steered);
	const Jettison::Physics::FlightControls demand{{0.0f, 0.0f, -0.6f}, {}, true, entt::null};
	registry.replace<Jettison::Physics::FlightControls>(steered, demand);
	registry.replace<Jettison::Physics::FlightControls>(piloted, demand);
	fixture.world.Commands().Push(Manifest::Space::Cruise{{}, steered, "Pell"});
	fixture.world.Commands().Push(Manifest::Space::Cruise{{}, piloted, "Pell"});
	fixture.Run(1);
	REQUIRE(registry.all_of<Manifest::Space::Cruising>(steered));
	CHECK_FALSE(registry.all_of<Jettison::Ai::Destination>(steered));
	CHECK(
	    registry.get<Jettison::Physics::FlightControls>(steered) ==
	    Jettison::Physics::FlightControls{});
	CHECK(registry.get<Jettison::Physics::FlightControls>(piloted) == demand);

	// And so it comes out: let go, taken against nothing.
	while (registry.all_of<Manifest::Space::Cruising>(steered))
		fixture.Run(1);
	CHECK(
	    registry.get<Jettison::Physics::FlightControls>(steered) ==
	    Jettison::Physics::FlightControls{});
}


TEST_CASE("Cruise: on a profile, a ship covers its course as the profile does, never past its boost")
{
	Fixture fixture;
	entt::registry &registry = fixture.world.Registry();
	const entt::entity ship = fixture.Ship("Ostra Highport", {0.0, 0.0, 3000.0});
	const Manifest::Space::CruiseDrive drive{.profile = kHard};
	registry.replace<Manifest::Space::CruiseDrive>(ship, drive);
	fixture.Run(5);
	fixture.Events<Manifest::Space::CruiseStarted>();
	const std::uint64_t departure = fixture.world.Clock().Step();
	fixture.world.Commands().Push(Manifest::Space::Cruise{{}, ship, "Pell"});
	fixture.Run(1);
	const std::vector<Manifest::Space::CruiseStarted> started =
	    fixture.Events<Manifest::Space::CruiseStarted>();
	REQUIRE(started.size() == 1);
	const Manifest::Space::Cruising cruising = registry.get<Manifest::Space::Cruising>(ship);
	REQUIRE(cruising.course.size() == 2);
	CHECK(cruising.profile == kHard);

	// Time enough for the course, and within a few steps of the least.
	const double least = Manifest::Space::CruiseSeconds(drive, started[0].metres);
	CHECK(started[0].seconds >= least);
	CHECK(started[0].seconds < least + (4.0 * kStep));

	// Along a straight course from the carrier's point of view: no step accelerates past the boost,
	// and the boost and the sustained rate are both reached.
	const auto relative = [&]
	{
		return registry.get<Jettison::Sim::Transform>(ship).position -
		       Fixture::Where("Ostra", fixture.world.Clock().Now());
	};
	std::vector<glm::dvec3> places{cruising.course.front(), relative()};
	double hardest = 0.0;
	double quarter = 0.0;
	const std::uint64_t quarterway = departure + ((started[0].arrivalStep - departure) / 4);
	while (fixture.world.Clock().Step() + 1 < started[0].arrivalStep)
	{
		fixture.Run(1);
		places.push_back(relative());
		const std::size_t last = places.size() - 1;
		const double acceleration =
		    glm::length(places[last] - (2.0 * places[last - 1]) + places[last - 2]) / (kStep * kStep);
		hardest = std::max(hardest, acceleration);
		if (fixture.world.Clock().Step() == quarterway)
			quarter = acceleration;
	}
	MESSAGE(
	    "Highport to Pell on a profile: " << started[0].metres / 1000.0 << " km in "
	                                      << started[0].seconds << " s, hardest " << hardest
	                                      << " m/s², a quarter in " << quarter << " m/s²");
	// Its drift off the course, which carries the rest of Highport's velocity and Pell's (L37),
	// accelerates it a little more than its thrust; a step short of the end it is moving as Pell does.
	CHECK(hardest <= (double{kHard.boostAcceleration} * 1.001) + DriftAcceleration(cruising));
	CHECK(hardest > double{kHard.boostAcceleration} * 0.99);
	CHECK(quarter == doctest::Approx(double{kHard.sustainedAcceleration}).epsilon(0.01));
	CHECK(
	    glm::distance(places.back(), cruising.course.back()) <
	    10.0 + (glm::length(cruising.arrivalVelocity) * kStep));

	fixture.Run(1);
	CHECK(registry.get<Jettison::Physics::LocalFrame>(ship).body == "Pell");
	CHECK(registry.get<Jettison::Physics::Velocity>(ship) == Jettison::Physics::Velocity{});
}


TEST_CASE("Cruise: a drive's clearance is crossed on thrusters at each end, from rest to rest")
{
	const Manifest::Space::CruiseDrive drive{
	    .profile = kHard,
	    .departureClearance = 1.0e6,
	    .arrivalClearance = 1.0e6,
	    .crossingAcceleration = 15.0f};
	const Transit::MotionProfile thrusters{15.0f, 0.0f, 15.0f};
	CHECK(
	    Manifest::Space::CruiseSeconds(drive, 3.93e8) ==
	    doctest::Approx(
	        (2.0 * Transit::Seconds(thrusters, 1.0e6)) + Transit::Seconds(kHard, 3.93e8 - 2.0e6)));

	// A cruise shorter than both crossings is thrusters all the way.
	CHECK(
	    Manifest::Space::CruiseSeconds(drive, 1.0e6) ==
	    doctest::Approx(2.0 * Transit::Seconds(thrusters, 5.0e5)));
	CHECK_NOTHROW(Manifest::Space::CheckCruiseDrive("crossing", drive));
	for (const Manifest::Space::CruiseDrive &bad :
	     {Manifest::Space::CruiseDrive{.profile = kHard, .departureClearance = -1.0},
	      Manifest::Space::CruiseDrive{.profile = kHard, .arrivalClearance = 1.0e6}})
		CHECK_THROWS_WITH_AS(
		    Manifest::Space::CheckCruiseDrive("bad", bad),
		    doctest::Contains("Cruise drive 'bad' has a clearance"), Serialise::FormatError);
}


TEST_CASE("Cruise: a ship crosses its drive's clearance at its thrusters' acceleration, then drives")
{
	Fixture fixture;
	entt::registry &registry = fixture.world.Registry();
	const entt::entity ship = fixture.Ship("Ostra Highport", {0.0, 0.0, 3000.0});
	const Manifest::Space::CruiseDrive drive{
	    .profile = kHard,
	    .departureClearance = 1.0e6,
	    .arrivalClearance = 1.0e6,
	    .crossingAcceleration = 15.0f};
	registry.replace<Manifest::Space::CruiseDrive>(ship, drive);
	fixture.Run(5);
	fixture.Events<Manifest::Space::CruiseStarted>();
	fixture.world.Commands().Push(Manifest::Space::Cruise{{}, ship, "Pell"});
	fixture.Run(1);
	const std::vector<Manifest::Space::CruiseStarted> started =
	    fixture.Events<Manifest::Space::CruiseStarted>();
	REQUIRE(started.size() == 1);
	const Manifest::Space::Cruising cruising = registry.get<Manifest::Space::Cruising>(ship);
	CHECK(cruising.departureClearance == 1.0e6);
	CHECK(cruising.arrivalClearance == 1.0e6);
	const double least = Manifest::Space::CruiseSeconds(drive, started[0].metres);
	CHECK(started[0].seconds >= least);
	CHECK(started[0].seconds < least + (4.0 * kStep));
	CHECK(started[0].seconds > Manifest::Space::CruiseSeconds({.profile = kHard}, started[0].metres));

	// In the course's own frame: relative to Ostra, less the drift that carries Highport's velocity
	// out and Pell's in (L37).
	const auto relative = [&]
	{
		return registry.get<Jettison::Sim::Transform>(ship).position -
		       Fixture::Where("Ostra", fixture.world.Clock().Now()) -
		       DriftOf(cruising, fixture.world.Clock().Step());
	};
	std::vector<glm::dvec3> places{cruising.course.front(), relative()};
	std::vector<double> accelerations;
	while (fixture.world.Clock().Step() + 1 < started[0].arrivalStep)
	{
		fixture.Run(1);
		places.push_back(relative());
		const std::size_t last = places.size() - 1;
		accelerations.push_back(
		    glm::length(places[last] - (2.0 * places[last - 1]) + places[last - 2]) / (kStep * kStep));
	}

	// The first minute is on thrusters, the crossing taking 516 s; the drive's boost comes after.
	const double crossing = 2.0 * std::sqrt(1.0e6 / 15.0);
	const auto atSecond = [&](double seconds)
	{ return accelerations[static_cast<std::size_t>(seconds / kStep)]; };
	CHECK(atSecond(60.0) == doctest::Approx(15.0).epsilon(0.01));
	CHECK(atSecond(crossing + 5.0) == doctest::Approx(double{kHard.boostAcceleration}).epsilon(0.01));
	CHECK(std::ranges::max(accelerations) <= double{kHard.boostAcceleration} * 1.001);
	MESSAGE(
	    "Highport to Pell crossing 1,000 km at each end: " << started[0].metres / 1000.0 << " km in "
	                                                       << started[0].seconds << " s");
	CHECK(glm::distance(places.back(), cruising.course.back()) < 30.0);
}


TEST_CASE("Cruise: on a profile with a share, a ship thrusts out, coasts, and thrusts in to rest")
{
	Fixture fixture;
	entt::registry &registry = fixture.world.Registry();
	const entt::entity ship = fixture.Ship("Ostra Highport", {0.0, 0.0, 3000.0});
	const Manifest::Space::CruiseDrive drive{.profile = kCoasting};
	registry.replace<Manifest::Space::CruiseDrive>(ship, drive);
	fixture.Run(5);
	fixture.Events<Manifest::Space::CruiseStarted>();
	const std::uint64_t departure = fixture.world.Clock().Step();
	fixture.world.Commands().Push(Manifest::Space::Cruise{{}, ship, "Pell"});
	fixture.Run(1);
	const std::vector<Manifest::Space::CruiseStarted> started =
	    fixture.Events<Manifest::Space::CruiseStarted>();
	REQUIRE(started.size() == 1);
	const Manifest::Space::Cruising cruising = registry.get<Manifest::Space::Cruising>(ship);
	CHECK(cruising.profile == kCoasting);
	const double least = Manifest::Space::CruiseSeconds(drive, started[0].metres);
	CHECK(started[0].seconds >= least);
	CHECK(started[0].seconds < least + (4.0 * kStep));

	// Slower than thrusting throughout.
	CHECK(least > Manifest::Space::CruiseSeconds({.profile = kHard}, started[0].metres) * 1.4);

	const auto relative = [&]
	{
		return registry.get<Jettison::Sim::Transform>(ship).position -
		       Fixture::Where("Ostra", fixture.world.Clock().Now());
	};
	std::vector<glm::dvec3> places{cruising.course.front(), relative()};
	double hardest = 0.0;
	double coasting = std::numeric_limits<double>::infinity();
	double midSpeed = 0.0;
	const std::uint64_t midway = departure + ((started[0].arrivalStep - departure) / 2);
	while (fixture.world.Clock().Step() + 1 < started[0].arrivalStep)
	{
		fixture.Run(1);
		places.push_back(relative());
		const std::size_t last = places.size() - 1;
		const double acceleration =
		    glm::length(places[last] - (2.0 * places[last - 1]) + places[last - 2]) / (kStep * kStep);
		hardest = std::max(hardest, acceleration);
		if (fixture.world.Clock().Step() == midway)
		{
			coasting = acceleration;
			midSpeed = glm::length(places[last] - places[last - 1]) / kStep;
		}
	}
	const Transit::ThrustSeconds thrust = Transit::Thrust(kCoasting, started[0].metres);
	const double top = (double{kCoasting.boostAcceleration} * thrust.boost) +
	                   (double{kCoasting.sustainedAcceleration} * thrust.sustained);
	MESSAGE(
	    "Highport to Pell, thrusting a quarter of the time: "
	    << started[0].metres / 1000.0 << " km in " << started[0].seconds << " s, hardest " << hardest
	    << " m/s², coasting at " << midSpeed << " m/s with " << coasting << " m/s²");
	CHECK(hardest <= (double{kCoasting.boostAcceleration} * 1.001) + DriftAcceleration(cruising));
	CHECK(coasting < 1.0 + DriftAcceleration(cruising));

	// The speed it reached, slowed to the whole steps it was given, within the velocities it left and
	// arrives with, which its ends' speeds and its drift add.
	CHECK(
	    std::abs(midSpeed - (top * least / started[0].seconds)) <
	    glm::length(cruising.departureVelocity) + glm::length(cruising.arrivalVelocity));
	CHECK(
	    glm::distance(places.back(), cruising.course.back()) <
	    10.0 + (glm::length(cruising.arrivalVelocity) * kStep));

	fixture.Run(1);
	CHECK(registry.get<Jettison::Physics::LocalFrame>(ship).body == "Pell");
	CHECK(registry.get<Jettison::Physics::Velocity>(ship) == Jettison::Physics::Velocity{});
}


TEST_CASE("Cruise: a world saved mid-cruise arrives as the one saved does")
{
	Fixture fixture;
	const entt::entity ship = fixture.Ship("Ostra Highport", {0.0, 0.0, 3000.0});
	SUBCASE("on a profile")
	{
		fixture.world.Registry().replace<Manifest::Space::CruiseDrive>(
		    ship, Manifest::Space::CruiseDrive{.profile = kHard});
	}
	SUBCASE("coasting")
	{
		fixture.world.Registry().replace<Manifest::Space::CruiseDrive>(
		    ship, Manifest::Space::CruiseDrive{.profile = kCoasting});
	}
	fixture.Run(10);
	fixture.world.Commands().Push(Manifest::Space::Cruise{{}, ship, "Pell"});
	fixture.Run(1);
	const std::uint64_t arrival =
	    fixture.world.Registry().get<Manifest::Space::Cruising>(ship).arrivalStep;

	// Half-way, where a coasting profile is coasting.
	fixture.Run((arrival - fixture.world.Clock().Step()) / 2);
	const std::vector<std::byte> midway = fixture.world.Save();
	fixture.Run(arrival - fixture.world.Clock().Step() + 30);
	const std::uint64_t arrived = fixture.world.StateHash();

	Fixture loaded;
	loaded.world.Load(midway);
	REQUIRE(loaded.world.Registry().all_of<Manifest::Space::Cruising>(ship));
	loaded.Run(arrival - loaded.world.Clock().Step() + 30);
	CHECK(loaded.world.Registry().get<Jettison::Physics::LocalFrame>(ship).body == "Pell");
	CHECK(loaded.world.StateHash() == arrived);
}


TEST_CASE(
    "Cruise: a cruise fast-forwarded arrives as the one stepped does, past a ship parked on rails")
{
	Fixture forwarded;
	Fixture stepped;
	for (Fixture *fixture : {&forwarded, &stepped})
	{
		fixture->Ship("Ostra Highport", {0.0, 0.0, 3000.0});

		// Kinematic on Highport's rails, at an offset no coordinate's spacing divides.
		entt::registry &registry = fixture->world.Registry();
		const entt::entity parked = registry.create();
		const Jettison::Physics::OnRails rails{.body = "Ostra Highport", .offset = {40.3, 0.7, -12.1}};
		registry.emplace<Jettison::Sim::Transform>(
		    parked, fixture->physics.RailsPlace(kHalcyon, rails, fixture->world.Clock().Now()));
		registry.emplace<Jettison::Sim::InFrame>(parked, kHalcyon);
		registry.emplace<Jettison::Physics::LocalFrame>(parked, "Ostra Highport");
		registry.emplace<Jettison::Physics::OnRails>(parked, rails);
		registry.emplace<Jettison::Physics::Body>(
		    parked,
		    Jettison::Physics::Body{.kind = Jettison::Physics::BodyKind::Kinematic, .shape = "hull"});
		fixture->Run(10);
	}
	const entt::entity ship = forwarded.world.Registry().view<Manifest::Space::CruiseDrive>().front();
	forwarded.world.Commands().Push(Manifest::Space::Cruise{{}, ship, "Pell"});
	stepped.world.Commands().Push(Manifest::Space::Cruise{{}, ship, "Pell"});

	// To the step that places the arrival, then on with the ship in physics again; each stop's state
	// as stepping leaves it.
	std::uint64_t end = std::numeric_limits<std::uint64_t>::max();
	int calls = 0;
	while (forwarded.world.Clock().Step() < end)
	{
		forwarded.world.FastForward(end);
		++calls;
		if (const auto *cruising = forwarded.world.Registry().try_get<Manifest::Space::Cruising>(ship);
		    cruising && end == std::numeric_limits<std::uint64_t>::max())
			end = cruising->arrivalStep + 120;
		while (stepped.world.Clock().Step() < forwarded.world.Clock().Step())
			stepped.world.Step();
		REQUIRE(forwarded.world.Save() == stepped.world.Save());
	}
	CHECK(forwarded.world.Registry().get<Jettison::Physics::LocalFrame>(ship).body == "Pell");

	// The cruise's 3,000-odd steps in a handful of calls, and each of the 120 after it run.
	MESSAGE("Highport to Pell and two seconds on in " << calls << " calls");
	CHECK(calls < 140);
}


TEST_CASE(
    "Cruise: to a ship, its course's end follows the ship, and it arrives off it moving as it does")
{
	Fixture fixture;
	entt::registry &registry = fixture.world.Registry();
	const entt::entity chaser = fixture.Ship("Ostra Highport", {0.0, 0.0, 3000.0});
	registry.replace<Manifest::Space::CruiseDrive>(
	    chaser, Manifest::Space::CruiseDrive{.profile = kHard});

	// A ship in Pell's frame well clear of it, moving off at 200 m/s as it falls.
	const entt::entity quarry = fixture.Ship("Pell", {0.0, 4.0e6, 0.0});
	registry.replace<Jettison::Physics::Velocity>(
	    quarry, Jettison::Physics::Velocity{{200.0f, 0.0f, 0.0f}, {}});
	fixture.Run(5);
	const glm::dvec3 setOut = registry.get<Jettison::Sim::Transform>(quarry).position -
	                          Fixture::Where("Pell", fixture.world.Clock().Now());

	// Itself, and a ship in no system, are no target.
	CHECK(
	    fixture.Refusal({{}, chaser, "", chaser}) ==
	    Jettison::Sim::MakeReason(Manifest::Space::Reason::NoSuchTarget, {}));
	const entt::entity nowhere = registry.create();
	registry.emplace<Jettison::Sim::Transform>(nowhere);
	CHECK(
	    fixture.Refusal({{}, chaser, "", nowhere}) ==
	    Jettison::Sim::MakeReason(Manifest::Space::Reason::NoSuchTarget, {}));

	fixture.world.Commands().Push(Manifest::Space::Cruise{{}, chaser, "", quarry});
	fixture.Run(1);
	const Manifest::Space::Cruising *cruising = registry.try_get<Manifest::Space::Cruising>(chaser);
	REQUIRE(cruising);
	CHECK(cruising->targetShip == quarry);
	CHECK(cruising->target.empty());
	CHECK(cruising->frame == "Pell");
	CHECK(cruising->carrier == "Ostra");
	const std::uint64_t arrival = cruising->arrivalStep;

	// Each step its course's end is a standoff off where the ship then is, so it closes on that.
	while (fixture.world.Clock().Step() + 1 < arrival)
		fixture.Run(1);
	fixture.Run(1);
	REQUIRE_FALSE(registry.all_of<Manifest::Space::Cruising>(chaser));
	const glm::dvec3 there = registry.get<Jettison::Sim::Transform>(quarry).position;
	const glm::dvec3 arrived = registry.get<Jettison::Sim::Transform>(chaser).position;
	const glm::dvec3 moved = there - Fixture::Where("Pell", fixture.world.Clock().Now()) - setOut;
	MESSAGE(
	    "To a ship that moved " << glm::length(moved) / 1000.0 << " km: arrived "
	                            << glm::distance(arrived, there) << " m off it");
	CHECK(glm::length(moved) > 50000.0);
	CHECK(
	    glm::distance(arrived, there) ==
	    doctest::Approx(Manifest::Space::CruiseTravel::kShipStandoff).epsilon(0.02));
	CHECK(
	    glm::dot(
	        Nose(registry.get<Jettison::Sim::Transform>(chaser)), glm::normalize(there - arrived)) >
	    0.9999);

	// In its frame, moving as it does.
	CHECK(registry.get<Jettison::Physics::LocalFrame>(chaser).body == "Pell");
	CHECK(
	    registry.get<Jettison::Physics::Velocity>(chaser).linear ==
	    registry.get<Jettison::Physics::Velocity>(quarry).linear);
	CHECK(registry.all_of<Manifest::Space::CameOut>(chaser));
}


TEST_CASE(
    "Cruise: broken off part-way, a ship comes out where it is, moving as it was, in its carrier's "
    "frame")
{
	Fixture fixture;
	entt::registry &registry = fixture.world.Registry();
	const entt::entity ship = fixture.Ship("Ostra Highport", {0.0, 0.0, 3000.0});
	registry.replace<Manifest::Space::CruiseDrive>(
	    ship, Manifest::Space::CruiseDrive{.profile = kHard});
	fixture.Run(5);
	fixture.world.Commands().Push(Manifest::Space::Cruise{{}, ship, "Pell"});
	fixture.Run(1);
	REQUIRE(registry.all_of<Manifest::Space::Cruising>(ship));

	// A second in, while its speed is still within physics' limit.
	const auto relative = [&]
	{
		return registry.get<Jettison::Sim::Transform>(ship).position -
		       Fixture::Where("Ostra", fixture.world.Clock().Now());
	};
	fixture.Run(59);
	const glm::dvec3 last = relative();
	fixture.Run(1);
	const glm::dvec3 place = relative();
	const glm::dvec3 velocity = (place - last) / kStep;
	fixture.Events<Manifest::Space::CruiseBrokenOff>();
	fixture.world.Commands().Push(Manifest::Space::BreakOffCruise{{}, ship});
	fixture.Run(1);
	const std::vector<Manifest::Space::CruiseBrokenOff> broken =
	    fixture.Events<Manifest::Space::CruiseBrokenOff>();
	REQUIRE(broken.size() == 1);
	CHECK(broken[0].ship == ship);
	CHECK(broken[0].body == "Pell");
	CHECK_FALSE(registry.all_of<Manifest::Space::Cruising>(ship));
	CHECK_FALSE(registry.all_of<Manifest::Space::CameOut>(ship));
	CHECK(registry.get<Jettison::Physics::LocalFrame>(ship).body == "Ostra");

	// Physics took it up where it was and moves it on as the cruise had it, a step on.
	MESSAGE("Broken off at " << glm::length(velocity) << " m/s");
	CHECK(glm::length(velocity) > 10000.0);
	const glm::dvec3 kept{registry.get<Jettison::Physics::Velocity>(ship).linear};
	CHECK(glm::length(kept - velocity) < glm::length(velocity) * 1.0e-4);
	CHECK(fixture.physics.BodyCount(kHalcyon) == 1);
	CHECK(glm::distance(relative(), place + (velocity * kStep)) < 2.0);

	// Not cruising, refused; nor is a cruise to a ship that leaves the world kept up: it is broken off.
	fixture.world.Commands().Push(Manifest::Space::BreakOffCruise{{}, ship});
	fixture.Events<Manifest::Space::CruiseRefused>();
	fixture.Run(1);
	const std::vector<Manifest::Space::CruiseRefused> refused =
	    fixture.Events<Manifest::Space::CruiseRefused>();
	REQUIRE(refused.size() == 1);
	CHECK(refused[0].reason == Jettison::Sim::MakeReason(Manifest::Space::Reason::NotCruising, {}));

	const entt::entity chaser = fixture.Ship("Ostra Highport", {0.0, 0.0, -3000.0});
	const entt::entity quarry = fixture.Ship("Pell", {0.0, 4.0e6, 0.0});
	fixture.Run(1);
	fixture.world.Commands().Push(Manifest::Space::Cruise{{}, chaser, "", quarry});
	fixture.Run(30);
	REQUIRE(registry.all_of<Manifest::Space::Cruising>(chaser));
	registry.destroy(quarry);
	fixture.Run(1);
	CHECK_FALSE(registry.all_of<Manifest::Space::Cruising>(chaser));
	CHECK(registry.all_of<Jettison::Physics::Body>(chaser));
	CHECK(fixture.Events<Manifest::Space::CruiseBrokenOff>().size() == 1);
}


TEST_CASE("Cruise: a ship that came out at rest is made to move off when another arrives in its place")
{
	Fixture fixture;
	entt::registry &registry = fixture.world.Registry();

	// Two from one place, three steps apart; the first held at rest where it comes out.
	const glm::dvec3 offset{0.0, 0.0, 3000.0};
	const entt::entity first = fixture.Ship("Ostra Highport", offset);
	registry.emplace<Jettison::Physics::Handling>(first);
	fixture.Run(5);
	fixture.world.Commands().Push(Manifest::Space::Cruise{{}, first, "Pell"});
	fixture.Run(3);
	const entt::entity second = fixture.Ship("Ostra Highport", offset);
	fixture.world.Commands().Push(Manifest::Space::Cruise{{}, second, "Pell"});
	fixture.Run(1);
	REQUIRE(registry.all_of<Manifest::Space::Cruising>(second));
	const std::uint64_t secondArrives = registry.get<Manifest::Space::Cruising>(second).arrivalStep;
	while (registry.all_of<Manifest::Space::Cruising>(first))
		fixture.Run(1);
	REQUIRE(registry.all_of<Manifest::Space::CameOut>(first));
	CHECK(registry.get<Manifest::Space::CameOut>(first).frame == "Pell");
	CHECK_FALSE(registry.all_of<Jettison::Ai::Destination>(first));

	// The second comes out beside it, clear of it, and it is sent further off.
	fixture.Run(secondArrives - fixture.world.Clock().Step());
	REQUIRE_FALSE(registry.all_of<Manifest::Space::Cruising>(second));
	const glm::dvec3 firstAt = registry.get<Jettison::Sim::Transform>(first).position;
	const glm::dvec3 secondAt = registry.get<Jettison::Sim::Transform>(second).position;
	const double hull = fixture.physics.ShapeRadius("hull");
	MESSAGE("The second came out " << glm::distance(firstAt, secondAt) << " m from the first");
	CHECK(glm::distance(firstAt, secondAt) >= 2.0 * hull);
	REQUIRE(registry.all_of<Jettison::Ai::Destination>(first));
	CHECK_FALSE(registry.all_of<Manifest::Space::CameOut>(first));
	CHECK(registry.all_of<Manifest::Space::CameOut>(second));
	const glm::dvec3 off = fixture.physics.FrameOrigin(kHalcyon, "Pell", fixture.world.Clock().Now()) +
	                       registry.get<Jettison::Ai::Destination>(first).offset;
	CHECK(
	    glm::distance(off, secondAt) ==
	    doctest::Approx(
	        glm::distance(firstAt, secondAt) + Manifest::Space::CruiseTravel::kMoveOffDistance)
	        .epsilon(0.05));
}


TEST_CASE("Cruise: a ship its pilot flies where it came out is arrived clear of, not moved off (D-155)")
{
	Fixture fixture;
	entt::registry &registry = fixture.world.Registry();
	Jettison::Ai::Steering::Attach(
	    fixture.world, fixture.physics, Jettison::Spatial::FrameIndices::Attach(fixture.world));

	// As the move-off's, the first steered as a fleet's ships are, and taken by its pilot once out.
	const glm::dvec3 offset{0.0, 0.0, 3000.0};
	const entt::entity first = fixture.Ship("Ostra Highport", offset);
	registry.emplace<Jettison::Physics::Handling>(first);
	registry.emplace<Jettison::Ai::Steered>(first);
	fixture.Run(5);
	fixture.world.Commands().Push(Manifest::Space::Cruise{{}, first, "Pell"});
	fixture.Run(3);
	const entt::entity second = fixture.Ship("Ostra Highport", offset);
	fixture.world.Commands().Push(Manifest::Space::Cruise{{}, second, "Pell"});
	fixture.Run(1);
	REQUIRE(registry.all_of<Manifest::Space::Cruising>(second));
	const std::uint64_t secondArrives = registry.get<Manifest::Space::Cruising>(second).arrivalStep;
	while (registry.all_of<Manifest::Space::Cruising>(first))
		fixture.Run(1);
	REQUIRE(registry.all_of<Manifest::Space::CameOut>(first));
	const Jettison::Sim::Controller pilot{Jettison::Sim::ControllerKind::Player, 1};
	registry.emplace<Jettison::Sim::ControlledBy>(first, pilot);
	registry.emplace<Jettison::Sim::Helm>(first, pilot);

	// The second comes out clear of it, and its pilot's controls are the ones it flies by.
	fixture.Run(secondArrives - fixture.world.Clock().Step());
	REQUIRE_FALSE(registry.all_of<Manifest::Space::Cruising>(second));
	const auto place = [&](entt::entity ship)
	{ return registry.get<Jettison::Sim::Transform>(ship).position; };
	CHECK(glm::distance(place(first), place(second)) >= 2.0 * fixture.physics.ShapeRadius("hull"));
	CHECK_FALSE(registry.all_of<Jettison::Ai::Destination>(first));
	const Jettison::Physics::FlightControls ahead{{0.0f, 0.0f, -1.0f}};
	fixture.world.Commands().Push(Jettison::Physics::SetFlightControls{pilot, first, ahead});
	fixture.Run(2);
	CHECK(registry.get<Jettison::Physics::FlightControls>(first) == ahead);
	CHECK_FALSE(registry.all_of<Jettison::Ai::Destination>(first));
}


TEST_CASE(
    "Cruise: on a profile, a ship leaves moving as its station does and arrives moving as its target "
    "does")
{
	Fixture fixture;
	entt::registry &registry = fixture.world.Registry();
	const entt::entity ship = fixture.Ship("Ostra Highport", {0.0, 0.0, 3000.0});
	registry.replace<Manifest::Space::CruiseDrive>(
	    ship, Manifest::Space::CruiseDrive{.profile = kHard});
	fixture.Run(5);
	const double t0 = fixture.world.Clock().Now();
	fixture.world.Commands().Push(Manifest::Space::Cruise{{}, ship, "Pell"});
	fixture.Run(1);
	REQUIRE(registry.all_of<Manifest::Space::Cruising>(ship));
	const Manifest::Space::Cruising cruising = registry.get<Manifest::Space::Cruising>(ship);

	// Highport's and Pell's velocities about Ostra, the carrier.
	const auto velocity = [](std::string_view body, double time)
	{
		return (Fixture::Where(body, time + 0.5) - Fixture::Where(body, time - 0.5)) -
		       (Fixture::Where("Ostra", time + 0.5) - Fixture::Where("Ostra", time - 0.5));
	};
	const double arrives =
	    t0 + (static_cast<double>(cruising.arrivalStep - cruising.departureStep) * kStep);
	CHECK(glm::distance(cruising.departureVelocity, velocity("Ostra Highport", t0)) < 0.1);
	CHECK(glm::distance(cruising.arrivalVelocity, velocity("Pell", arrives)) < 0.1);
	MESSAGE(
	    "Leaves at " << glm::length(cruising.departureVelocity) << " m/s and arrives at "
	                 << glm::length(cruising.arrivalVelocity) << " m/s about Ostra");

	// Over its first step and its last it moves as those, give or take what a step's boost adds.
	const auto relative = [&]
	{
		return registry.get<Jettison::Sim::Transform>(ship).position -
		       Fixture::Where("Ostra", fixture.world.Clock().Now());
	};
	const double boost = double{kHard.boostAcceleration} * kStep;
	const glm::dvec3 first = (relative() - cruising.course.front()) / kStep;
	CHECK(glm::distance(first, cruising.departureVelocity) < boost);
	// The last step is into the place it comes out at, at rest in Pell's frame, so moving about Ostra
	// as Pell does: no jump.
	fixture.Run(cruising.arrivalStep - fixture.world.Clock().Step() - 1);
	const glm::dvec3 penultimate = relative();
	fixture.Run(1);
	const glm::dvec3 last = (relative() - penultimate) / kStep;
	CHECK(glm::distance(last, cruising.arrivalVelocity) < boost);
	CHECK(registry.get<Jettison::Physics::LocalFrame>(ship).body == "Pell");
	CHECK(registry.get<Jettison::Physics::Velocity>(ship) == Jettison::Physics::Velocity{});
}


namespace
{
// Two planets as the trading fixture's system has them (data/systems/system-alba.yaml), each with a
// station 42,000 km out, and a ship's pulse drive's spheres about them: 100,000 km above each planet
// and about each station, so each end's ball is 142,000 km and its crossing 184,000 km (D-108).
Manifest::Space::StarSystem Alba()
{
	using enum Manifest::Space::BodyKind;
	Manifest::Space::StarSystem system;
	system.name = "Alba";
	system.bodies = {
	    AiTests::MakeBody("Star", Star, "", 6.957e8, 1.32712440018e20),
	    AiTests::MakeBody("Phestos", Planet, "Star", 6.371e6, 3.986004418e14, {1.496e11, 0.0167}),
	    AiTests::MakeBody("Kaupangr", Station, "Phestos", 763.0, 0.0, {4.2e7}),
	    AiTests::MakeBody(
	        "Phestos Vale", Station, "Phestos", 763.0, 0.0, {4.2e7, 0.0, 0.0, 0.0, 0.0, 1.25663706}),
	    AiTests::MakeBody(
	        "Briseis", Planet, "Star", 3.3895e6, 4.282837e13,
	        {2.279e11, 0.0934, 0.0, 0.0, 0.0, 3.14159265}),
	    AiTests::MakeBody("Breidablik", Station, "Briseis", 763.0, 0.0, {4.2e7}),
	};
	Manifest::Space::Resolve(system);
	return system;
}

const std::uint64_t kAlba = Jettison::Sim::FrameId("Alba");
constexpr double kPulseRadius = 1.0e8;
constexpr double kPulseClearance = 1.84e8;
constexpr Transit::MotionProfile kPulse{19.6133f, 7200.0f, 4.903325f};

Manifest::Space::CruiseDrive PulseDrive(float thrustShare)
{
	Manifest::Space::CruiseDrive drive{.profile = kPulse};
	drive.profile->thrustShare = thrustShare;
	drive.departureClearance = kPulseClearance;
	drive.arrivalClearance = kPulseClearance;
	drive.crossingAcceleration = Manifest::Space::CruiseTravel::kCrossingAcceleration;
	drive.keepouts = {
	    {"Phestos", 6.371e6 + kPulseRadius},
	    {"Kaupangr", kPulseRadius},
	    {"Phestos Vale", kPulseRadius},
	    {"Briseis", 3.3895e6 + kPulseRadius},
	    {"Breidablik", kPulseRadius}};
	return drive;
}


// A world with cruising in Alba alone.
struct AlbaFixture
{
	Jettison::Sim::SimWorld world{kStep, 7};
	Jettison::Physics::PhysicsWorld &physics;
	Manifest::Space::LaneTravel &lanes;
	Manifest::Space::CruiseTravel &cruises;
	const Manifest::Space::StarSystem system;


	explicit AlbaFixture(Manifest::Space::StarSystem bodies = Alba())
	    : physics{Fixture::Setup(world)}, lanes{Manifest::Space::LaneTravel::Attach(world, physics)},
	      cruises{Manifest::Space::CruiseTravel::Attach(world, physics)}, system{std::move(bodies)}
	{
		Jettison::Physics::ShapeDefinition hull;
		hull.halfExtents = {3.2f, 0.9f, 4.9f};
		physics.DefineShape("hull", hull);
		Manifest::Space::DefineStarSystem(physics, system);
		lanes.DefineStarSystem(system);
		cruises.DefineStarSystem(system);
	}


	glm::dvec3 Where(std::string_view body, double time) const
	{
		return Manifest::Space::EvaluateBody(system, static_cast<std::size_t>(system.Find(body)), time);
	}


	// A ship 3 km off Phestos's highport in its frame, on the drive.
	entt::entity Ship(const Manifest::Space::CruiseDrive &drive)
	{
		entt::registry &registry = world.Registry();
		const entt::entity ship = registry.create();
		registry.emplace<Jettison::Sim::Transform>(
		    ship, Jettison::Sim::Transform{
		              Where("Kaupangr", world.Clock().Now()) + glm::dvec3{0.0, 0.0, 3000.0},
		              glm::dquat{1.0, 0.0, 0.0, 0.0}});
		registry.emplace<Jettison::Sim::InFrame>(ship, kAlba);
		registry.emplace<Jettison::Physics::LocalFrame>(ship, std::string{"Kaupangr"});
		Jettison::Physics::Body body;
		body.kind = Jettison::Physics::BodyKind::Dynamic;
		body.shape = "hull";
		body.mass = 20000.0f;
		registry.emplace<Jettison::Physics::Body>(ship, body);
		registry.emplace<Jettison::Physics::Velocity>(ship);
		registry.emplace<Jettison::Physics::FlightControls>(ship);
		registry.emplace<Manifest::Space::CruiseDrive>(ship, drive);
		return ship;
	}
};


// Whether a cruise's drive thrusts as the step ending at that count ends, as its course is covered.
bool Thrusting(const Manifest::Space::Cruising &cruising, std::uint64_t ending)
{
	const double length = Transit::Length(cruising.course);
	const double departure = std::min(cruising.departureClearance, length / 2.0);
	const double arrival = std::min(cruising.arrivalClearance, length / 2.0);
	const Transit::MotionProfile thrusters{15.0f, 0.0f, 15.0f};
	const double driven = length - (departure + arrival);
	const double across = Transit::Seconds(thrusters, departure);
	const double driving = Transit::Seconds(*cruising.profile, driven);
	const double seconds = across + Transit::Seconds(thrusters, arrival) + driving;
	const double into = static_cast<double>(ending - cruising.departureStep) /
	                        static_cast<double>(cruising.arrivalStep - cruising.departureStep) *
	                        seconds -
	                    across;
	const Transit::ThrustSeconds thrust = Transit::Thrust(*cruising.profile, driven);
	const double each = thrust.boost + thrust.sustained;
	return into >= 0.0 && into < driving && (into < each || into > driving - each);
}
} // namespace


TEST_CASE("Cruise: a pulse ship never thrusts within a sphere nor comes near a body, from any phase")
{
	const auto day = [](double days) { return static_cast<std::uint64_t>(days * 86400.0 / kStep); };
	for (const auto [start, shareBps] :
	     {std::pair{0.0, 2500}, std::pair{460.0, 20}, std::pair{751.0, 1000}, std::pair{200.0, 10000}})
	{
		CAPTURE(start);
		CAPTURE(shareBps);
		AlbaFixture fixture;
		while (fixture.world.Clock().Step() < day(start))
			fixture.world.FastForward(day(start));
		const entt::entity ship = fixture.Ship(PulseDrive(static_cast<float>(shareBps) / 10000.0f));
		for (int step = 0; step < 5; ++step)
			fixture.world.Step();
		fixture.world.Commands().Push(Manifest::Space::Cruise{{}, ship, "Breidablik"});
		fixture.world.Step();
		const entt::registry &registry = fixture.world.Registry();
		REQUIRE(registry.all_of<Manifest::Space::Cruising>(ship));
		const Manifest::Space::Cruising cruising = registry.get<Manifest::Space::Cruising>(ship);
		CHECK(cruising.departureClearance >= kPulseClearance);
		CHECK(cruising.arrivalClearance >= kPulseClearance);

		// Each minute of the whole cruise, where the bodies then are.
		const std::uint64_t minute = std::uint64_t{60} * 60;
		double nearestSphere = std::numeric_limits<double>::infinity();
		double nearestBody = std::numeric_limits<double>::infinity();
		std::uint64_t thrusting = 0;
		for (std::uint64_t at = cruising.departureStep + minute; at < cruising.arrivalStep;
		     at += minute)
		{
			while (fixture.world.Clock().Step() < at)
				fixture.world.FastForward(at);
			const double now = fixture.world.Clock().Now();
			const glm::dvec3 place = registry.get<Jettison::Sim::Transform>(ship).position;
			for (const Manifest::Space::Body &body : fixture.system.bodies)
				if (body.kind != Manifest::Space::BodyKind::Station)
					nearestBody = std::min(
					    nearestBody, glm::distance(place, fixture.Where(body.name, now)) - body.radius -
					                     Manifest::Space::CruiseTravel::kCourseClearance);
			if (!Thrusting(cruising, at))
				continue;
			++thrusting;
			for (const Manifest::Space::Keepout &keepout : PulseDrive(1.0f).keepouts)
				nearestSphere = std::min(
				    nearestSphere,
				    glm::distance(place, fixture.Where(keepout.body, now)) - keepout.radius);
		}
		MESSAGE(
		    "From day " << start << " at " << shareBps << " basis points: "
		                << static_cast<double>(cruising.arrivalStep - cruising.departureStep) * kStep /
		                       86400.0
		                << " days, crossings of " << cruising.departureClearance / 1000.0 << " and "
		                << cruising.arrivalClearance / 1000.0 << " km, " << thrusting
		                << " minutes thrusting, nearest a sphere " << nearestSphere / 1000.0
		                << " km and a body " << nearestBody / 1000.0 << " km");
		CHECK(thrusting > 0);
		CHECK(nearestSphere >= 0.0);
		CHECK(nearestBody >= 0.0);
	}
}

TEST_CASE(
    "Cruise: a planet in the way is passed where it is as the ship passes it, not by the time alone")
{
	// The pulse cruise from Kaupangr to Breidablik, flown with nothing between: where it is a
	// quarter of its time in.
	const auto sendOut = [](AlbaFixture &fixture)
	{
		const entt::entity ship = fixture.Ship(PulseDrive(0.25f));
		for (int step = 0; step < 5; ++step)
			fixture.world.Step();
		fixture.world.Commands().Push(Manifest::Space::Cruise{{}, ship, "Breidablik"});
		fixture.world.Step();
		REQUIRE(fixture.world.Registry().all_of<Manifest::Space::Cruising>(ship));
		return ship;
	};
	const auto forward = [](AlbaFixture &fixture, std::uint64_t step)
	{
		while (fixture.world.Clock().Step() < step)
			fixture.world.FastForward(step);
	};
	AlbaFixture plain;
	const entt::entity ship = sendOut(plain);
	const Manifest::Space::Cruising flown = plain.world.Registry().get<Manifest::Space::Cruising>(ship);
	const std::uint64_t quarter = flown.departureStep + ((flown.arrivalStep - flown.departureStep) / 4);
	forward(plain, quarter);
	const glm::dvec3 passed = plain.world.Registry().get<Jettison::Sim::Transform>(ship).position;
	const double then = plain.world.Clock().Now();

	// Cinder, a planet Saturn's size on a circular orbit of the star, there just then, moving across
	// the course at some 28 km/s: by the cruise's half-way it is millions of kilometres on, where a
	// placing by time alone would have put it.
	const Manifest::Space::StarSystem anvil = Alba();
	const double radius = 5.8e7;
	// The system's plane is x-z, a prograde orbit turning from +x towards -z (Orbit.h).
	const double orbit = glm::length(glm::dvec3{passed.x, 0.0, passed.z});
	const double period = Manifest::Space::PeriodFor(orbit, anvil.bodies[0].gravitationalParameter);
	const double phase =
	    std::atan2(-passed.z, passed.x) - (2.0 * std::numbers::pi * std::fmod(then / period, 1.0));
	Manifest::Space::StarSystem crossed = anvil;
	crossed.bodies.push_back(
	    AiTests::MakeBody(
	        "Cinder", Manifest::Space::BodyKind::Planet, "Star", radius, 0.0,
	        {orbit, 0.0, 0.0, 0.0, 0.0, phase}));
	Manifest::Space::Resolve(crossed);
	REQUIRE(glm::distance(crossed.bodies.back().orbit.period, period) < 1.0);

	// Flown with it there, the course goes round where it is as the ship passes, and clears it at
	// every minute about then and every hour besides, for little on the straight course: it is widened
	// by its motion between two samples, not half its motion over the cruise.
	AlbaFixture fixture{crossed};
	const entt::entity again = sendOut(fixture);
	const Manifest::Space::Cruising cruising =
	    fixture.world.Registry().get<Manifest::Space::Cruising>(again);
	CHECK(cruising.course.size() > flown.course.size());
	const std::uint64_t minute = std::uint64_t{60} * 60;
	const std::uint64_t hour = minute * 60;
	double nearest = std::numeric_limits<double>::infinity();
	for (std::uint64_t at = cruising.departureStep + minute; at < cruising.arrivalStep;
	     at += (at + (6 * hour) > quarter && at < quarter + (6 * hour)) ? minute : hour)
	{
		forward(fixture, at);
		nearest = std::min(
		    nearest, glm::distance(
		                 fixture.world.Registry().get<Jettison::Sim::Transform>(again).position,
		                 fixture.Where("Cinder", fixture.world.Clock().Now())) -
		                 radius);
	}
	const double longer = Transit::Length(cruising.course) / Transit::Length(flown.course);
	MESSAGE(
	    "Round Cinder: " << nearest / 1000.0 << " km off it at nearest, the course "
	                     << (longer - 1.0) * 100.0 << " % longer");
	CHECK(nearest > 0.0);
	CHECK(longer < 1.02);
}


TEST_CASE(
    "Cruise: a third populated body's sphere is kept from under thrust, coasted through, and refused "
    "with no rounds to go round it")
{
	constexpr int kRounds = Manifest::Space::CruiseTravel::kClearanceRounds;
	constexpr double kSphere = 1.7e6 + kPulseRadius;

	// Tephra, a populated moon of Phestos's, at that angle on its orbit as the ship sets out.
	const auto withTephra = [](double angle)
	{
		Manifest::Space::StarSystem system = Alba();
		system.bodies.push_back(
		    AiTests::MakeBody(
		        "Tephra", Manifest::Space::BodyKind::Moon, "Phestos", 1.7e6, 4.9e12,
		        {4.0e8, 0.0, 0.0, 0.0, 0.0, angle}));
		Manifest::Space::Resolve(system);
		return system;
	};
	const auto keeping = [](Manifest::Space::CruiseDrive drive)
	{
		drive.keepouts.push_back({"Tephra", kSphere});
		return drive;
	};
	const auto settle = [](const Manifest::Space::StarSystem &system,
	                       const Manifest::Space::CruiseDrive &drive, int rounds)
	{
		return Manifest::Space::SettleCruise(
		    system, drive,
		    Manifest::Space::EvaluateBody(
		        system, static_cast<std::size_t>(system.Find("Kaupangr")), 0.0) +
		        glm::dvec3{0.0, 0.0, 3000.0},
		    "Kaupangr", glm::dvec3{0.0}, ToBody("Breidablik"), 0.0, kStep, rounds);
	};

	// How near Tephra the ship comes in its first day as its drive thrusts and as it does not, flown in
	// the world and looked at each minute.
	struct Nearest
	{
		double thrusting{std::numeric_limits<double>::infinity()};
		double coasting{std::numeric_limits<double>::infinity()};
	};
	const auto fly =
	    [](const Manifest::Space::StarSystem &system, const Manifest::Space::CruiseDrive &drive)
	{
		AlbaFixture fixture{system};
		const entt::entity ship = fixture.Ship(drive);
		fixture.world.Commands().Push(Manifest::Space::Cruise{{}, ship, "Breidablik"});
		fixture.world.Step();
		REQUIRE(fixture.world.Registry().all_of<Manifest::Space::Cruising>(ship));
		const Manifest::Space::Cruising cruising =
		    fixture.world.Registry().get<Manifest::Space::Cruising>(ship);
		constexpr std::uint64_t kMinute = std::uint64_t{60} * 60;
		Nearest nearest;
		for (std::uint64_t at = kMinute; at < kMinute * 60 * 24; at += kMinute)
		{
			while (fixture.world.Clock().Step() < at)
				fixture.world.FastForward(at);
			double &least = Thrusting(cruising, at) ? nearest.thrusting : nearest.coasting;
			least = std::min(
			    least, glm::distance(
			               fixture.world.Registry().get<Jettison::Sim::Transform>(ship).position,
			               fixture.Where("Tephra", fixture.world.Clock().Now())));
		}
		return nearest;
	};

	// Somewhere on its orbit the drive, going round the moon alone, thrusts within its sphere; kept
	// from it, the course goes round the sphere, for little on it.
	constexpr int kAngles = 48;
	const auto angleOf = [](int at) { return 2.0 * std::numbers::pi * at / kAngles; };
	int within = 0;
	for (int at = 0; at < kAngles; ++at)
	{
		CAPTURE(at);
		const Manifest::Space::StarSystem system = withTephra(angleOf(at));
		const Manifest::Space::Settlement plain = settle(system, PulseDrive(1.0f), kRounds);
		const Manifest::Space::Settlement kept = settle(system, keeping(PulseDrive(1.0f)), kRounds);
		REQUIRE(plain.cruise);
		REQUIRE(kept.cruise);
		if (kept.cruise->course == plain.cruise->course)
			continue;
		++within;
		const Nearest unkept = fly(system, PulseDrive(1.0f));
		const Nearest clear = fly(system, keeping(PulseDrive(1.0f)));
		MESSAGE(
		    "Past Tephra under thrust: " << unkept.thrusting / 1000.0 << " km off it, kept to "
		                                 << clear.thrusting / 1000.0 << " km, the course "
		                                 << (kept.cruise->length / plain.cruise->length - 1.0) * 100.0
		                                 << " % longer");
		CHECK(unkept.thrusting < kSphere);
		CHECK(clear.thrusting >= kSphere);
		CHECK(kept.cruise->length < plain.cruise->length * 1.01);

		// Its crossings are none the longer, and with no round to go round it, it is refused.
		CHECK(kept.cruise->departureClearance == plain.cruise->departureClearance);
		const Manifest::Space::Settlement refused = settle(system, keeping(PulseDrive(1.0f)), 0);
		CHECK_FALSE(refused.cruise);
		CHECK(refused.refusal == Manifest::Space::Reason::InsideRadius);

		// A drive that crosses neither end, as an override's, goes round it too.
		Manifest::Space::CruiseDrive lit = PulseDrive(1.0f);
		lit.departureClearance = 0.0;
		lit.arrivalClearance = 0.0;
		lit.keepouts.clear();
		CHECK(fly(system, keeping(lit)).thrusting >= kSphere);
	}
	CHECK(within > 0);

	// Coasting by then, the ship passes through the sphere on the course it had.
	bool through = false;
	for (int at = 0; at < kAngles && !through; ++at)
	{
		CAPTURE(at);
		const Manifest::Space::StarSystem system = withTephra(angleOf(at));
		const Manifest::Space::CruiseDrive drive = keeping(PulseDrive(0.0005f));
		const Manifest::Space::Settlement plain = settle(system, PulseDrive(0.0005f), kRounds);
		const Manifest::Space::Settlement kept = settle(system, drive, kRounds);
		REQUIRE(plain.cruise);
		if (!kept.cruise || kept.cruise->course != plain.cruise->course)
			continue;
		const Nearest nearest = fly(system, drive);
		CHECK(nearest.thrusting >= kSphere);
		through = nearest.coasting < kSphere;
	}
	CHECK(through);
}


TEST_CASE(
    "Cruise: a pulse ship crosses out of Phestos's ball and into Briseis's on thrusters, along its "
    "course")
{
	AlbaFixture fixture;
	const entt::entity ship = fixture.Ship(PulseDrive(0.1f));
	for (int step = 0; step < 5; ++step)
		fixture.world.Step();
	fixture.world.Commands().Push(Manifest::Space::Cruise{{}, ship, "Breidablik"});
	fixture.world.Step();
	const entt::registry &registry = fixture.world.Registry();
	REQUIRE(registry.all_of<Manifest::Space::Cruising>(ship));
	const Manifest::Space::Cruising cruising = registry.get<Manifest::Space::Cruising>(ship);
	CHECK(cruising.carrier == "Star");
	const Transit::MotionProfile thrusters{15.0f, 0.0f, 15.0f};
	const auto at = [&](std::uint64_t step)
	{
		while (fixture.world.Clock().Step() < step)
			fixture.world.FastForward(step);
		return registry.get<Jettison::Sim::Transform>(ship).position;
	};

	// In the course's own frame: relative to the star, less the drift that carries the velocity it
	// left Kaupangr with and the one it arrives at Breidablik with (L37), so it keeps the
	// station's motion as it leaves and gains the other's as it arrives, and none of the star's pull.
	const auto inCourse = [&](std::uint64_t step)
	{
		const glm::dvec3 place = at(step);
		return place - fixture.Where("Star", fixture.world.Clock().Now()) - DriftOf(cruising, step);
	};

	// Its departure crossing, 184,000 km at 15 m/s² from rest to rest, about 1.9 hours, along the
	// course as it bends round Phestos.
	const double length = Transit::Length(cruising.course);
	const double across = Transit::Seconds(thrusters, cruising.departureClearance);
	const auto steps = [](double seconds) { return static_cast<std::uint64_t>(seconds / kStep); };
	for (const double share : {0.25, 0.5, 0.75})
	{
		const std::uint64_t when = cruising.departureStep + steps(share * across);
		const double covered = Transit::Covered(thrusters, cruising.departureClearance, share * across);
		CHECK(
		    glm::distance(inCourse(when), Transit::Along(cruising.course, covered / length).first) <
		    covered * 0.01);
	}

	// Out of every sphere about Phestos as the crossing ends, where the drive takes over.
	const glm::dvec3 out = at(cruising.departureStep + steps(across));
	for (const Manifest::Space::Keepout &keepout : PulseDrive(1.0f).keepouts)
		if (keepout.body.starts_with("Phestos"))
			CHECK(
			    glm::distance(out, fixture.Where(keepout.body, fixture.world.Clock().Now())) >
			    keepout.radius);

	// Its arrival crossing: a straight line along the course's last leg to where it arrives, Briseis
	// Highport's standoff.
	const double into = Transit::Seconds(thrusters, cruising.arrivalClearance);
	const std::uint64_t arriving = cruising.arrivalStep - steps(into);
	const glm::dvec3 entered = inCourse(arriving);
	const glm::dvec3 middle = inCourse(cruising.arrivalStep - steps(into / 2.0));
	const glm::dvec3 last = inCourse(cruising.arrivalStep - 1);
	CHECK(glm::length(entered - last) == doctest::Approx(cruising.arrivalClearance).epsilon(0.01));
	CHECK(
	    glm::length(glm::cross(glm::normalize(middle - entered), glm::normalize(last - entered))) <
	    1.0e-3);
	CHECK(
	    glm::distance(
	        at(cruising.arrivalStep + 1), fixture.Where("Breidablik", fixture.world.Clock().Now())) <
	    Manifest::Space::CruiseTravel::kArrivalStandoff * 2.0);
}


TEST_CASE("Cruise: an estimate thrusts and takes what the cruise settled does, within a hundredth")
{
	// Two stations low about Phestos, a fifth of their orbit apart, beside Alba's own.
	Manifest::Space::StarSystem system = Alba();
	system.bodies.push_back(
	    AiTests::MakeBody("Low", Manifest::Space::BodyKind::Station, "Phestos", 763.0, 0.0, {1.2e7}));
	system.bodies.push_back(
	    AiTests::MakeBody(
	        "Near", Manifest::Space::BodyKind::Station, "Phestos", 763.0, 0.0,
	        {1.2e7, 0.0, 0.0, 0.0, 0.0, 1.25663706}));
	Manifest::Space::Resolve(system);
	const auto changed = [](const std::vector<Manifest::Space::CruisePush> &pushes)
	{
		double change = 0.0;
		for (const Manifest::Space::CruisePush &push : pushes)
			change += push.acceleration * push.seconds;
		return change;
	};
	const Manifest::Space::CruiseDrive torch{
	    .profile = Transit::MotionProfile{19.6133f, 14400.0f, 9.80665f}};
	Manifest::Space::CruiseDrive coasting = torch;
	coasting.profile->thrustShare = 0.25f;
	struct Way
	{
		Manifest::Space::CruiseDrive drive;
		std::string from;
		std::string to;
	};
	for (const Way &way :
	     {Way{torch, "Kaupangr", "Breidablik"}, Way{coasting, "Kaupangr", "Breidablik"},
	      Way{torch, "Low", "Near"}, Way{coasting, "Near", "Low"},
	      Way{PulseDrive(0.1f), "Kaupangr", "Breidablik"}})
		for (int day = 0; day < 800; day += 97)
		{
			CAPTURE(way.from);
			CAPTURE(way.to);
			CAPTURE(day);
			const double now = day * 86400.0;
			const glm::dvec3 from = Manifest::Space::EvaluateBody(
			                            system, static_cast<std::size_t>(system.Find(way.from)), now) +
			                        glm::dvec3{0.0, 0.0, 3000.0};
			const Manifest::Space::Settlement settled = Manifest::Space::SettleCruise(
			    system, way.drive, from, way.from, glm::dvec3{0.0}, ToBody(way.to), now, kStep);
			const std::optional<Manifest::Space::CruiseEstimate> estimate =
			    Manifest::Space::EstimateCruise(system, way.drive, from, way.from, way.to, now);
			REQUIRE(settled.cruise);
			REQUIRE(estimate);
			CHECK(
			    changed(settled.cruise->pushes) ==
			    doctest::Approx(changed(estimate->pushes)).epsilon(0.01));
			CHECK(
			    static_cast<double>(settled.cruise->steps) * kStep ==
			    doctest::Approx(estimate->seconds).epsilon(0.01));
		}

	// No estimate for a drive with no profile, nor to no body of the system.
	CHECK_FALSE(Manifest::Space::EstimateCruise(system, {}, {}, "Kaupangr", "Breidablik", 0.0));
	CHECK_FALSE(Manifest::Space::EstimateCruise(system, torch, {}, "Kaupangr", "Nowhere", 0.0));
}


TEST_CASE("Cruise: a pulse cruise saved mid-crossing and mid-coast flies on as the unsaved does")
{
	AlbaFixture unsaved;
	const entt::entity ship = unsaved.Ship(PulseDrive(0.1f));
	for (int step = 0; step < 5; ++step)
		unsaved.world.Step();
	unsaved.world.Commands().Push(Manifest::Space::Cruise{{}, ship, "Breidablik"});
	unsaved.world.Step();
	const Manifest::Space::Cruising cruising =
	    unsaved.world.Registry().get<Manifest::Space::Cruising>(ship);
	const auto forward = [](AlbaFixture &fixture, std::uint64_t step)
	{
		while (fixture.world.Clock().Step() < step)
			fixture.world.FastForward(step);
	};
	const std::uint64_t crossing = cruising.departureStep + std::uint64_t{3600} * 60;
	const std::uint64_t coasting = (cruising.departureStep + cruising.arrivalStep) / 2;
	const std::uint64_t end = cruising.arrivalStep + 60;
	for (const std::uint64_t saved : {crossing, coasting})
	{
		CAPTURE(saved);
		AlbaFixture original;
		original.world.Load(unsaved.world.Save());
		forward(original, saved);
		AlbaFixture loaded;
		loaded.world.Load(original.world.Save());
		REQUIRE(loaded.world.Registry().all_of<Manifest::Space::Cruising>(ship));

		// Stepped a minute, then passed over to the end, each alike.
		for (int step = 0; step < 3600; ++step)
		{
			original.world.Step();
			loaded.world.Step();
		}
		CHECK(loaded.world.Save() == original.world.Save());
		forward(original, end);
		forward(loaded, end);
		CHECK(loaded.world.Save() == original.world.Save());
		CHECK(loaded.world.Registry().get<Jettison::Physics::LocalFrame>(ship).body == "Breidablik");
	}
}


TEST_CASE("Cruise: a drive still thrusting within a sphere once its rounds are spent is refused")
{
	const Manifest::Space::StarSystem system = Alba();
	const glm::dvec3 from =
	    Manifest::Space::EvaluateBody(system, static_cast<std::size_t>(system.Find("Kaupangr")), 0.0) +
	    glm::dvec3{0.0, 0.0, 3000.0};

	// A sphere about the star the whole course lies in: the drive may not thrust anywhere.
	Manifest::Space::CruiseDrive drive = PulseDrive(1.0f);
	drive.keepouts.push_back({"Star", 1.0e12});
	const Manifest::Space::Settlement refused = Manifest::Space::SettleCruise(
	    system, drive, from, "Kaupangr", glm::dvec3{0.0}, ToBody("Breidablik"), 0.0, kStep, 0);
	CHECK_FALSE(refused.cruise);
	CHECK(refused.refusal == Manifest::Space::Reason::InsideRadius);

	// With its rounds, each crossing lengthened past the sphere, to half the course: thrusters all the
	// way, the drive thrusting nowhere.
	const Manifest::Space::Settlement settled = Manifest::Space::SettleCruise(
	    system, drive, from, "Kaupangr", glm::dvec3{0.0}, ToBody("Breidablik"), 0.0, kStep);
	REQUIRE(settled.cruise);
	CHECK(settled.cruise->pushes.empty());

	// A sphere about no body of the system.
	drive.keepouts.push_back({"Nowhere", 1.0});
	CHECK(
	    Manifest::Space::SettleCruise(
	        system, drive, from, "Kaupangr", glm::dvec3{0.0}, ToBody("Breidablik"), 0.0, kStep)
	        .refusal == Manifest::Space::Reason::NoSuchBody);
}
