#include <manifest/host/RunningTime.h>

#include <cstdint>
#include <string>

#include <jettison/core/Log.h>
#include <jettison/reflect/Reflect.h>

#include <manifest/company/Company.h>

namespace Manifest::Host
{
namespace
{
constexpr Jettison::Core::Category kRunning{"running"};
} // namespace


bool RunningTime::Observe(
    Jettison::Sim::SimWorld &world, Command::Requests &requests, Clock::time_point now)
{
	const auto run = std::chrono::duration_cast<std::chrono::milliseconds>(now - m_observed);
	if (run.count() <= 0)
		return false;
	const Command::Actor host{Command::ActorKind::Administrator, std::string{Command::kClockActor}};
	const Command::Submitted observed = requests.Submit(
	    world, host, Company::kObserveRunning, Company::kVersion,
	    Company::ObserveRunning{static_cast<std::uint64_t>(run.count())});
	if (observed.receipt.status != Command::Receipt::Status::Queued)
	{
		Jettison::Core::Log(
		    Jettison::Core::Severity::Error, kRunning, "{} ms of running time were not taken: {}",
		    run.count(), Jettison::Reflect::EnumName(observed.receipt.result));
		return false;
	}
	m_observed += run;
	return true;
}
} // namespace Manifest::Host
