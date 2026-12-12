#include <manifest/host/RunningTime.h>

#include <cstdint>
#include <string>

#include <manifest/company/Company.h>

namespace Manifest::Host
{
bool RunningTime::Observe(
    Jettison::Sim::SimWorld &world, Command::Requests &requests, Clock::time_point now)
{
	const auto run = std::chrono::duration_cast<std::chrono::milliseconds>(now - m_observed);
	if (run.count() <= 0)
		return false;
	const Command::Actor host{Command::ActorKind::Administrator, std::string{kRunningActor}};
	const Command::Submitted observed = requests.Submit(
	    world, host, Company::kObserveRunning, Company::kVersion,
	    Company::ObserveRunning{static_cast<std::uint64_t>(run.count())});
	if (observed.receipt.status != Command::Receipt::Status::Queued)
		return false;
	m_observed += run;
	return true;
}
} // namespace Manifest::Host
