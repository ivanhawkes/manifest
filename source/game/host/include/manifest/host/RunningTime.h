#pragma once

#include <chrono>
#include <string_view>

#include <jettison/sim/SimWorld.h>

#include <manifest/command/Requests.h>

namespace Manifest::Host
{
// The administrator as whom the host observes its world's running time.
inline constexpr std::string_view kRunningActor = "Server";

// The host's monotonic clock as its world's running clock is fed from it (L06, D-160). It counts from
// the moment the world starts running, after its recovery, so starting, recovering and downtime are
// not running time; the server observes before each flush (Journal::Advance) and once more as it
// stops, so each observation is written in the batch of the steps it covers, and a crash loses the
// running time of the steps it loses, at most the flush interval, never counting more. A test gives it
// the time points it likes: the world never reads a clock itself.
class RunningTime
{
  public:
	using Clock = std::chrono::steady_clock;

	explicit RunningTime(Clock::time_point started) : m_observed{started}
	{
	}

	// Queues on the world, as the administrator kRunningActor, Company::ObserveRunning of the whole
	// milliseconds from the last observation to now, the rest kept for the next. Queues nothing for
	// less than a millisecond, or with the actor's queue full, the time then kept for the next. Gives
	// whether it queued one.
	bool Observe(Jettison::Sim::SimWorld &world, Command::Requests &requests, Clock::time_point now);

  private:
	Clock::time_point m_observed;
};
} // namespace Manifest::Host
