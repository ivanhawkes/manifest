#include <manifest/client/HelmReadout.h>

#include <algorithm>
#include <cmath>
#include <numeric>
#include <vector>

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>

#include <jettison/dock/Docks.h>
#include <jettison/physics/Components.h>
#include <jettison/physics/Flight.h>
#include <jettison/physics/Parts.h>
#include <jettison/physics/PhysicsWorld.h>
#include <jettison/sim/Snapshot.h>

#include <manifest/content/Content.h>
#include <manifest/travel/Travel.h>
#include <manifest/types/Units.h>
#include <manifest/world/LifeSupport.h>
#include <manifest/world/State.h>

namespace Manifest::Client
{
namespace
{
// A vehicle rests on its berth with its centre half its height above the deck (Dock::Docks).
constexpr double kRestingShare = 0.5;

// The fastest contact a server's is believed, in metres a second: past any two ships' meeting.
constexpr double kMostContactSpeed = 100'000.0;

// A standard gravity, in metres a second squared.
constexpr double kGravity = 9.80665;

// Less than this, in g, presses the pilot no way worth the telling: it reads 0.0.
constexpr double kLeastGravity = 0.05;

// Under this height a ship is taken to rest on what is below it: well past a resting body's slack.
constexpr double kRestingMetres = 0.1;

constexpr double kPercent = 100.0;

// The most of a store a server's is believed, in kilograms: past any hull's, and a whole number's.
constexpr double kMostKilograms = 1e12;

const glm::dvec3 kUp{0.0, 1.0, 0.0};
const glm::dvec3 kNose{0.0, 0.0, -1.0};

ClampReading Reading(double value, double limit)
{
	return {value, limit, value <= limit};
}


double Degrees(double radians)
{
	return glm::degrees(radians);
}


// The angle between two unit vectors, in degrees.
double Between(const glm::dvec3 &a, const glm::dvec3 &b)
{
	return Degrees(std::acos(std::clamp(glm::dot(a, b), -1.0, 1.0)));
}


// What is below the ship along its own down axis, from its underside: the world's bodies, and the ships
// near it that the world does not hold, by their hulls' shapes, placed on the station as the world has
// it now: with no station they have no place.
void ReadHeight(
    const Jettison::Sim::SimWorld &world, const Manifest::Travel::Fleet &fleet, entt::entity ship,
    const Jettison::Sim::Transform *pStation, std::span<const Remote::ShipMotion> near,
    double halfHeight, HelmReadout &readout)
{
	namespace Physics = Jettison::Physics;
	const entt::registry &registry = world.Registry();
	const auto &at = registry.get<Jettison::Sim::Transform>(ship);
	const glm::dvec3 down = at.orientation * -kUp;

	// Cast from its middle, so a deck its underside is pressed into is not missed.
	double reach = halfHeight + kHeightMetres;
	glm::dvec3 normal{0.0};
	Physics::Velocity moving;
	glm::dvec3 arm{0.0};
	Physics::CastOptions options;
	options.ignore = ship;
	if (const auto hit = fleet.Physics().CastRay(
	        Jettison::Sim::FrameOf(registry, ship), at.position, down, reach, options))
	{
		readout.over = true;
		reach = hit->distance;
		normal = hit->normal;
		if (const auto *body = registry.try_get<Physics::Velocity>(hit->entity))
			moving = *body;
		if (const auto *body = registry.try_get<Jettison::Sim::Transform>(hit->entity))
			arm = hit->point - body->position;
	}
	for (const Remote::ShipMotion &other : near)
	{
		if (pStation == nullptr || fleet.Docks().FindVehicle(other.hull) == nullptr)
			continue;
		const glm::dvec3 position = Jettison::Sim::ToWorld(*pStation, other.transform.position);
		const glm::dquat orientation = pStation->orientation * other.transform.orientation;
		const glm::dquat inverse = glm::conjugate(orientation);
		const auto hit = fleet.Physics().CastRayOnShape(
		    Jettison::Dock::Docks::VehicleShape(other.hull), inverse * (at.position - position),
		    inverse * down, reach);
		if (!hit)
			continue;
		readout.over = true;
		reach = hit->distance;
		normal = orientation * glm::dvec3{hit->normal};
		moving = other.velocity;
		arm = orientation * hit->point;
	}
	if (!readout.over)
		return;
	const glm::dvec3 surface = glm::dvec3{moving.linear} + glm::cross(glm::dvec3{moving.angular}, arm);
	readout.above = std::max(reach - halfHeight, 0.0);
	readout.sinking =
	    -glm::dot(glm::dvec3{registry.get<Physics::Velocity>(ship).linear} - surface, normal);
	readout.low = readout.above <= kLowMetres;
}


// What its thrusters fire, and what the pilot feels of it.
void ReadThrust(
    const Jettison::Physics::Thrust &thrust, const Jettison::Physics::Handling &handling,
    HelmReadout &readout)
{
	using Jettison::Physics::Capability;
	readout.flown = true;
	readout.thrustRight = std::llround(double{thrust.linear.x} * kPercent);
	readout.thrustUp = std::llround(double{thrust.linear.y} * kPercent);
	readout.thrustAhead = std::llround(-double{thrust.linear.z} * kPercent);
	readout.felt = !readout.over || readout.above > kRestingMetres;
	if (!readout.felt)
		return;

	// Pressed the way opposite the one the ship is pushed.
	const glm::dvec3 pressed =
	    -glm::dvec3{thrust.linear} *
	    glm::dvec3{
	        Capability(handling.lateral), Capability(handling.vertical),
	        Capability(thrust.linear.z < 0.0f ? handling.forward : handling.reverse)} /
	    kGravity;
	readout.gravity = glm::length(pressed);
	const glm::dvec3 most = glm::abs(pressed);
	if (readout.gravity < kLeastGravity)
		return;
	if (most.z >= most.x && most.z >= most.y)
		readout.pressed = pressed.z > 0.0 ? "back" : "forward";
	else if (most.y >= most.x)
		readout.pressed = pressed.y > 0.0 ? "up" : "down";
	else
		readout.pressed = pressed.x > 0.0 ? "right" : "left";
}
} // namespace


HelmReadout ReadHelm(
    const Jettison::Sim::SimWorld &world, const Manifest::Travel::Fleet &fleet, entt::entity ship,
    entt::entity station, std::span<const Remote::ShipMotion> near)
{
	namespace Dock = Jettison::Dock;
	namespace Physics = Jettison::Physics;
	namespace Sim = Jettison::Sim;
	const entt::registry &registry = world.Registry();
	HelmReadout readout;
	const auto *at = registry.try_get<Sim::Transform>(ship);
	const auto *velocity = registry.try_get<Physics::Velocity>(ship);
	if (at == nullptr || velocity == nullptr)
		return readout;

	// Against the station as the flight model takes it: its velocity if it has one, else still.
	glm::dvec3 reference{0.0};
	if (registry.valid(station))
		if (const auto *moving = registry.try_get<Physics::Velocity>(station))
			reference = glm::dvec3{moving->linear};
	readout.drift = glm::dvec3{velocity->linear} - reference;
	readout.speed = glm::length(readout.drift);
	const auto towards = [&at](const glm::dvec3 &place, const glm::dvec3 &against)
	{
		const glm::dvec3 off = place - at->position;
		const double length = glm::length(off);
		return length > 0.0 ? glm::dot(against, off) / length : 0.0;
	};
	const Sim::Transform *stationAt =
	    registry.valid(station) ? registry.try_get<Sim::Transform>(station) : nullptr;

	// How far off a place is, and which way from the nose, in the ship's own axes.
	const auto find = [&at](const glm::dvec3 &place, double &distance, auto &bearing, auto &elevation)
	{
		const glm::dvec3 off = glm::conjugate(at->orientation) * (place - at->position);
		distance = glm::length(off);
		bearing = std::llround(Degrees(std::atan2(off.x, -off.z)));
		elevation = std::llround(Degrees(std::atan2(off.y, std::hypot(off.x, off.z))));
	};
	if (stationAt != nullptr)
	{
		readout.approach = towards(stationAt->position, readout.drift);
		readout.station = true;
		find(
		    stationAt->position, readout.stationDistance, readout.stationBearing,
		    readout.stationElevation);
	}

	if (const Physics::Part *pGear = Manifest::Travel::GearOf(registry, ship))
	{
		const Physics::PartState state = Physics::StateOf(*pGear);
		readout.gear = state == Physics::PartState::Out      ? "down"
		               : state == Physics::PartState::Stowed ? "up"
		                                                     : "moving";
		readout.gearOut = pGear->target > 0.0;
	}

	// A ship clamped to its pad is not over it, nor flown.
	const auto *docking = registry.try_get<Dock::Docking>(ship);
	const auto *vehicle = registry.try_get<Dock::Vehicle>(ship);
	const Dock::VehicleDefinition *pDefinition =
	    vehicle != nullptr ? fleet.Docks().FindVehicle(vehicle->definition) : nullptr;
	const bool clamped = docking != nullptr && docking->stage == Dock::Stage::Docked;
	if (pDefinition != nullptr && !clamped)
		ReadHeight(
		    world, fleet, ship, stationAt, near, double{pDefinition->height} * kRestingShare, readout);
	const auto *handling = registry.try_get<Physics::Handling>(ship);
	if (handling != nullptr && !clamped)
		ReadThrust(Manifest::Travel::Fired(registry, ship), *handling, readout);

	// What a contact with what is below would be billed or, from further off, one with the berth, from
	// above it: the speed along its normal, with how far off it is.
	const Content::DamageTuning &damage = fleet.Content().tuning.damage;
	const auto *body = registry.try_get<Physics::Body>(ship);
	const auto warn = [&](double off, double descent)
	{
		if (body == nullptr || descent < damage.safeSpeed || off > descent * kContactSoonSeconds)
			return;
		readout.hard = true;
		readout.descent = descent;
		readout.estimate =
		    Manifest::Travel::RepairBill(damage, double{body->mass}, static_cast<float>(descent));
	};
	if (readout.over)
		warn(readout.above, readout.sinking);

	if (docking == nullptr || !registry.valid(docking->berth))
		return readout;
	const auto *berthAt = registry.try_get<Sim::Transform>(docking->berth);
	const auto *rails = registry.try_get<Physics::OnRails>(docking->berth);
	if (pDefinition == nullptr || berthAt == nullptr || rails == nullptr)
		return readout;

	// Where it would rest.
	const double rest = double{pDefinition->height} * kRestingShare;
	const glm::dvec3 resting = berthAt->position + berthAt->orientation * glm::dvec3{0.0, rest, 0.0};
	readout.berth = true;
	find(resting, readout.distance, readout.bearing, readout.elevation);
	readout.gearWarning = !readout.gearOut && docking->stage != Dock::Stage::Leaving &&
	                      readout.distance < kGearWarnMetres;

	// Against the berth, in its axes, as the docks measure the clamp. The place it rests at moves as
	// the platform carries it, over the step to come.
	const glm::dquat inverse = glm::conjugate(berthAt->orientation);
	const glm::dvec3 off = inverse * (at->position - berthAt->position) - glm::dvec3{0.0, rest, 0.0};
	const glm::dquat turned = inverse * at->orientation;
	const glm::dvec3 moving{fleet.Physics()
	                            .RailsVelocity(
	                                Sim::FrameOf(registry, docking->berth),
	                                Jettison::Physics::PlaceOn(*rails, {0.0, rest, 0.0}),
	                                Physics::LocalFrameOf(registry, docking->berth),
	                                world.Clock().TimeAt(world.Clock().Step() + 1), world.FixedStep())
	                            .linear};
	readout.across = Reading(std::hypot(off.x, off.z), Dock::kClampAcross);
	readout.height = Reading(std::abs(off.y), Dock::kClampAbove);
	readout.top = Reading(Between(turned * kUp, kUp), Dock::kClampUpDegrees);
	readout.nose = Reading(Between(turned * kNose, kNose), Dock::kClampNoseDegrees);
	const glm::dvec3 against = glm::dvec3{velocity->linear} - moving;
	readout.closing = Reading(glm::length(against), Dock::kClampSpeed);
	readout.approach = towards(resting, against);
	if (stationAt != nullptr)
		readout.berthAt = glm::conjugate(stationAt->orientation) * (resting - stationAt->position);
	if (!readout.over && off.y > 0.0)
		warn(off.y, -(inverse * against).y);
	return readout;
}


void ReadStores(const Query::ShipView &ship, const Content::ContentSet &content, HelmReadout &readout)
{
	// A server's numbers: one that is none reads as nothing.
	const auto sum = [](const std::vector<double> &parts)
	{
		const double total = std::accumulate(parts.begin(), parts.end(), 0.0);
		return std::isfinite(total) ? std::max(total, 0.0) : 0.0;
	};
	const auto store = [&sum](double held, double most, std::int64_t &kilograms, bool &low)
	{
		const double bounded = std::min(sum({held}), kMostKilograms);
		kilograms = std::llround(bounded);
		low = most > 0.0 && bounded < most * kLowShare;
	};
	store(ship.fuel.reactionMass, ship.fuelTanks.reactionMass, readout.reactionMass, readout.massLow);
	store(ship.fuel.pellets, ship.fuelTanks.pellets, readout.pellets, readout.pelletsLow);

	const Content::ShipClassSpec *pHull = Content::FindHull(content, ship.hullId);
	if (pHull == nullptr)
		return;
	if (pHull->occupants.value_or(0) > 0)
	{
		readout.oxygenDays =
		    sum({World::AirOf(
		             content, *pHull, ship.systems, ship.lifeSupport, World::PeopleOf(ship.passengers))
		             .Days()});
		readout.oxygenLow = readout.oxygenDays < kLowOxygenDays;
	}
	const auto rating = [pHull](Core::EffectStat stat)
	{
		const auto found = pHull->baseStats.find(stat);
		return found != pHull->baseStats.end() ? found->second : 0.0;
	};
	readout.shieldFront = rating(Core::EffectStat::ShieldFront);
	readout.shieldSide = rating(Core::EffectStat::ShieldSide);
	readout.shieldRear = rating(Core::EffectStat::ShieldRear);
	readout.shielded =
	    readout.shieldFront > 0.0 || readout.shieldSide > 0.0 || readout.shieldRear > 0.0;
}


void ReadHull(const Query::ShipView &ship, std::uint64_t step, double fixedStep, HelmReadout &readout)
{
	readout.repairs = std::clamp<std::int64_t>(ship.repairs, 0, Core::kMaxCredits);
	readout.owed = std::clamp<std::int64_t>(ship.owed, 0, Core::kMaxCredits);
	if (!ship.contact)
		return;
	const World::HardContact &contact = *ship.contact;
	// One still to come is as old as the step count wraps to, so not told.
	readout.contact = contact.bill > 0 && contact.bill <= Core::kMaxCredits && contact.speed > 0.0 &&
	                  contact.speed <= kMostContactSpeed &&
	                  static_cast<double>(step - contact.step) * fixedStep <= kContactShownSeconds;
	if (!readout.contact)
		return;
	readout.contactSpeed = contact.speed;
	readout.contactBill = contact.bill;
}


void ReadRescue(const Query::ShipView &ship, const Content::ContentSet &content, HelmReadout &readout)
{
	const Content::ShipClassSpec *pHull = Content::FindHull(content, ship.hullId);
	if (pHull == nullptr)
		return;
	const double days =
	    World::AirOf(content, *pHull, ship.systems, ship.lifeSupport, World::PeopleOf(ship.passengers))
	        .Days();
	if (ship.journey && ship.journey->Towed())
	{
		readout.rescue = "tow";
		readout.towedTo = ship.journey->venueId;
	}
	else if (ship.journey && ship.journey->rescueFee > 0 && ship.journey->leg == World::Leg::Arrived)
		readout.rescue = "paid";
	else if (days < kLowOxygenDays)
	{
		readout.rescue = "low";
		readout.airDays = std::max(days, 0.0);
	}
	else
		return;
	readout.rescueFee = std::min(
	    readout.rescue == "low" ? Manifest::Travel::RescueFee(content, ship.hullId)
	                            : ship.journey->rescueFee,
	    Core::kMaxCredits);
}
} // namespace Manifest::Client
