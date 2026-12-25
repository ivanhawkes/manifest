#include <manifest/client/Prediction.h>

#include <algorithm>
#include <cmath>
#include <numeric>

#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>

#include <jettison/ai/Helm.h>
#include <jettison/core/Assert.h>
#include <jettison/dock/Docks.h>
#include <jettison/physics/Flight.h>
#include <jettison/physics/Parts.h>
#include <jettison/physics/PhysicsWorld.h>
#include <jettison/time/FixedStep.h>

#include <manifest/content/Gear.h>
#include <manifest/host/Start.h>

namespace Manifest::Client
{
namespace
{
namespace Dock = Jettison::Dock;
namespace Physics = Jettison::Physics;
namespace Sim = Jettison::Sim;

// The predicted world draws no random numbers that matter: its ship's motion is physics'.
constexpr std::uint64_t kSeed = 0;

// The Flights the server's step rate is measured over: a second's, about twenty, which smooths the
// jitter of their arrivals; and the least span measured, before which the world's own rate is taken.
constexpr std::chrono::duration<double> kRateSeconds{1.0};
constexpr std::chrono::duration<double> kLeastRateSeconds{0.25};

// The Flys whose completions the lead is the mean of: a second's while the controls change.
constexpr std::size_t kLeadSamples = 20;


// kMostLeadSeconds in the world's steps.
std::uint64_t MostLead(const Sim::SimWorld &world)
{
	return Jettison::Time::StepsFor(
	           kMostLeadSeconds, world.FixedStep(), Jettison::Time::StepRounding::Nearest)
	    .value();
}


// The ship's stage with a berth, none for a ship with no business with one.
std::optional<Dock::Stage> StageOf(const Dock::Docking *pDocking)
{
	return pDocking != nullptr ? std::optional{pDocking->stage} : std::nullopt;
}


std::optional<Dock::Stage> StageOf(const std::optional<Remote::FlightDocking> &docking)
{
	return docking ? std::optional{docking->stage} : std::nullopt;
}


// How far out the ship's gear is, out for a ship with none.
double GearOf(const entt::registry &registry, entt::entity ship)
{
	const Physics::Part *pGear = Travel::GearOf(registry, ship);
	return pGear != nullptr ? pGear->position : 1.0;
}
} // namespace


Prediction::Prediction(
    const Content::ContentSet &content, const Remote::Flight &flight, std::string_view hullId,
    std::string_view companyId)
    : m_world{Host::kFixedStep, kSeed}, m_fleet{Travel::AttachSpace(m_world, content)},
      m_pilot{Travel::ControllerOf(companyId)}
{
	const Content::VenueDefinition *pVenue = Content::FindVenue(content, flight.frame);
	JETTISON_VERIFY(pVenue != nullptr);
	m_station = Travel::OpenStation(m_world, m_fleet, *pVenue);
	m_ship = m_world.Registry().create();
	m_fleet.Embody(m_world, m_ship, m_station, hullId, companyId);
	m_world.Apply(Jettison::Ai::TakeHelm{m_pilot, m_ship});

	// Until a Fly's completion measures it, the most.
	m_stats.lead = MostLead(m_world);
}


void Prediction::Take(const Remote::Flight &flight)
{
	const Clock::time_point now = Clock::now();
	m_previous = std::exchange(m_newest, flight);
	m_heard.emplace_back(now, flight.step);
	while (m_heard.size() > 2 && now - m_heard[1].first >= kRateSeconds)
		m_heard.pop_front();

	// A step the predictor keeps is gone back to; one it has not run, or no longer keeps, joined at.
	const std::uint64_t clock = m_world.Clock().Step();
	if (flight.step >= clock || clock - flight.step > Sim::Predictor::kWindow)
	{
		Join(flight);
		return;
	}

	// Run again since it was predicted, from a correction at an earlier step: nothing to compare.
	const auto predicted = m_history.find(flight.step);
	if (predicted == m_history.end())
		return;
	const Sim::Transform &was = predicted->second.transform;
	const Sim::Transform &is = flight.ship.transform;
	const double metres = glm::distance(was.position, is.position);
	const double drift = glm::distance(predicted->second.velocity.linear, flight.ship.velocity.linear);
	const double degrees = glm::degrees(
	    2.0 * std::acos(std::clamp(std::abs(glm::dot(was.orientation, is.orientation)), 0.0, 1.0)));
	m_stats.lastMetres = metres;
	m_stats.worstMetres = std::max(m_stats.worstMetres, metres);
	if (metres <= kCorrectMetres && drift <= kCorrectMetresPerSecond && degrees <= kCorrectDegrees &&
	    predicted->second.stage == StageOf(flight.docking) &&
	    std::abs(predicted->second.gear - double{flight.ship.gear}) <= kCorrectGear)
		return;
	(void)m_predictor->Correct(flight.step, [&](Sim::SimWorld &) { Write(flight); });
	m_history.erase(m_history.upper_bound(flight.step), m_history.end());
	++m_stats.corrections;
}


double Prediction::Seconds(double alpha) const
{
	if (m_heard.empty())
		return 0.0;
	const double target = Estimated() + static_cast<double>(m_stats.lead);
	const double steps = target - static_cast<double>(m_world.Clock().Step()) - alpha;
	return std::max(steps, 0.0) * m_world.FixedStep();
}


void Prediction::Step()
{
	const entt::registry &registry = m_world.Registry();
	m_history[m_world.Clock().Step()] = {
	    registry.get<Sim::Transform>(m_ship), registry.get<Physics::Velocity>(m_ship),
	    StageOf(registry.try_get<Dock::Docking>(m_ship)), GearOf(registry, m_ship)};
	m_predictor->Step();

	// No Flight older than the steps kept is compared.
	const std::uint64_t clock = m_world.Clock().Step();
	if (clock > Sim::Predictor::kWindow)
		m_history.erase(m_history.begin(), m_history.lower_bound(clock - Sim::Predictor::kWindow));
}


void Prediction::Steer(const Travel::Fly &fly, std::uint64_t sequence)
{
	const entt::entity reference = fly.referenceVenueId.empty()
	                                   ? entt::null
	                                   : m_fleet.StationOf(m_world.Registry(), fly.referenceVenueId);
	m_world.Commands().Push(
	    Physics::SetFlightControls{m_pilot, m_ship, Travel::ControlsOf(fly, reference)});
	if (!m_heard.empty())
		m_sent[sequence] = static_cast<std::uint64_t>(Estimated());
}


void Prediction::Gear(bool out)
{
	m_world.Commands().Push(
	    Physics::DrivePart{m_pilot, m_ship, std::string{Content::kGearPart}, out ? 1.0 : 0.0});
}


void Prediction::Completed(std::uint64_t sequence, std::uint64_t step)
{
	const auto sent = m_sent.find(sequence);
	if (sent == m_sent.end())
		return;

	// The steps from the server's step estimated as it was sent to the one it ran at: the lead it
	// needed to run when it was predicted to.
	m_needed.push_back(static_cast<std::int64_t>(step) - static_cast<std::int64_t>(sent->second));
	m_sent.erase(m_sent.begin(), std::next(sent));
	if (m_needed.size() > kLeadSamples)
		m_needed.pop_front();
	const double mean =
	    static_cast<double>(std::accumulate(m_needed.begin(), m_needed.end(), std::int64_t{0})) /
	    static_cast<double>(m_needed.size());
	m_stats.lead = static_cast<std::uint64_t>(
	    std::clamp(std::round(mean), 0.0, static_cast<double>(MostLead(m_world))));
}


std::vector<Remote::ShipMotion> Prediction::ByStation(const Remote::Flight &flight) const
{
	// Where the station was as the server's step ended: it orbits hundreds of metres a step.
	const entt::registry &registry = m_world.Registry();
	const Sim::Transform station = m_fleet.Physics().RailsPlace(
	    Sim::FrameOf(registry, m_station), registry.get<Physics::OnRails>(m_station),
	    static_cast<double>(flight.step) * m_world.FixedStep());
	std::vector<Remote::ShipMotion> ships = flight.near;
	for (Remote::ShipMotion &ship : ships)
		ship.transform = {
		    Sim::ToLocal(station, ship.transform.position),
		    glm::conjugate(station.orientation) * ship.transform.orientation};
	return ships;
}


std::vector<Remote::ShipMotion> Prediction::Near() const
{
	std::vector<Remote::ShipMotion> shown = ByStation(m_newest);
	if (m_heard.empty() || m_previous.step >= m_newest.step)
		return shown;
	const std::vector<Remote::ShipMotion> previous = ByStation(m_previous);
	const double alpha = std::clamp(
	    (Estimated() - static_cast<double>(m_newest.step)) /
	        static_cast<double>(m_newest.step - m_previous.step),
	    0.0, 1.0);
	for (Remote::ShipMotion &ship : shown)
	{
		const auto from = std::ranges::find(previous, ship.shipId, &Remote::ShipMotion::shipId);
		if (from == previous.end())
			continue;
		ship.transform.position = glm::mix(from->transform.position, ship.transform.position, alpha);
		ship.transform.orientation =
		    glm::slerp(from->transform.orientation, ship.transform.orientation, alpha);
		ship.gear = std::lerp(from->gear, ship.gear, static_cast<float>(alpha));
	}
	return shown;
}


double Prediction::Estimated() const
{
	const auto &[first, firstStep] = m_heard.front();
	const auto &[last, lastStep] = m_heard.back();
	const std::chrono::duration<double> span = last - first;
	const double rate = span >= kLeastRateSeconds && lastStep > firstStep
	                        ? static_cast<double>(lastStep - firstStep) / span.count()
	                        : 1.0 / m_world.FixedStep();
	const std::chrono::duration<double> since = Clock::now() - last;
	return static_cast<double>(lastStep) + since.count() * rate;
}


void Prediction::Write(const Remote::Flight &flight)
{
	entt::registry &registry = m_world.Registry();
	registry.get<Sim::Transform>(m_ship) = flight.ship.transform;
	registry.get<Physics::Velocity>(m_ship) = flight.ship.velocity;
	const entt::entity reference = flight.referenceVenueId.empty()
	                                   ? entt::null
	                                   : m_fleet.StationOf(registry, flight.referenceVenueId);
	registry.get<Physics::FlightControls>(m_ship) = {
	    flight.linear, flight.angular, flight.assist, reference};

	if (auto *pParts = registry.try_get<Physics::Parts>(m_ship))
		for (Physics::Part &part : pParts->parts)
			if (part.name == Content::kGearPart)
			{
				part.position = double{flight.ship.gear};
				part.target = flight.ship.gearOut ? 1.0 : 0.0;
			}

	// Taken off its berth: let go, and the berth freed.
	const Dock::Platform &platform = registry.get<Dock::Platform>(m_station);
	for (const entt::entity berthEntity : platform.berths)
		if (Dock::Berth &berth = registry.get<Dock::Berth>(berthEntity); berth.vehicle == m_ship)
		{
			berth.state = Dock::BerthState::Free;
			berth.vehicle = entt::null;
		}
	registry.remove<Dock::Docking>(m_ship);
	registry.remove<Physics::OnRails>(m_ship);
	if (Physics::Body body = registry.get<Physics::Body>(m_ship);
	    body.kind != Physics::BodyKind::Dynamic)
	{
		body.kind = Physics::BodyKind::Dynamic;
		registry.replace<Physics::Body>(m_ship, body);
	}

	// Then put on the server's, by its number, a berth the station does not have taken as none. A ship
	// queued is kept out of the platform's queue: the predicted world holds no other ship, so its docks
	// would give it a berth at once, which the server gives only when one is free.
	if (!flight.docking)
		return;
	const Remote::FlightDocking &docking = *flight.docking;
	const entt::entity berthEntity = docking.berth >= 1 && docking.berth <= platform.berths.size()
	                                     ? platform.berths[docking.berth - 1]
	                                     : entt::entity{entt::null};
	if (berthEntity == entt::null && docking.stage != Dock::Stage::Queued)
		return;
	if (docking.stage == Dock::Stage::Docked)
	{
		// Clamped as the docks clamp, on the berth's rails, where the server's ship is.
		m_fleet.Docks().Park(m_world, m_ship, berthEntity);
		registry.get<Sim::Transform>(m_ship) = flight.ship.transform;
		registry.get<Physics::Velocity>(m_ship) = flight.ship.velocity;
	}
	registry.emplace_or_replace<Dock::Docking>(
	    m_ship, Dock::Docking{m_station, berthEntity, docking.stage, docking.fly, docking.feature});
	if (berthEntity == entt::null)
		return;
	Dock::Berth &berth = registry.get<Dock::Berth>(berthEntity);
	berth.state = docking.state;
	berth.vehicle = m_ship;
	berth.lapses = docking.lapses;
	berth.nearest = docking.nearest;
}


void Prediction::Join(const Remote::Flight &flight)
{
	m_world.StartAt(flight.step);
	m_predictor.emplace(m_world);
	Write(flight);
	m_history.clear();
	++m_stats.joins;
}
} // namespace Manifest::Client
