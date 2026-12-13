#include <manifest/client/HelmReadout.h>

#include <algorithm>
#include <cmath>

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>

#include <jettison/dock/Docks.h>
#include <jettison/physics/Components.h>
#include <jettison/physics/PhysicsWorld.h>
#include <jettison/sim/Snapshot.h>

#include <manifest/content/Content.h>
#include <manifest/types/Units.h>
#include <manifest/world/State.h>

namespace Manifest::Client
{
namespace
{
// A vehicle rests on its berth with its centre half its height above the deck (Dock::Docks).
constexpr double kRestingShare = 0.5;

// The fastest contact a server's is believed, in metres a second: past any two ships' meeting.
constexpr double kMostContactSpeed = 100'000.0;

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
} // namespace


HelmReadout ReadHelm(
    const Jettison::Sim::SimWorld &world, const Manifest::Travel::Fleet &fleet, entt::entity ship,
    entt::entity station)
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
	readout.speed = glm::length(glm::dvec3{velocity->linear} - reference);

	const auto *docking = registry.try_get<Dock::Docking>(ship);
	const auto *vehicle = registry.try_get<Dock::Vehicle>(ship);
	if (docking == nullptr || vehicle == nullptr || !registry.valid(docking->berth))
		return readout;
	const Dock::VehicleDefinition *pDefinition = fleet.Docks().FindVehicle(vehicle->definition);
	const auto *berthAt = registry.try_get<Sim::Transform>(docking->berth);
	const auto *rails = registry.try_get<Physics::OnRails>(docking->berth);
	if (pDefinition == nullptr || berthAt == nullptr || rails == nullptr)
		return readout;

	// Where it would rest, and which way from the nose that is, in the ship's own axes.
	const double rest = double{pDefinition->height} * kRestingShare;
	const glm::dvec3 resting = berthAt->position + berthAt->orientation * glm::dvec3{0.0, rest, 0.0};
	const glm::dvec3 toBerth = glm::conjugate(at->orientation) * (resting - at->position);
	readout.berth = true;
	readout.distance = glm::length(toBerth);
	readout.bearing = std::llround(Degrees(std::atan2(toBerth.x, -toBerth.z)));
	readout.elevation = std::llround(Degrees(std::atan2(toBerth.y, std::hypot(toBerth.x, toBerth.z))));

	// Against the berth, in its axes, as the docks measure the clamp. The place it rests at moves as
	// the platform carries it, over the step to come.
	const glm::dquat inverse = glm::conjugate(berthAt->orientation);
	const glm::dvec3 off = inverse * (at->position - berthAt->position) - glm::dvec3{0.0, rest, 0.0};
	const glm::dquat turned = inverse * at->orientation;
	const glm::dvec3 moving{
	    fleet.Physics()
	        .RailsVelocity(
	            Sim::FrameOf(registry, docking->berth),
	            {rails->body, rails->offset + rails->turn * glm::dvec3{0.0, rest, 0.0}, rails->turn},
	            Physics::LocalFrameOf(registry, docking->berth),
	            world.Clock().TimeAt(world.Clock().Step() + 1), world.FixedStep())
	        .linear};
	readout.across = Reading(std::hypot(off.x, off.z), Dock::kClampAcross);
	readout.height = Reading(std::abs(off.y), Dock::kClampAbove);
	readout.top = Reading(Between(turned * kUp, kUp), Dock::kClampUpDegrees);
	readout.nose = Reading(Between(turned * kNose, kNose), Dock::kClampNoseDegrees);
	const glm::dvec3 against = glm::dvec3{velocity->linear} - moving;
	readout.closing = Reading(glm::length(against), Dock::kClampSpeed);

	// What a contact with the berth would be billed, from above it: the speed along its normal.
	const Content::DamageTuning &damage = fleet.Content().tuning.damage;
	const double descent = -(inverse * against).y;
	const auto *body = registry.try_get<Physics::Body>(ship);
	if (body != nullptr && off.y > 0.0 && descent >= damage.safeSpeed &&
	    off.y <= descent * kContactSoonSeconds)
	{
		readout.hard = true;
		readout.descent = descent;
		readout.estimate =
		    Manifest::Travel::RepairBill(damage, double{body->mass}, static_cast<float>(descent));
	}
	return readout;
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
} // namespace Manifest::Client
