#pragma once

#include <cstdint>

namespace Manifest::World
{
// The steps of a simulation hour, a day and an economy turn (economy.intervalSeconds): what the berth
// fees, the market, procurement and the policies count in, worked out once so that they agree.
struct Periods
{
	std::uint64_t hourSteps{0};
	std::uint64_t daySteps{0};
	std::uint64_t turnSteps{0};
};

// The periods of a world of fixedStep seconds a step whose turn is turnSeconds long. Throws
// std::invalid_argument for a turn or an hour that is not a whole number of steps
// (Jettison::Time::StepRounding::Exact).
Periods PeriodsOf(double fixedStep, double turnSeconds);

// The last step of the period, of the given steps, that the step is in.
constexpr std::uint64_t LastStepOf(std::uint64_t step, std::uint64_t period)
{
	return step + (period - 1 - (step % period));
}

// Whether the step is the last of its period.
constexpr bool EndsPeriod(std::uint64_t step, std::uint64_t period)
{
	return (step + 1) % period == 0;
}
} // namespace Manifest::World
