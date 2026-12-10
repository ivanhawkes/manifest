#include <manifest/world/Periods.h>

#include <format>
#include <optional>
#include <stdexcept>

#include <jettison/time/FixedStep.h>

namespace Manifest::World
{
namespace
{
constexpr std::uint64_t kHoursPerDay = Jettison::Time::kSecondsPerDay / Jettison::Time::kSecondsPerHour;
} // namespace


Periods PeriodsOf(double fixedStep, double turnSeconds)
{
	using Jettison::Time::StepRounding;
	using Jettison::Time::StepsFor;
	const std::optional<std::uint64_t> turn = StepsFor(turnSeconds, fixedStep, StepRounding::Exact);
	if (!turn || *turn == 0)
		throw std::invalid_argument{std::format(
		    "economy.intervalSeconds, {}, is not a whole number of {} s steps", turnSeconds,
		    fixedStep)};
	const std::optional<std::uint64_t> hour =
	    StepsFor(static_cast<double>(Jettison::Time::kSecondsPerHour), fixedStep, StepRounding::Exact);
	if (!hour || *hour == 0)
		throw std::invalid_argument{
		    std::format("a simulation hour is not a whole number of {} s steps", fixedStep)};
	return {*hour, *hour * kHoursPerDay, *turn};
}
} // namespace Manifest::World
