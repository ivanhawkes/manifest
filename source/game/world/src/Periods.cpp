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


MarketSteps MarketStepsOf(double fixedStep, const Content::MarketTuning &market)
{
	using Jettison::Time::StepRounding;
	using Jettison::Time::StepsFor;
	const std::optional<std::uint64_t> life =
	    StepsFor(market.orderLifeSeconds, fixedStep, StepRounding::Exact);
	if (!life)
		throw std::invalid_argument{std::format(
		    "market.orderLifeSeconds, {}, is not a whole number of {} s steps", market.orderLifeSeconds,
		    fixedStep)};
	const std::optional<std::uint64_t> window =
	    StepsFor(market.salesWindowSeconds, fixedStep, StepRounding::Exact);
	if (!window || *window == 0)
		throw std::invalid_argument{std::format(
		    "market.salesWindowSeconds, {}, is not a whole number of {} s steps above 0",
		    market.salesWindowSeconds, fixedStep)};
	const std::optional<std::uint64_t> delay =
	    StepsFor(market.reportDelaySeconds, fixedStep, StepRounding::Exact);
	if (!delay || *delay == 0)
		throw std::invalid_argument{std::format(
		    "market.reportDelaySeconds, {}, is not a whole number of {} s steps above 0",
		    market.reportDelaySeconds, fixedStep)};
	const std::optional<std::uint64_t> far =
	    StepsFor(market.farReportDelaySeconds, fixedStep, StepRounding::Exact);
	if (!far || *far == 0 || *far % *delay != 0)
		throw std::invalid_argument{std::format(
		    "market.farReportDelaySeconds, {}, is not a whole number of market.reportDelaySeconds, {}",
		    market.farReportDelaySeconds, market.reportDelaySeconds)};
	return {*life, *window, *delay, static_cast<std::size_t>(*far / *delay - 1)};
}
} // namespace Manifest::World
