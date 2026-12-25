#pragma once

#include <entt/entt.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <jettison/dock/Docks.h>
#include <jettison/physics/Components.h>
#include <jettison/sim/Controller.h>
#include <jettison/sim/Predictor.h>
#include <jettison/sim/SimWorld.h>
#include <jettison/sim/Snapshot.h>

#include <manifest/content/Content.h>
#include <manifest/remote/Protocol.h>
#include <manifest/travel/Travel.h>

namespace Manifest::Client
{
// How far the predicted ship may be from the server's at a step before the client goes back to it: less
// than a pilot sees closing on a berth, whose clamp takes tens of centimetres and a few degrees.
inline constexpr double kCorrectMetres = 0.05;
inline constexpr double kCorrectMetresPerSecond = 0.02;
inline constexpr double kCorrectDegrees = 0.5;

// The same for its landing gear, as a share of its way.
inline constexpr double kCorrectGear = 0.1;

// The most the client runs ahead of the newest step it has heard from the server: the 320 ms round
// trip that flying holds to (L81), within the steps the predictor keeps (Jettison::Sim::Predictor).
inline constexpr double kMostLeadSeconds = 0.32;

// What prediction has done since it began: the corrections (the world taken back to a step of the
// server's and run again), the joins (the server's state taken as it stood, at its step), the lead in
// steps, and how far apart the two ships were at the last step compared and at the worst.
struct PredictionStats
{
	std::uint64_t corrections{0};
	std::uint64_t joins{0};
	std::uint64_t lead{0};
	double lastMetres{0.0};
	double worstMetres{0.0};
};

// The client's own ship flown on a server, predicted (docs/client.md, "Flying on a server"; L81): a
// world of its own made from the content, holding the station of the frame it flies in and the ship
// alone, so a save a step costs little (Jettison's prediction), and the ship's business with a berth as
// the Flights hold it, so the docks lift and clamp it as the server's do (L84). It runs ahead of the
// newest step heard from the server by the lead, the steps a Fly takes to reach the server, measured
// from the step each completed at and capped at kMostLeadSeconds; and it steps at the server's rate,
// measured from the Flights, so the server's own pace (its --speed, its catching up) is followed rather
// than the wall clock. A Flight is compared with what was predicted for its step, and beyond
// kCorrectMetres, kCorrectMetresPerSecond, kCorrectDegrees or kCorrectGear, or at another stage with
// its berth, the world goes back to it and runs again (Jettison::Sim::Predictor::Correct); one outside
// the steps kept is joined at. The server's ship is the truth: a Fly late at the server leaves the
// prediction to be pulled back. The other ships are not predicted: Near interpolates them from the
// Flights. Its steps are a stepper's (Jettison::Sim::Stepper, the shell's when it shows the world),
// paced by Seconds and stepping through Step alone.
class Prediction
{
  public:
	// Made of the content, the station of the venue the Flight's frame names and the ship of the hull,
	// commanded by its company and at its helm; joined at the first Flight taken. The content outlives
	// it, and must have the venue.
	Prediction(
	    const Content::ContentSet &content, const Remote::Flight &flight, std::string_view hullId,
	    std::string_view companyId);

	// A Flight as it arrives, newer than the last: the server's rate measured, and the world corrected
	// to it or joined at it.
	void Take(const Remote::Flight &flight);

	// The simulation seconds that run the world on to where the lead puts it ahead of the server's step
	// as estimated now, the world shown alpha of a step past its clock's step: a fraction of a step
	// past that is left to show. None while it is there or ahead, and before a Flight is taken.
	double Seconds(double alpha) const;

	// One step of the world through its predictor, what it predicted for the ship there kept to compare
	// the server's Flight of that step with.
	void Step();

	// The pilot's controls taken from the next step, as the Fly sent under the sequence asks; and that
	// Fly completed at the server's step, which measures the lead.
	void Steer(const Travel::Fly &fly, std::uint64_t sequence);

	void Completed(std::uint64_t sequence, std::uint64_t step);

	// The landing gear driven out or up from the next step, as the pilot's Gear sent asks.
	void Gear(bool out);

	// The ships about it, a Flight's interval behind the server's step as estimated now, interpolated
	// between the two newest Flights, each placed in the station's axes: the station moves tens of
	// kilometres a second, so a place in the frame a step old is nowhere near it. Their velocities stay
	// as the Flight has them: against the station, in the frame's axes.
	std::vector<Remote::ShipMotion> Near() const;

	const Remote::Flight &Newest() const
	{
		return m_newest;
	}

	Jettison::Sim::SimWorld &World()
	{
		return m_world;
	}

	const Jettison::Sim::SimWorld &World() const
	{
		return m_world;
	}

	const Travel::Fleet &Fleet() const
	{
		return m_fleet;
	}

	entt::entity Ship() const
	{
		return m_ship;
	}

	entt::entity Station() const
	{
		return m_station;
	}

	const PredictionStats &Stats() const
	{
		return m_stats;
	}

  private:
	using Clock = std::chrono::steady_clock;

	// The ship at a step, as predicted.
	struct Predicted
	{
		Jettison::Sim::Transform transform;
		Jettison::Physics::Velocity velocity;
		std::optional<Jettison::Dock::Stage> stage;
		double gear{1.0};
	};

	// The Flight's other ships, each placed in the station's axes as the station was at its step.
	std::vector<Remote::ShipMotion> ByStation(const Remote::Flight &flight) const;

	// The server's step now, from the newest heard and the time since at its rate, with the fraction of
	// a step it is into the next.
	double Estimated() const;

	// The Flight's state written over the ship's: its motion, its controls and its business with a
	// berth, the predicted ship's taken off its berth first.
	void Write(const Remote::Flight &flight);

	// The world's clock put at the Flight's step and its state taken there, with nothing kept to go
	// back to.
	void Join(const Remote::Flight &flight);

	Jettison::Sim::SimWorld m_world;
	Travel::Fleet m_fleet;
	Jettison::Sim::Controller m_pilot;
	entt::entity m_station{entt::null};
	entt::entity m_ship{entt::null};

	// Made again at each join, since the world's clock is put elsewhere.
	std::optional<Jettison::Sim::Predictor> m_predictor;

	// What was predicted at each step still to be compared, and the steps of the Flights heard and
	// when, over the last kRateSeconds.
	std::map<std::uint64_t, Predicted> m_history;
	std::deque<std::pair<Clock::time_point, std::uint64_t>> m_heard;
	Remote::Flight m_previous;
	Remote::Flight m_newest;

	// The server's step estimated as each Fly not yet heard complete was sent, by its sequence, and
	// the steps those heard needed, newest last.
	std::map<std::uint64_t, std::uint64_t> m_sent;
	std::deque<std::int64_t> m_needed;
	PredictionStats m_stats;
};
} // namespace Manifest::Client
